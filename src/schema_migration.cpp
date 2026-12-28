// SPDX-License-Identifier: LGPL-3.0-only
// Catalog migration and descriptor comparison, DDM-05, 2026-12-28.
#include "ddm/schema.hpp"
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
                match->default_encoding_changed = !same_default(a->fields[match->source->position], field);
            }
        }
        for (auto& change : changes) {
            if (!change.target) change.default_encoding_changed = change.source->has_default;
        }
        if (changes.size() != original.size()) std::ranges::sort(changes, {}, id);
        return plan;
    });
}
} // namespace ddm
