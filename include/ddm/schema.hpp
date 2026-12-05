// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "ddm/numeric.hpp"
#include "ddm/writer.hpp"

namespace ddm {

struct SchemaFieldConstraint {
    std::uint64_t id;
    bool required = false;
    bool nullable = true;
    std::span<const ValueType> allowed_types{};
    std::optional<std::size_t> minimum_bytes{};
    std::optional<std::size_t> maximum_bytes{};
    std::optional<FieldValue> minimum_value{};
    std::optional<FieldValue> maximum_value{};
    std::optional<std::uint64_t> minimum_items{};
    std::optional<std::uint64_t> maximum_items{};
};

// Apply caller-supplied logical rules to one existing record, independently
// of its physical layout. Lengths count payload bytes, and MAP counts pairs.
// If resolve_defaults is true, a descriptor default is considered for a
// missing field. Explicit NULL is governed by nullable and is never replaced.
// A constraint violation identifies the rule's field ID.
[[nodiscard]] std::optional<DocumentError> validate_schema_record(
    const DocumentReader& reader, std::uint64_t ordinal, std::span<const SchemaFieldConstraint> rules,
    bool resolve_defaults = false, DecimalLimits limits = {});

// Re-encode SchemaDDM records under the same schema ID and a newer revision.
// Match fields by ID. Preserve absence and explicit null. Reject removals,
// incompatible defaults and conversions that could discard data.
[[nodiscard]] DocumentResult<std::vector<std::byte>> migrate_schema_records(
    const DocumentReader& source, SchemaInfo target, std::span<const SchemaFieldInput> fields,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_bytes = 64 * 1024 * 1024);

}  // namespace ddm
