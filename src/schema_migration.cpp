// SPDX-License-Identifier: LGPL-3.0-only
// Catalog migration and descriptor comparison, DDM-05, 2026-12-28.
#include "schema_migration.hpp"
#include "ddm/storage.hpp"
#include "header.hpp"
#include "ddm/binary.hpp"
#include "error_boundary.hpp"

#include <algorithm>

namespace ddm {
namespace {
using Code = DocumentErrorCode;
using Context = std::shared_ptr<OperationContext>;

MetadataWidths widths_of(const DocumentReader& reader) {
    const auto info = reader.info();
    return {info.id_width, info.type_width, info.length_width, info.ref_width, info.offset_width};
}

SchemaFieldShape shape(const SchemaLayoutView& view, std::size_t position) {
    const auto& f = view.fields[position];
    // Mode 9 uses bit zero for overflow. Mode 12 uses the presence flags
    // and moves overflow to bit three.
    const bool capacity = view.mode == 9;
    return {position, f.type_id, f.width, !capacity && (f.flags & 1) != 0,
            (f.flags & 2) != 0, f.default_value.has_value(),
            (f.flags & (capacity ? 1u : 8u)) != 0};
}

bool same_default(const SchemaFieldLayout& a, const SchemaFieldLayout& b) {
    const auto& x = a.default_value;
    const auto& y = b.default_value;
    return x && y ? x->type == y->type && x->bytes == y->bytes : !x && !y;
}

void spend(const Context& ctx) {
    if (ctx) detail::require_status(ctx->charge_work(1));
}
} // namespace

DocumentResult<SchemaMigrationPlan> compare_schema_layouts(
    const DocumentReader& source, const DocumentReader& descriptor,
    std::size_t max_bytes, Context context) {
    return detail::translate_document_result([&]() -> DocumentResult<SchemaMigrationPlan> {
        if (!context) context = source.operation_context();
        detail::context_checkpoint(context);
        const auto a = source.schema_layout();
        const auto b = descriptor.schema_layout();
        if (!a || !b || a->profile != Profile::schema || b->profile != Profile::schema ||
            descriptor.version() != FormatVersion{1,1} || descriptor.info().entry_count) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        SchemaMigrationPlan plan{a->logical, b->logical, source.info().entry_count, a->mode, b->mode,
                                 widths_of(source), widths_of(descriptor), {}, {}};
        auto& changes = plan.fields;
        std::size_t count = 0;
        if (checked_add(a->fields.size(), b->fields.size(), count) != BinaryError::none ||
            count > changes.max_size() || count > max_bytes / sizeof(SchemaFieldChange)) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        auto [status, lease] = OperationContext::AllocationLease::acquire(context, count * sizeof(SchemaFieldChange));
        detail::require_status(status);
        plan.allocation = std::move(lease);
        changes.reserve(count);
        for (std::size_t i = 0; i < a->fields.size(); ++i) {
            spend(context);
            changes.push_back({a->fields[i].id, shape(*a, i), {}});
        }
        const auto id = [&](const SchemaFieldChange& change) {
            spend(context);
            return change.id;
        };
        std::ranges::sort(changes, {}, id);
        const auto original = std::span{changes};
        for (std::size_t i = 0; i < b->fields.size(); ++i) {
            spend(context);
            const auto& field = b->fields[i];
            const auto match = std::ranges::lower_bound(original, field.id, {}, id);
            if (match == original.end() || match->id != field.id) {
                changes.push_back({field.id, {}, shape(*b, i), field.default_value.has_value()});
            } else {
                match->target = shape(*b, i);
                const auto& prior = a->fields[match->source->position];
                const auto dynamic = static_cast<unsigned>(ValueType::dynamic);
                match->default_encoding_changed = !same_default(prior, field) ||
                    (field.default_value && ((prior.type_id == dynamic) != (field.type_id == dynamic) ||
                     (field.type_id == dynamic && plan.source_widths.type != plan.target_widths.type)));
            }
        }
        for (auto& change : changes) {
            if (!change.target) change.default_encoding_changed = change.source->has_default;
        }
        if (changes.size() != original.size()) std::ranges::sort(changes, {}, id);
        return plan;
    });
}

namespace {
using Bytes = std::vector<std::byte>;
using Lease = OperationContext::AllocationLease;
using Options = SchemaMigrationOptions;
namespace fs = std::filesystem;

template<class T>
T checked(DocumentResult<T> result) {
    if (auto* error = std::get_if<DocumentError>(&result)) throw std::move(*error);
    return std::get<T>(std::move(result));
}

[[noreturn]] void reject(Code code, SchemaInfo schema, std::optional<std::uint64_t> field = {},
                         std::optional<std::uint64_t> row = {}) {
    DocumentError error{code, 0, field};
    error.path.profile = Profile::schema;
    error.path.schema = schema;
    error.path.field_id = field;
    error.path.logical_index = row;
    throw error;
}

void check_rules(const SchemaMigrationPlan& plan, const Options& options) {
    const auto& context = options.limits.context;
    const auto declared = [&](std::uint64_t id) {
        spend(context);
        auto field = std::ranges::lower_bound(plan.fields, id, {}, &SchemaFieldChange::id);
        if (field == plan.fields.end() || field->id != id || !field->target) {
            reject(Code::invalid_structure, plan.target, id);
        }
    };
    for (const auto& rule : options.constraints) {
        declared(rule.id);
        if ((rule.minimum_bytes && rule.maximum_bytes && *rule.minimum_bytes > *rule.maximum_bytes) ||
            (rule.minimum_items && rule.maximum_items && *rule.minimum_items > *rule.maximum_items)) {
            reject(Code::invalid_structure, plan.target, rule.id);
        }
    }
    for (const auto& rule : options.relations) {
        declared(rule.left);
        declared(rule.right);
        if (rule.relation < SchemaRelation::requires_present || rule.relation > SchemaRelation::less_equal) {
            reject(Code::invalid_structure, plan.target, rule.right);
        }
    }
}

} // namespace

// Descriptor defaults are read as logical values. For a dynamic field the
// writer needs the embedded discriminator again, in the target type width.
detail::MigrationFields detail::migration_fields(
    const DocumentReader& target, std::size_t max_bytes, const Context& context) {
    MigrationFields result;
    auto& [storage, fields, dynamic_defaults, remaining] = result;
    const auto view = target.schema_layout().value();
    const auto count = view.fields.size();
    const auto width = target.info().type_width;
    constexpr auto per_field = sizeof(SchemaFieldInput) + sizeof(Bytes);
    if (count > max_bytes / per_field) reject(Code::resource_limit, view.logical);
    remaining = max_bytes - count * per_field;
    auto [status, lease] = Lease::acquire(context, count * per_field);
    detail::require_status(status);
    storage = std::move(lease);
    fields.reserve(count);
    dynamic_defaults.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        spend(context);
        const auto& field = view.fields[i];
        const auto f = shape(view, i);
        if (f.type_id > static_cast<unsigned>(ValueType::dynamic)) {
            reject(Code::unsupported_feature, view.logical, field.id);
        }
        std::size_t fixed = 0;
        if (narrow_to_size(f.width, fixed) != BinaryError::none) {
            reject(Code::resource_limit, view.logical, field.id);
        }
        const auto type = static_cast<ValueType>(f.type_id);
        SchemaFieldInput input{field.id, type, fixed, f.optional, f.nullable, {}, f.allow_overflow};
        if (const auto& value = field.default_value) {
            std::span<const std::byte> data = value->bytes;
            if (type == ValueType::dynamic) {
                if (width > remaining || data.size() > remaining - width) {
                    reject(Code::resource_limit, view.logical, field.id);
                }
                const auto size = width + data.size();
                detail::require_status(storage.add(size), 0, field.id);
                remaining -= size;
                auto& encoded = dynamic_defaults.emplace_back(size);
                BinaryWriter writer(encoded);
                if (writer.write_uint_le(width, static_cast<unsigned>(value->type)) != BinaryError::none ||
                    writer.write_bytes(data) != BinaryError::none) {
                    reject(Code::invalid_width, view.logical, field.id);
                }
                data = encoded;
            }
            input.default_value = RecordValueInput{type, data};
        }
        fields.push_back(input);
    }
    return result;
}

namespace {
bool matches(const FieldValue& actual, RecordValueInput expected, std::size_t type_width) {
    if (expected.type == ValueType::dynamic) {
        BinaryReader reader(expected.bytes);
        std::uint64_t type = 0;
        if (reader.read_uint_le(type_width, type) != BinaryError::none ||
            type != static_cast<unsigned>(actual.type)) return false;
        expected.bytes = expected.bytes.subspan(type_width);
    } else if (actual.type != expected.type) {
        return false;
    }
    return std::ranges::equal(actual.bytes, expected.bytes);
}

void verify_candidate(const DocumentReader& source, const DocumentReader& target,
                      const Bytes& bytes, std::span<const RecordInput> rows, const Options& options) {
    const auto reader = checked(DocumentReader::open_memory(bytes, options.limits));
    if (auto error = reader.validate_all()) throw *error;
    const auto expected = target.schema_layout().value();
    const auto actual = reader.schema_layout();
    const auto schema = expected.logical;
    if (!actual || actual->profile != Profile::schema || actual->logical.id != schema.id ||
        actual->logical.revision != schema.revision || actual->mode != expected.mode ||
        actual->fields.size() != expected.fields.size() || reader.info().entry_count != rows.size() ||
        !detail::same_widths(reader.info(), widths_of(target)) ||
        !std::ranges::equal(source.features(), reader.features(), [](const auto& x, const auto& y) {
            return x.id == y.id && x.required == y.required && x.payload == y.payload;
        })) reject(Code::integrity_failure, schema);
    for (std::size_t i = 0; i < expected.fields.size(); ++i) {
        spend(options.limits.context);
        const auto& x = expected.fields[i];
        const auto& y = actual->fields[i];
        if (x.id != y.id || x.type_id != y.type_id || x.flags != y.flags ||
            x.width != y.width || !same_default(x, y)) reject(Code::integrity_failure, schema, x.id);
    }
    for (std::size_t row = 0; row < rows.size(); ++row) {
        for (std::size_t i = 0; i < expected.fields.size(); ++i) {
            spend(options.limits.context);
            const auto& field = expected.fields[i];
            const auto& cell = rows[row][i];
            auto compare = [&](bool resolved) {
                const auto value = checked(resolved ? reader.resolved_record_field(row, field.id)
                                                    : reader.record_field(row, field.id));
                if (cell) return value && matches(*value, *cell, reader.info().type_width);
                if (!resolved || !field.default_value) return !value;
                return value && value->type == field.default_value->type && value->bytes == field.default_value->bytes;
            };
            if (!compare(false) || !compare(true)) reject(Code::integrity_failure, schema, field.id, row);
        }
        if (auto error = validate_schema_record(reader, row, options.constraints, options.resolve_defaults)) {
            throw *error;
        }
        for (const auto& rule : options.relations) {
            if (auto error = validate_schema_relation(reader, row, rule, options.resolve_defaults)) throw *error;
        }
    }
}

DocumentResult<SchemaMigrationReport> process_file(
    const fs::path& file, const fs::path& catalog, SchemaCatalogKey key,
    const fs::path* destination, Options& options) {
    return detail::translate_document_result([&]() -> DocumentResult<SchemaMigrationReport> {
        auto& limits = options.limits;
        const auto& context = limits.context;
        detail::context_checkpoint(context);
        auto entry = checked(open_schema_layout(catalog, key, options.max_catalog_bytes, limits));
        if (!entry) reject(Code::constraint_violation, key.logical);
        const auto& target = *entry;
        if (!target.features().empty() || target.type_registry()) reject(Code::unsupported_feature, key.logical);
        // Bound repeated random lookups in both variable-layout scans.
        if (!limits.list_checkpoint_interval) limits.list_checkpoint_interval = 1;
        const auto source = checked(DocumentReader::open_file(file, limits));
        if (source.type_registry()) reject(Code::unsupported_feature, key.logical);
        const auto plan = checked(compare_schema_layouts(source, target, options.max_bytes, context));
        if (plan.source.id != key.logical.id || key.logical.revision <= plan.source.revision) {
            reject(Code::unsupported_feature, key.logical);
        }
        check_rules(plan, options);
        const auto inputs = detail::migration_fields(target, options.max_bytes, context);
        SchemaMigrationReport report{};
        Lease candidate;
        auto bytes = checked(detail::run_migration(
            source, key.logical, inputs.fields, static_cast<SchemaLayout>(plan.target_mode), plan.target_widths,
            options.max_bytes, context, report, [&](const Bytes& data, std::span<const RecordInput> rows) {
                auto [status, lease] = Lease::acquire(context, data.capacity());
                detail::require_status(status);
                candidate = std::move(lease);
                verify_candidate(source, target, data, rows, options);
            }));
        detail::context_checkpoint(context);
        if (destination) {
            auto error = options.durable ? publish_durable_snapshot(*destination, bytes, limits)
                                         : publish_snapshot(*destination, bytes, limits);
            if (error) return *error;
        }
        return report;
    });
}
} // namespace

DocumentResult<SchemaMigrationReport> preview_schema_file(
    const fs::path& source, const fs::path& catalog, SchemaCatalogKey key, SchemaMigrationOptions options) {
    return process_file(source, catalog, key, nullptr, options);
}

DocumentResult<SchemaMigrationReport> migrate_schema_file(
    const fs::path& source, const fs::path& catalog, SchemaCatalogKey key,
    const fs::path& destination, SchemaMigrationOptions options) {
    return process_file(source, catalog, key, &destination, options);
}

std::optional<DocumentError> fit_schema_block_file(
    const fs::path& source, const fs::path& destination, std::uint64_t field_id,
    std::size_t max_capacity, std::size_t max_bytes, ReadLimits limits, bool durable) {
    const SchemaCapacityLimit limit{field_id, max_capacity};
    return fit_schema_fields_file(source, destination, std::span{&limit, 1}, max_bytes, std::move(limits), durable);
}

template<class Fit>
static std::optional<DocumentError> publish_fitted_block(
    const fs::path& source, const fs::path& destination, ReadLimits limits, bool durable, Fit fit) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(limits.context);
        if (!limits.list_checkpoint_interval) limits.list_checkpoint_interval = 1;
        const auto reader = checked(DocumentReader::open_file(source, limits));
        auto bytes = checked(fit(reader));
        auto [status, lease] = Lease::acquire(limits.context, bytes.capacity());
        detail::require_status(status);
        detail::context_checkpoint(limits.context);
        return durable ? publish_durable_snapshot(destination, bytes, limits)
                       : publish_snapshot(destination, bytes, limits);
    });
}

std::optional<DocumentError> fit_schema_fields_file(
    const fs::path& source, const fs::path& destination, std::span<const SchemaCapacityLimit> selection,
    std::size_t max_bytes, ReadLimits limits, bool durable) {
    return publish_fitted_block(source, destination, std::move(limits), durable, [&](const auto& reader) {
        return fit_schema_fields(reader, selection, max_bytes);
    });
}

std::optional<DocumentError> fit_schema_overflows_file(
    const fs::path& source, const fs::path& destination, SchemaGrowthBudget budget,
    std::size_t max_bytes, ReadLimits limits, bool durable) {
    return publish_fitted_block(source, destination, std::move(limits), durable, [&](const auto& reader) {
        return fit_schema_overflows(reader, budget, max_bytes);
    });
}

DocumentResult<SchemaCatalogKey> grow_schema_layout(
    const std::filesystem::path& directory, SchemaCatalogKey key,
    std::uint64_t field_id, std::size_t capacity, std::size_t max_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<SchemaCatalogKey> {
        detail::context_checkpoint(limits.context);
        if (key.layout_revision == UINT64_MAX) return DocumentError{Code::constraint_violation, 0, field_id};
        auto opened = open_schema_layout(directory, key, max_bytes, limits);
        if (auto* error = std::get_if<DocumentError>(&opened)) return *error;
        const auto& source = std::get<std::optional<DocumentReader>>(opened);
        if (!source) return DocumentError{Code::invalid_structure, 0, field_id};
        auto grown = grow_schema_block(*source, field_id, capacity, max_bytes, limits.context);
        if (auto* error = std::get_if<DocumentError>(&grown)) return *error;
        const auto& bytes = std::get<std::vector<std::byte>>(grown);
        auto [status, lease] = OperationContext::AllocationLease::acquire(limits.context, bytes.capacity());
        detail::require_status(status);
        ++key.layout_revision;
        if (auto error = publish_schema_layout(directory, key, bytes, max_bytes, limits)) return *error;
        return key;
    });
}

} // namespace ddm
