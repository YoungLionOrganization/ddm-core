// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/schema.hpp"
#include "ddm/binary.hpp"
#include "error_boundary.hpp"
#include "reencode.hpp"

#include <algorithm>
#include <unordered_map>

namespace ddm {
namespace {

using Code = DocumentErrorCode;

void annotate_schema_error(
    const DocumentReader& reader, DocumentError& error,
    std::optional<std::uint64_t> ordinal = std::nullopt) noexcept {
    if (!error.path.profile) {
        error.path.profile = reader.profile();
    }
    if (!error.path.version) {
        error.path.version = reader.version();
    }
    if (!error.path.schema) {
        error.path.schema = reader.schema_info();
    }
    if (error.field_id && !error.path.field_id) {
        error.path.field_id = error.field_id;
    } else if (error.path.field_id && !error.field_id) {
        error.field_id = error.path.field_id;
    }
    if (ordinal && !error.path.logical_index) {
        error.path.logical_index = ordinal;
    }
}

std::optional<DocumentError> check_field(
    const DocumentReader& reader, const std::optional<FieldValue>& value,
    const SchemaFieldConstraint& rule, DecimalLimits limits) {
    detail::context_checkpoint(limits.integer.context);
    const DocumentError violation{Code::constraint_violation, 0, rule.id};
    if (!value) {
        return rule.required ? std::optional{violation} : std::nullopt;
    }
    if (value->type == ValueType::null) {
        return rule.nullable ? std::nullopt : std::optional{violation};
    }
    if ((!rule.allowed_types.empty() && std::ranges::find(rule.allowed_types, value->type) == rule.allowed_types.end()) ||
        (rule.minimum_bytes && value->bytes.size() < *rule.minimum_bytes) ||
        (rule.maximum_bytes && value->bytes.size() > *rule.maximum_bytes)) {
        return violation;
    }
    if (rule.minimum_items || rule.maximum_items) {
        switch (value->type) {
            case ValueType::list:
            case ValueType::tuple:
            case ValueType::map:
            case ValueType::set:
            case ValueType::record:
                break;
            default:
                return violation;
        }
        BinaryReader payload(value->bytes);
        std::uint64_t count = 0;
        if (payload.read_uint_le(reader.info().length_width, count) != BinaryError::none) {
            return DocumentError{Code::invalid_structure, 0, rule.id};
        }
        if ((rule.minimum_items && count < *rule.minimum_items) ||
            (rule.maximum_items && count > *rule.maximum_items)) {
            return violation;
        }
    }
    for (const auto* bound : {&rule.minimum_value, &rule.maximum_value}) {
        if (*bound) {
            auto compared = compare_numeric(reader, *value, **bound, limits);
            if (auto* problem = std::get_if<DocumentError>(&compared)) {
                problem->field_id = rule.id;
                return *problem;
            }
            const auto order = std::get<std::strong_ordering>(compared);
            if (bound == &rule.minimum_value ? order < 0 : order > 0) {
                return violation;
            }
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<DocumentError> validate_schema_record(
    const DocumentReader& reader, std::uint64_t ordinal, std::span<const SchemaFieldConstraint> rules,
    bool resolve_defaults, DecimalLimits limits) {
    if (!limits.integer.context) {
        limits.integer.context = reader.operation_context();
    }
    auto result = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(limits.integer.context);
        if (!reader.schema_info() || ordinal >= reader.info().entry_count) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        for (const auto& rule : rules) {
            detail::context_checkpoint(limits.integer.context);
            if (limits.integer.context) {
                detail::require_status(limits.integer.context->charge_work(1));
            }
            if ((rule.minimum_bytes && rule.maximum_bytes && *rule.minimum_bytes > *rule.maximum_bytes) ||
                (rule.minimum_items && rule.maximum_items && *rule.minimum_items > *rule.maximum_items)) {
                return DocumentError{Code::invalid_structure, 0, rule.id};
            }
            const auto field = resolve_defaults ? reader.resolved_record_field(ordinal, rule.id)
                                                : reader.record_field(ordinal, rule.id);
            if (const auto* problem = std::get_if<DocumentError>(&field)) {
                return *problem;
            }
            if (const auto problem = check_field(reader, std::get<std::optional<FieldValue>>(field), rule, limits)) {
                return problem;
            }
        }
        return std::nullopt;
    });
    if (result) {
        annotate_schema_error(reader, *result, ordinal);
    }
    return result;
}

namespace {

bool integer_type(ValueType type) {
    return type == ValueType::integer || type == ValueType::unsigned_integer;
}

DocumentResult<FieldValue> migrate_value(
    const DocumentReader& source, FieldValue value, const SchemaFieldInput& field,
    MetadataWidths widths, bool same_context, bool capacity, std::size_t remaining,
    const std::shared_ptr<OperationContext>& context) {
    const auto error = [&](Code code) { return DocumentError{code, 0, field.id}; };
    detail::context_checkpoint(context);
    if (value.type == ValueType::null) {
        if (field.type != ValueType::null && !field.nullable) {
            return error(Code::constraint_violation);
        }
        return value;
    }

    const bool dynamic = field.type == ValueType::dynamic;
    const auto type = dynamic ? value.type : field.type;
    const auto fixed = capacity || dynamic ? 0 : field.fixed_width;
    if (integer_type(value.type) && integer_type(type) &&
        (value.type != type || (fixed != 0 && fixed != value.bytes.size()))) {
        IntegerLimits int_limits;
        int_limits.context = context;
        const auto decoded = decode_integer(value, int_limits);
        if (const auto* problem = std::get_if<DocumentError>(&decoded)) {
            return error(problem->code);
        }
        Integer integer;
        const auto converted = std::get<Integer>(decoded).convert(
            type == ValueType::integer ? IntegerKind::signed_integer : IntegerKind::unsigned_integer,
            integer);
        if (converted != IntegerError::none) {
            return error(converted == IntegerError::cancelled ? Code::cancelled
                       : converted == IntegerError::resource_limit ? Code::resource_limit
                                                                   : Code::constraint_violation);
        }
        detail::context_checkpoint(context);
        auto encoded = encode_integer(integer, int_limits);
        if (const auto* problem = std::get_if<DocumentError>(&encoded)) {
            return error(problem->code);
        }
        value = std::get<FieldValue>(std::move(encoded));
        if (fixed != 0) {
            if (value.bytes.size() > fixed) {
                return error(Code::constraint_violation);
            }
            if (fixed > remaining) {
                return error(Code::resource_limit);
            }
            value.bytes.resize(fixed, integer.negative() ? std::byte{0xff} : std::byte{0});
        }
    } else if (type != value.type) {
        return error(Code::unsupported_feature);
    } else if (!same_context) {
        detail::ValueReencoder engine(source, widths, remaining, 256, context);
        auto encoded = engine.encode(type, value.bytes);
        if (const auto* problem = std::get_if<DocumentError>(&encoded)) {
            return error(problem->code);
        }
        value.bytes = std::get<std::vector<std::byte>>(std::move(encoded));
    }

    if (dynamic) {
        if (widths.type > remaining || value.bytes.size() > remaining - widths.type) {
            return error(Code::resource_limit);
        }
        value.bytes.insert(value.bytes.begin(), widths.type, std::byte{0});
        BinaryWriter prefix(value.bytes);
        if (prefix.write_uint_le(widths.type, static_cast<unsigned>(type)) != BinaryError::none) {
            return error(Code::invalid_width);
        }
        value.type = ValueType::dynamic;
    }
    if (value.bytes.size() > remaining) {
        return error(Code::resource_limit);
    }
    return value;
}

}  // namespace

DocumentResult<std::vector<std::byte>> migrate_schema_records(
    const DocumentReader& source, SchemaInfo target, std::span<const SchemaFieldInput> fields,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_bytes,
    std::shared_ptr<OperationContext> context) {
    if (!context) {
        context = source.operation_context();
    }
    std::optional<std::uint64_t> active_row;
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        detail::context_checkpoint(context);
        const auto info = source.info();
        const auto current = source.schema_layout();
        if (info.profile != Profile::schema || !current || target.id != current->logical.id ||
            target.revision <= current->logical.revision) {
            return DocumentError{Code::unsupported_feature, 0, std::nullopt};
        }
        if (!detail::valid_widths(widths)) {
            return DocumentError{Code::invalid_width, 0, std::nullopt};
        }
        const bool same_context_check = detail::same_widths(info, widths);
        for (const auto& feature : source.features()) {
            detail::context_checkpoint(context);
            if (feature.required || !same_context_check) {
                return DocumentError{Code::unsupported_feature, info.header_bytes, std::nullopt};
            }
        }
        if (const auto error = source.validate_all()) {
            return *error;
        }
        constexpr auto cell_bytes = sizeof(std::optional<FieldValue>) + sizeof(std::optional<RecordValueInput>);
        constexpr auto row_bytes = sizeof(RecordInput);
        std::size_t rows = 0;
        std::size_t row_alloc = 0;
        std::size_t cells = 0;
        std::size_t cells_alloc = 0;
        if (fields.empty() || narrow_to_size(info.entry_count, rows) != BinaryError::none ||
            checked_mul(rows, row_bytes, row_alloc) != BinaryError::none || row_alloc > max_bytes ||
            checked_mul(rows, fields.size(), cells) != BinaryError::none ||
            checked_mul(cells, cell_bytes, cells_alloc) != BinaryError::none ||
            cells_alloc > max_bytes - row_alloc) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        auto remaining = max_bytes - row_alloc - cells_alloc;
        const bool variable = current->mode != 5 ||
            std::ranges::any_of(current->fields, [](const auto& field) { return field.width == 0; });
        // Variable-record lookups traverse preceding frames. Bound that work
        // independently of the bytes ultimately retained by the migration.
        std::size_t scan_work = 0;
        if (variable && rows != 0 &&
            (checked_mul(rows, rows, scan_work) != BinaryError::none ||
             checked_mul(scan_work, fields.size(), scan_work) != BinaryError::none ||
             scan_work > max_bytes)) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        OperationContext::AllocationLease buffer_lease;
        if (context) {
            if (scan_work != 0) {
                detail::require_status(context->charge_work(scan_work));
            }
            auto [status, acquired] =
                OperationContext::AllocationLease::acquire(context, row_alloc + cells_alloc);
            detail::require_status(status);
            buffer_lease = std::move(acquired);
        }
        const bool same_context = detail::same_widths(info, widths);
        std::unordered_map<std::uint64_t, const SchemaFieldInput*> by_id;
        for (const auto& field : fields) {
            detail::context_checkpoint(context);
            if (!by_id.emplace(field.id, &field).second) {
                return DocumentError{Code::invalid_structure, 0, field.id};
            }
        }
        for (const auto& field : current->fields) {
            detail::context_checkpoint(context);
            if (context) {
                detail::require_status(context->charge_work(1));
            }
            const auto found = by_id.find(field.id);
            if (found == by_id.end()) {
                return DocumentError{Code::constraint_violation, 0, field.id};
            }
            if (!field.default_value) {
                continue;
            }
            const auto& fallback = found->second->default_value;
            const auto type = static_cast<ValueType>(field.type_id);
            if (!fallback || fallback->type != type || found->second->type != type) {
                return DocumentError{Code::constraint_violation, 0, field.id};
            }
            const auto& old = *field.default_value;
            auto target_bytes = fallback->bytes;
            if (type == ValueType::dynamic) {
                BinaryReader reader(target_bytes);
                std::uint64_t actual = 0;
                if (reader.read_uint_le(widths.type, actual) != BinaryError::none ||
                    actual != static_cast<unsigned>(old.type)) {
                    return DocumentError{Code::constraint_violation, 0, field.id};
                }
                target_bytes = target_bytes.subspan(reader.position());
            }
            auto expected = std::span<const std::byte>{old.bytes};
            std::vector<std::byte> converted;
            if (!same_context) {
                detail::ValueReencoder engine(source, widths, remaining, 256, context);
                auto result = engine.encode(old.type, old.bytes);
                if (const auto* problem = std::get_if<DocumentError>(&result)) {
                    return DocumentError{problem->code, 0, field.id};
                }
                converted = std::get<std::vector<std::byte>>(std::move(result));
                expected = converted;
            }
            if (!std::ranges::equal(expected, target_bytes)) {
                return DocumentError{Code::constraint_violation, 0, field.id};
            }
        }

        std::vector<std::optional<FieldValue>> owned;
        std::vector<std::optional<RecordValueInput>> encoded;
        std::vector<RecordInput> input;
        owned.reserve(cells);
        encoded.reserve(cells);
        input.reserve(rows);
        for (std::size_t row = 0; row < rows; ++row) {
            active_row = row;
            for (const auto& field : fields) {
                detail::context_checkpoint(context);
                if (context) {
                    detail::require_status(context->charge_work(1));
                }
                auto read = source.record_field(row, field.id);
                if (const auto* problem = std::get_if<DocumentError>(&read)) {
                    return *problem;
                }
                auto& value = std::get<std::optional<FieldValue>>(read);
                if (!value) {
                    if (!field.optional) {
                        return DocumentError{Code::constraint_violation, 0, field.id};
                    }
                    encoded.emplace_back();
                    continue;
                }
                auto result = migrate_value(source, std::move(*value), field, widths, same_context,
                                            layout == SchemaLayout::capacity || layout == SchemaLayout::hybrid_capacity,
                                            remaining, context);
                if (const auto* problem = std::get_if<DocumentError>(&result)) {
                    return *problem;
                }
                const auto& saved = owned.emplace_back(std::get<FieldValue>(std::move(result))).value();
                if (saved.bytes.capacity() > remaining) {
                    return DocumentError{Code::resource_limit, 0, field.id};
                }
                if (context) {
                    detail::require_status(buffer_lease.add(saved.bytes.capacity()));
                }
                remaining -= saved.bytes.capacity();
                encoded.emplace_back(RecordValueInput{saved.type, saved.bytes});
            }
            input.push_back(std::span{encoded}.last(fields.size()));
        }
        active_row.reset();
        return encode_schema_records(
            target, fields, input, layout, widths, max_bytes, source.features(), std::move(context));
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        annotate_schema_error(source, *error, active_row);
    }
    return result;
}

}  // namespace ddm
