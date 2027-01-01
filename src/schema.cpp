// SPDX-License-Identifier: LGPL-3.0-only

#include "schema_migration.hpp"
#include "ddm/binary.hpp"
#include "error_boundary.hpp"
#include "reencode.hpp"

#include <algorithm>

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

std::optional<DocumentError> validate_schema_relation(
    const DocumentReader& reader, std::uint64_t ordinal, SchemaFieldRelation rule,
    bool resolve_defaults, DecimalLimits limits) {
    auto& context = limits.integer.context;
    if (!context) {
        context = reader.operation_context();
    }
    auto result = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(context);
        const auto schema = reader.schema_layout();
        if (!schema || ordinal >= reader.info().entry_count || rule.relation < SchemaRelation::requires_present ||
            rule.relation > SchemaRelation::less_equal) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        const auto read = [&](std::uint64_t id) -> DocumentResult<std::optional<FieldValue>> {
            for (const auto& field : schema->fields) {
                if (context) {
                    detail::require_status(context->charge_work(1));
                }
                if (field.id == id) {
                    return resolve_defaults ? reader.resolved_record_field(ordinal, id)
                                            : reader.record_field(ordinal, id);
                }
            }
            return DocumentError{Code::invalid_structure, 0, id};
        };
        auto left = read(rule.left);
        if (auto* error = std::get_if<DocumentError>(&left)) {
            return std::move(*error);
        }
        auto right = read(rule.right);
        if (auto* error = std::get_if<DocumentError>(&right)) {
            return std::move(*error);
        }
        const auto& lhs = std::get<std::optional<FieldValue>>(left);
        const auto& rhs = std::get<std::optional<FieldValue>>(right);
        if (rule.relation == SchemaRelation::requires_present) {
            if (!lhs || rhs) {
                return std::nullopt;
            }
        } else {
            const auto numeric = [](const auto& value) {
                return value && (value->type == ValueType::integer ||
                    value->type == ValueType::unsigned_integer || value->type == ValueType::decimal);
            };
            if (!numeric(lhs) || !numeric(rhs)) {
                return DocumentError{Code::constraint_violation, 0, !numeric(lhs) ? rule.left : rule.right};
            }
            auto compared = compare_numeric(reader, *lhs, *rhs, limits);
            if (auto* error = std::get_if<DocumentError>(&compared)) {
                return std::move(*error);
            }
            const auto order = std::get<std::strong_ordering>(compared);
            if ((rule.relation == SchemaRelation::equal && order == 0) ||
                (rule.relation == SchemaRelation::less && order < 0) ||
                (rule.relation == SchemaRelation::less_equal && order <= 0)) {
                return std::nullopt;
            }
        }
        return DocumentError{Code::constraint_violation, 0, rule.right};
    });
    if (result) {
        annotate_schema_error(reader, *result, ordinal);
    }
    return result;
}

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
    MetadataWidths widths, bool same_context, bool capacity, bool tagged_null, std::size_t remaining,
    const std::shared_ptr<OperationContext>& context) {
    const auto error = [&](Code code) { return DocumentError{code, 0, field.id}; };
    detail::context_checkpoint(context);
    if (value.type == ValueType::null && !tagged_null) {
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

DocumentResult<std::vector<std::byte>> splice_schema_records(
    std::span<const std::byte> source, std::uint64_t first, std::uint64_t erase_count,
    std::span<const std::byte> replacement, std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        const auto& context = limits.context;
        detail::context_checkpoint(context);
        const auto open = [&](std::span<const std::byte> data) {
            auto opened = DocumentReader::open_memory(data, limits);
            if (const auto* error = std::get_if<DocumentError>(&opened)) {
                throw *error;
            }
            auto reader = std::get<DocumentReader>(std::move(opened));
            if (reader.profile() != Profile::schema) {
                throw DocumentError{Code::unsupported_feature, 0, std::nullopt};
            }
            if (const auto error = reader.validate_all()) {
                throw *error;
            }
            return reader;
        };
        const auto boundary = [](const DocumentReader& reader, std::uint64_t ordinal) {
            const auto result = reader.record_boundary(ordinal);
            if (const auto* error = std::get_if<DocumentError>(&result)) {
                throw *error;
            }
            // The reader borrows a span, so checked offsets fit size_t.
            return static_cast<std::size_t>(std::get<std::uint64_t>(result));
        };
        const auto original = open(source);
        const auto info = original.info();
        if (first > info.entry_count || erase_count > info.entry_count - first) {
            return DocumentError{Code::constraint_violation, info.header_bytes, std::nullopt};
        }
        const auto begin = boundary(original, first);
        const auto end = erase_count == 0 ? begin : boundary(original, first + erase_count);
        const auto count_offset = static_cast<std::size_t>(info.header_bytes) + 1;
        const auto schema_offset = count_offset + info.length_width;
        auto count = info.entry_count - erase_count;
        std::span<const std::byte> inserted;
        if (!replacement.empty()) {
            const auto patch = open(replacement);
            const auto header_end = boundary(original, 0);
            if (context) {
                detail::require_status(context->charge_work(header_end));
            }
            // Compare the bootstrap, envelopes, mode and full descriptor. Only
            // the row count may differ. No type or offset translation is needed.
            if (boundary(patch, 0) != header_end ||
                !std::ranges::equal(source.first(count_offset), replacement.first(count_offset)) ||
                !std::ranges::equal(source.subspan(schema_offset, header_end - schema_offset),
                                    replacement.subspan(schema_offset, header_end - schema_offset))) {
                return DocumentError{Code::conflict, 0, std::nullopt};
            }
            inserted = replacement.subspan(header_end);
            if (checked_add(count, patch.info().entry_count, count) != BinaryError::none ||
                min_uint_width(count) > info.length_width) {
                return DocumentError{Code::invalid_width, count_offset, std::nullopt};
            }
        }
        std::size_t size = 0;
        if (checked_add(source.size() - (end - begin), inserted.size(), size) != BinaryError::none ||
            size > max_output_bytes || size > limits.max_file_bytes || count > limits.max_fields) {
            return DocumentError{Code::resource_limit, count_offset, std::nullopt};
        }
        if (context) {
            detail::require_status(context->charge_work(size));
            detail::require_status(context->charge_output(size));
        }
        auto [status, lease] = OperationContext::AllocationLease::acquire(context, size);
        detail::require_status(status);
        std::vector<std::byte> output(size);
        BinaryWriter writer(output);
        if (writer.write_bytes(source.first(count_offset)) != BinaryError::none ||
            writer.write_uint_le(info.length_width, count) != BinaryError::none ||
            writer.write_bytes(source.subspan(schema_offset, begin - schema_offset)) != BinaryError::none ||
            writer.write_bytes(inserted) != BinaryError::none ||
            writer.write_bytes(source.subspan(end)) != BinaryError::none || !writer.at_end()) {
            return DocumentError{Code::invalid_structure, writer.position(), std::nullopt};
        }
        open(output);
        return output;
    });
}

namespace detail {
enum class Rewrite { logical, capacity };

// Every row reserves the larger slot, including missing and null cells.
static bool reserve_growth(std::size_t current, std::size_t proposed, std::size_t ceiling,
                           std::size_t rows, std::size_t& available) {
    if (proposed <= current) return true;
    const auto delta = proposed - current;
    if (proposed > ceiling || rows > available / delta) return false;
    available -= rows * delta;
    return true;
}

static DocumentResult<std::vector<std::byte>> rewrite_records(
    Rewrite kind,
    const DocumentReader& source, SchemaInfo target, std::span<const SchemaFieldInput> fields,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_bytes,
    std::shared_ptr<OperationContext> context, SchemaMigrationReport& report,
    const VerifyMigration& verify, std::span<SchemaFieldInput> writable = {},
    std::span<const SchemaCapacityLimit> selection = {},
    const SchemaGrowthBudget* growth = nullptr) {
    if (!context) {
        context = source.operation_context();
    }
    std::optional<std::uint64_t> active_row;
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        detail::context_checkpoint(context);
        const auto info = source.info();
        const auto current = source.schema_layout();
        if (info.profile != Profile::schema || !current || target.id != current->logical.id ||
            (kind == Rewrite::logical ? target.revision <= current->logical.revision
                                      : target.revision != current->logical.revision)) {
            return DocumentError{Code::unsupported_feature, 0, std::nullopt};
        }
        if (!detail::valid_widths(widths)) {
            return DocumentError{Code::invalid_width, 0, std::nullopt};
        }
        const bool same_context = detail::same_widths(info, widths);
        report.source = current->logical;
        report.target = target;
        report.source_mode = current->mode;
        report.target_layout = layout;
        report.metadata_widths_changed = !same_context;
        report.rows = info.entry_count;
        report.source_bytes = info.file_bytes;
        report.retained_fields = current->fields.size();
        for (const auto& feature : source.features()) {
            detail::context_checkpoint(context);
            if (feature.required || !same_context) {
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
        // The opening scan bounds variable-record lookups when indexed.
        // The bound never exceeds the row count narrowed above.
        const auto bound = static_cast<std::size_t>(source.record_scan_bound());
        std::size_t scan_work = 0;
        if (bound != 0 &&
            (checked_mul(rows, bound, scan_work) != BinaryError::none ||
             checked_mul(scan_work, fields.size(), scan_work) != BinaryError::none ||
             scan_work > max_bytes)) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        // Descriptor lookup is needed even if there are no rows. Bound it
        // independently of the cell count and account for each comparison.
        std::vector<const SchemaFieldInput*> by_id;
        std::size_t index_bytes = 0;
        if (fields.size() > by_id.max_size() ||
            checked_mul(fields.size(), sizeof(const SchemaFieldInput*), index_bytes) != BinaryError::none ||
            index_bytes > remaining) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        remaining -= index_bytes;
        OperationContext::AllocationLease buffer_lease;
        if (context) {
            if (scan_work != 0) {
                detail::require_status(context->charge_work(scan_work));
            }
            auto [status, acquired] =
                OperationContext::AllocationLease::acquire(context, row_alloc + cells_alloc + index_bytes);
            detail::require_status(status);
            buffer_lease = std::move(acquired);
        }
        by_id.reserve(fields.size());
        for (const auto& field : fields) {
            detail::context_checkpoint(context);
            by_id.push_back(&field);
        }
        const auto id_of = [&](const SchemaFieldInput* field) {
            if (context) {
                detail::require_status(context->charge_work(1));
            }
            return field->id;
        };
        std::ranges::sort(by_id, {}, id_of);
        const auto duplicate = std::ranges::adjacent_find(by_id, {}, id_of);
        if (duplicate != by_id.end()) {
            return DocumentError{Code::invalid_structure, 0, (*duplicate)->id};
        }
        // Resolve once against the migration index, then walk the selected
        // columns in descriptor order alongside each row.
        struct Fit {
            std::size_t column;
            std::size_t ceiling;
            std::size_t largest;
        };
        Fit single{};
        std::vector<Fit> batch;
        std::span<Fit> plan;
        const auto count = growth ? fields.size() : selection.size();
        if (count == 1) {
            plan = std::span{&single, 1};
        } else if (count) {
            if (count > remaining / sizeof(Fit))
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            const auto bytes = count * sizeof(Fit);
            if (context) detail::require_status(buffer_lease.add(bytes));
            remaining -= bytes;
            batch.resize(count);
            plan = batch;
        }
        if (growth) {
            for (std::size_t i = 0; i < count; ++i) {
                if (context) detail::require_status(context->charge_work(1));
                plan[i] = {i, growth->max_capacity, 0};
            }
        } else if (!selection.empty()) {
            for (std::size_t i = 0; i < selection.size(); ++i) {
                const auto [id, ceiling] = selection[i];
                const auto found = std::ranges::lower_bound(by_id, id, {}, id_of);
                if (found == by_id.end() || (*found)->id != id)
                    return DocumentError{Code::invalid_structure, 0, id};
                plan[i] = {static_cast<std::size_t>(*found - fields.data()), ceiling, 0};
            }
            const auto column = [&](const Fit& fit) {
                if (context) detail::require_status(context->charge_work(1));
                return fit.column;
            };
            std::ranges::sort(plan, {}, column);
            const auto repeated = std::ranges::adjacent_find(plan, {}, column);
            if (repeated != plan.end())
                return DocumentError{Code::invalid_structure, 0, fields[repeated->column].id};
        }
        for (const auto& field : current->fields) {
            detail::context_checkpoint(context);
            if (context) {
                detail::require_status(context->charge_work(1));
            }
            const auto found = std::ranges::lower_bound(by_id, field.id, std::ranges::less{}, id_of);
            if (found == by_id.end() || (*found)->id != field.id) {
                return DocumentError{Code::constraint_violation, 0, field.id};
            }
            if (!field.default_value) {
                continue;
            }
            const auto& fallback = (*found)->default_value;
            const auto type = static_cast<ValueType>(field.type_id);
            if (!fallback || fallback->type != type || (*found)->type != type) {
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
            auto next = plan.begin();
            std::vector<RecordFieldExtent> extents;
            OperationContext::AllocationLease extent_lease;
            for (std::size_t column = 0; column < fields.size(); ++column) {
                const auto& field = fields[column];
                detail::context_checkpoint(context);
                if (context) {
                    detail::require_status(context->charge_work(1));
                }
                // Missing cells still consume their position in the plan.
                Fit* fit = nullptr;
                if (next != plan.end() && next->column == column) {
                    fit = &*next;
                    ++next;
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
                    ++report.missing_cells;
                    if (field.default_value) {
                        ++report.missing_with_default;
                    }
                    encoded.emplace_back();
                    continue;
                }
                bool tagged_null = false;
                // Logical lookup returns NULL for both a discriminator and a
                // clear validity bit. A physical rewrite preserves column order,
                // so consult the stored extents once per ambiguous row.
                if (kind == Rewrite::capacity && layout == SchemaLayout::hybrid_capacity &&
                    field.type == ValueType::dynamic && value->type == ValueType::null) {
                    if (extents.empty()) {
                        if (fields.size() > remaining / sizeof(RecordFieldExtent))
                            return DocumentError{Code::resource_limit, 0, field.id};
                        if (context) detail::require_status(context->charge_work(fields.size()));
                        auto stored = source.record_extents(row);
                        if (auto* error = std::get_if<DocumentError>(&stored)) return *error;
                        extents = std::get<std::vector<RecordFieldExtent>>(std::move(stored));
                        const auto bytes = extents.size() * sizeof(RecordFieldExtent);
                        auto [status, acquired] = OperationContext::AllocationLease::acquire(context, bytes);
                        detail::require_status(status);
                        extent_lease = std::move(acquired);
                        remaining -= bytes;
                    }
                    tagged_null = extents[column].storage == RecordStorage::payload;
                }
                if (value->type == ValueType::null && !tagged_null) ++report.explicit_nulls;
                auto result = migrate_value(source, std::move(*value), field, widths, same_context,
                                            layout == SchemaLayout::capacity || layout == SchemaLayout::hybrid_capacity,
                                            tagged_null, remaining, context);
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
                // Measure encoded payloads during the existing checked conversion.
                if (fit) fit->largest = std::max(fit->largest, saved.bytes.size());
                remaining -= saved.bytes.capacity();
                encoded.emplace_back(RecordValueInput{saved.type, saved.bytes});
            }
            remaining += extents.size() * sizeof(RecordFieldExtent);
            input.push_back(std::span{encoded}.last(fields.size()));
        }
        active_row.reset();
        auto available = growth ? growth->max_added_slot_bytes : 0;
        bool grew = false;
        for (const auto& fit : plan) {
            detail::context_checkpoint(context);
            auto& field = writable[fit.column];
            if (growth) {
                if (fit.largest <= field.fixed_width) continue;
                if (!reserve_growth(field.fixed_width, fit.largest, fit.ceiling, rows, available))
                    return DocumentError{Code::constraint_violation, 0, field.id};
                grew = true;
            } else if (fit.largest <= field.fixed_width || fit.largest > fit.ceiling) {
                return DocumentError{Code::constraint_violation, 0, field.id};
            }
            field.fixed_width = fit.largest;
        }
        if (growth && !grew) return DocumentError{Code::constraint_violation, 0, std::nullopt};
        auto output = encode_schema_records(
            target, fields, input, layout, widths, max_bytes, source.features(), std::move(context));
        if (const auto* bytes = std::get_if<std::vector<std::byte>>(&output)) {
            report.target_bytes = bytes->size();
            report.added_fields = fields.size() - report.retained_fields;
            if (verify) verify(*bytes, input);
        }
        return output;
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        annotate_schema_error(source, *error, active_row);
    }
    return result;
}

}  // namespace detail

DocumentResult<std::vector<std::byte>> detail::run_migration(
    const DocumentReader& source, SchemaInfo target, std::span<const SchemaFieldInput> fields,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_bytes,
    std::shared_ptr<OperationContext> context, SchemaMigrationReport& report,
    const VerifyMigration& verify) {
    return rewrite_records(Rewrite::logical, source, target, fields, layout, widths, max_bytes,
                           std::move(context), report, verify);
}

static DocumentResult<std::vector<std::byte>> resize_schema_block(
    const DocumentReader& source, std::span<const SchemaCapacityLimit> selection,
    std::size_t max_bytes, std::shared_ptr<OperationContext> context, bool automatic,
    const SchemaGrowthBudget* growth = nullptr) {
    if (!context) context = source.operation_context();
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        detail::context_checkpoint(context);
        if (!growth && selection.empty()) return DocumentError{Code::invalid_structure, 0, std::nullopt};
        const auto field_id = growth ? std::nullopt : std::optional{selection.front().field_id};
        const auto capacity = growth ? 0 : selection.front().max_capacity;
        const auto view = source.schema_layout();
        if (!view || view->profile != Profile::schema || source.version() != FormatVersion{1, 1})
            return DocumentError{Code::unsupported_feature, 0, field_id};
        const auto info = source.info();
        const MetadataWidths widths{info.id_width, info.type_width, info.length_width, info.ref_width, info.offset_width};
        SchemaMigrationReport report{};
        if (automatic && view->mode == static_cast<unsigned>(SchemaLayout::hybrid_capacity)) {
            auto inputs = detail::migration_fields(source, max_bytes, context);
            return detail::rewrite_records(detail::Rewrite::capacity, source, view->logical, inputs.fields,
                SchemaLayout::hybrid_capacity, widths, inputs.remaining, context, report, {}, inputs.fields, selection, growth);
        }
        if (view->mode != static_cast<unsigned>(SchemaLayout::capacity))
            return DocumentError{Code::unsupported_feature, 0, field_id};
        std::size_t scratch = 0;
        if (checked_mul(view->fields.size(), sizeof(SchemaFieldInput), scratch) != BinaryError::none ||
            scratch > max_bytes || (!automatic && capacity > max_bytes)) {
            return DocumentError{Code::resource_limit, 0, field_id};
        }
        auto [status, lease] = OperationContext::AllocationLease::acquire(context, scratch);
        detail::require_status(status);
        std::vector<SchemaFieldInput> fields;
        fields.reserve(view->fields.size());
        bool found = false;
        for (const auto& field : view->fields) {
            detail::context_checkpoint(context);
            if (context) detail::require_status(context->charge_work(1));
            std::size_t width = 0;
            if (narrow_to_size(field.width, width) != BinaryError::none) {
                return DocumentError{Code::resource_limit, 0, field.id};
            }
            fields.push_back({field.id, static_cast<ValueType>(field.type_id), width,
                              false, false, {}, (field.flags & 1) != 0});
            if (field.id == field_id) {
                found = true;
                if (!automatic) {
                    if (capacity <= width) return DocumentError{Code::constraint_violation, 0, field_id};
                    fields.back().fixed_width = capacity;
                }
            }
        }
        if (!growth && !found) return DocumentError{Code::invalid_structure, 0, field_id};
        return detail::rewrite_records(detail::Rewrite::capacity, source, view->logical, fields,
                                       SchemaLayout::capacity, widths, max_bytes - scratch, context, report, {},
                                       fields, automatic ? selection : std::span<const SchemaCapacityLimit>{}, growth);
    });
}

DocumentResult<std::vector<std::byte>> grow_schema_block(
    const DocumentReader& source, std::uint64_t field_id, std::size_t capacity,
    std::size_t max_bytes, std::shared_ptr<OperationContext> context) {
    const SchemaCapacityLimit limit{field_id, capacity};
    return resize_schema_block(source, std::span{&limit, 1}, max_bytes, std::move(context), false);
}

DocumentResult<std::vector<std::byte>> fit_schema_block(
    const DocumentReader& source, std::uint64_t field_id, std::size_t max_capacity,
    std::size_t max_bytes, std::shared_ptr<OperationContext> context) {
    const SchemaCapacityLimit limit{field_id, max_capacity};
    return fit_schema_fields(source, std::span{&limit, 1}, max_bytes, std::move(context));
}

DocumentResult<SchemaGrowthPreview> preview_schema_overflows(
    const DocumentReader& source, SchemaGrowthBudget budget, std::size_t max_report_bytes) {
    return detail::translate_document_result([&]() -> DocumentResult<SchemaGrowthPreview> {
        const auto context = source.operation_context();
        detail::context_checkpoint(context);
        const auto view = source.schema_layout();
        if (!view || view->profile != Profile::schema || source.version() != FormatVersion{1, 1} ||
            (view->mode != static_cast<unsigned>(SchemaLayout::capacity) &&
             view->mode != static_cast<unsigned>(SchemaLayout::hybrid_capacity)))
            return DocumentError{Code::unsupported_feature, 0, std::nullopt};

        SchemaGrowthPreview report;
        const auto info = source.info();
        std::size_t bytes = 0;
        if (narrow_to_size(info.entry_count, report.rows) != BinaryError::none ||
            checked_mul(view->fields.size(), sizeof(SchemaFieldGrowth), bytes) != BinaryError::none ||
            bytes > max_report_bytes)
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        auto [status, lease] = OperationContext::AllocationLease::acquire(context, bytes);
        detail::require_status(status);
        report.storage_ = std::move(lease);
        auto& fields = report.fields_;
        fields.reserve(view->fields.size());
        for (const auto& field : view->fields) {
            if (context) detail::require_status(context->charge_work(1));
            std::size_t width = 0;
            if (narrow_to_size(field.width, width) != BinaryError::none)
                return DocumentError{Code::resource_limit, 0, field.id};
            fields.push_back({field.id, width, width, 0, 0});
        }

        auto problem = source.visit_records([&](std::uint64_t, std::span<const RecordFieldExtent> row) {
            if (context) detail::require_status(context->charge_work(row.size()));
            for (std::size_t i = 0; i < row.size(); ++i) {
                auto& field = fields[i];
                const auto& cell = row[i];
                if (cell.storage != RecordStorage::payload || cell.length <= field.capacity) continue;
                std::size_t length = 0;
                if (narrow_to_size(cell.length, length) != BinaryError::none ||
                    checked_add(field.tail_bytes, cell.length, field.tail_bytes) != BinaryError::none)
                    throw DocumentError{Code::resource_limit, cell.offset, field.id};
                field.proposed_capacity = std::max(field.proposed_capacity, length);
                ++field.overflow_count; // At most one per validated row.
            }
            return true;
        });
        if (problem) return *problem;

        auto available = budget.max_added_slot_bytes;
        for (const auto& field : fields) {
            if (context) detail::require_status(context->charge_work(1));
            if (!detail::reserve_growth(field.capacity, field.proposed_capacity, budget.max_capacity,
                                        report.rows, available))
                return DocumentError{Code::constraint_violation, 0, field.id};
            if (checked_add(report.removed_tail_bytes, field.tail_bytes, report.removed_tail_bytes) != BinaryError::none)
                return DocumentError{Code::resource_limit, 0, field.id};
        }
        report.added_slot_bytes = budget.max_added_slot_bytes - available;
        if (!report.added_slot_bytes) return DocumentError{Code::constraint_violation, 0, std::nullopt};
        if (checked_sub(info.file_bytes, report.removed_tail_bytes, report.projected_bytes) != BinaryError::none ||
            checked_add<std::uint64_t>(report.projected_bytes, report.added_slot_bytes,
                                       report.projected_bytes) != BinaryError::none)
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        detail::context_checkpoint(context);
        return report;
    });
}

DocumentResult<std::vector<std::byte>> fit_schema_overflows(
    const DocumentReader& source, SchemaGrowthBudget budget,
    std::size_t max_bytes, std::shared_ptr<OperationContext> context) {
    return resize_schema_block(source, {}, max_bytes, std::move(context), true, &budget);
}

DocumentResult<std::vector<std::byte>> fit_schema_fields(
    const DocumentReader& source, std::span<const SchemaCapacityLimit> selection,
    std::size_t max_bytes, std::shared_ptr<OperationContext> context) {
    return resize_schema_block(source, selection, max_bytes, std::move(context), true);
}

DocumentResult<std::vector<std::byte>> migrate_schema_records(
    const DocumentReader& source, SchemaInfo target, std::span<const SchemaFieldInput> fields,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_bytes,
    std::shared_ptr<OperationContext> context) {
    SchemaMigrationReport report{};
    return detail::run_migration(source, target, fields, layout, widths, max_bytes, std::move(context), report);
}

DocumentResult<SchemaMigrationReport> preview_schema_migration(
    const DocumentReader& source, SchemaInfo target, std::span<const SchemaFieldInput> fields,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_bytes,
    std::shared_ptr<OperationContext> context) {
    SchemaMigrationReport report{};
    auto result = detail::run_migration(source, target, fields, layout, widths, max_bytes, std::move(context), report);
    if (auto* error = std::get_if<DocumentError>(&result)) {
        return std::move(*error);
    }
    return report;
}

}  // namespace ddm
