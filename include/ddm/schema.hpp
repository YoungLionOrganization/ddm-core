// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/numeric.hpp"
#include "ddm/writer.hpp"

#include <functional>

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

enum class SchemaRelation { requires_present, equal, less, less_equal };

struct SchemaFieldRelation {
    std::uint64_t left;
    SchemaRelation relation;
    std::uint64_t right;
};

// Check one pair of declared IDs. Presence includes explicit NULL. Numeric
// relations require two non-null INT, UINT or DECIMAL operands. An unsatisfied
// relation identifies the right field. Missing or invalid operands identify
// the offending field. No predicate is read from the document.
[[nodiscard]] std::optional<DocumentError> validate_schema_relation(
    const DocumentReader& reader, std::uint64_t ordinal, SchemaFieldRelation rule,
    bool resolve_defaults = false, DecimalLimits limits = {});

// Replace [first, first + erase_count) with all rows from an identically
// described SchemaDDM document. An empty replacement span deletes rows.
// The result owns its bytes. Neither source buffer is modified.
[[nodiscard]] DocumentResult<std::vector<std::byte>> splice_schema_records(
    std::span<const std::byte> source, std::uint64_t first, std::uint64_t erase_count,
    std::span<const std::byte> replacement = {}, std::size_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

// Re-encode SchemaDDM records under the same schema ID and a newer revision.
// Match fields by ID. Preserve absence and explicit null. Reject removals,
// incompatible defaults and conversions that could discard data.
[[nodiscard]] DocumentResult<std::vector<std::byte>> migrate_schema_records(
    const DocumentReader& source, SchemaInfo target, std::span<const SchemaFieldInput> fields,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});

// Full rewrite estimate for a supported, lossless migration. Cell counts
// describe the target before applying defaults, including added fields.
struct SchemaMigrationReport {
    SchemaInfo source;
    SchemaInfo target;
    std::uint8_t source_mode;
    SchemaLayout target_layout;
    bool metadata_widths_changed;
    std::uint64_t rows;
    std::uint64_t source_bytes;
    std::uint64_t target_bytes;
    std::size_t retained_fields;
    std::size_t added_fields;
    std::size_t missing_cells;
    std::size_t missing_with_default;
    std::size_t explicit_nulls;
};

// Run the same conversion and validation as migrate_schema_records, discard
// its in-memory output and never publish. Unsupported or lossy changes
// return the migration error, never a successful estimate.
[[nodiscard]] DocumentResult<SchemaMigrationReport> preview_schema_migration(
    const DocumentReader& source, SchemaInfo target, std::span<const SchemaFieldInput> fields,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});

// A descriptor-only inventory, ordered by stable ID. A missing side means
// addition or removal. Positions are zero-based. SchemaDDM carries no names.
struct SchemaFieldShape {
    std::size_t position;
    std::uint64_t type_id;
    std::uint64_t width;
    bool optional;
    bool nullable;
    bool has_default;
    bool allow_overflow;
};

struct SchemaFieldChange {
    std::uint64_t id;
    std::optional<SchemaFieldShape> source, target;
    bool default_encoding_changed = false;
};

// Move-only. The lease covers the owned field vector for the plan lifetime.
struct SchemaMigrationPlan {
    SchemaInfo source, target;
    std::uint64_t rows;
    std::uint8_t source_mode, target_mode;
    MetadataWidths source_widths, target_widths;
    OperationContext::AllocationLease allocation;
    std::vector<SchemaFieldChange> fields;
};

// Compare two descriptors even if the requested transition would lose data.
// The target must be an empty 1.1 SchemaDDM. No row conversion is attempted.
[[nodiscard]] DocumentResult<SchemaMigrationPlan> compare_schema_layouts(
    const DocumentReader& source, const DocumentReader& descriptor,
    std::size_t max_bytes = 4 * 1024 * 1024, std::shared_ptr<OperationContext> context = {});

struct SchemaCatalogKey {
    SchemaInfo logical;
    std::uint64_t layout_id;
    std::uint64_t layout_revision;
};

// Persist a validated zero-record SchemaDDM descriptor at a fresh key in a
// caller-controlled directory. On POSIX the file and directory are synced.
[[nodiscard]] std::optional<DocumentError> publish_schema_layout(
    const std::filesystem::path& directory, SchemaCatalogKey key,
    std::span<const std::byte> descriptor, std::size_t max_bytes = 4 * 1024 * 1024,
    ReadLimits limits = {});

// Read a matching catalog entry. An absent key returns an empty optional.
// The returned reader owns the file and lends its physical descriptor.
[[nodiscard]] DocumentResult<std::optional<DocumentReader>> open_schema_layout(
    const std::filesystem::path& directory, SchemaCatalogKey key,
    std::size_t max_bytes = 4 * 1024 * 1024, ReadLimits limits = {});

struct SchemaCatalogMatch {
    SchemaCatalogKey key;
    DocumentReader descriptor;
};

// Scan a stable caller-controlled directory. Count every entry against
// max_entries and validate only the highest canonical matching revision.
// No match returns an empty optional. An invalid head returns an error.
[[nodiscard]] DocumentResult<std::optional<SchemaCatalogMatch>> open_latest_schema_layout(
    const std::filesystem::path& directory, SchemaInfo logical, std::uint64_t layout_id,
    std::size_t max_entries, std::size_t max_bytes = 4 * 1024 * 1024, ReadLimits limits = {});

struct SchemaLayoutSummary {
    SchemaCatalogKey key;
    std::uint8_t mode;
    std::size_t field_count;
};

// Validate all canonical entries for one logical revision in a stable,
// caller-controlled directory. Order by layout ID then physical revision.
// Count all names against max_entries. max_bytes applies to each file.
[[nodiscard]] DocumentResult<std::vector<SchemaLayoutSummary>> list_schema_layouts(
    const std::filesystem::path& directory, SchemaInfo logical,
    std::size_t max_entries, std::size_t max_matches,
    std::size_t max_bytes = 4 * 1024 * 1024, ReadLimits limits = {});

// Return every verified catalog alias with the same physical descriptor
// and ordered features. Validate rows but ignore their values and count.
// max_candidates includes nonmatching layouts in this logical revision.
[[nodiscard]] DocumentResult<std::vector<SchemaLayoutSummary>> match_schema_layouts(
    const std::filesystem::path& directory, const DocumentReader& source,
    std::size_t max_entries, std::size_t max_candidates,
    std::size_t max_bytes = 4 * 1024 * 1024, ReadLimits limits = {});

struct SchemaBatchFile {
    std::filesystem::path path;
    SchemaCatalogKey key;
};

struct SchemaBatchLimits {
    std::size_t max_blocks;
    std::uint64_t max_source_bytes;
    std::uint64_t max_rows;
    std::size_t max_catalog_bytes = 4 * 1024 * 1024;
};

struct SchemaBatchRow {
    std::size_t block_index;
    SchemaCatalogKey key;
    std::uint64_t local_row;
    DocumentReader reader;

    [[nodiscard]] DocumentResult<std::optional<FieldValue>> record_field(std::uint64_t id) const {
        return reader.record_field(local_row, id);
    }
    [[nodiscard]] DocumentResult<std::optional<FieldValue>> resolved_record_field(std::uint64_t id) const {
        return reader.resolved_record_field(local_row, id);
    }
};

struct SchemaBatchRange {
    std::size_t block_index;
    SchemaCatalogKey key;
    std::uint64_t global_row;
    std::uint64_t local_row;
    std::uint64_t row_count;
    std::uint64_t offset; // Absolute within the original block file.
    std::uint64_t length;
};

struct SchemaBatchSegment {
    SchemaBatchRange range;
    ByteView data;
};

// Move-only page. A copied ByteView retains its bytes independently.
class SchemaBatchPage {
public:
    [[nodiscard]] std::span<const SchemaBatchSegment> segments() const & noexcept { return segments_; }
    std::span<const SchemaBatchSegment> segments() const && = delete;

private:
    friend class SchemaBatch;
    SchemaBatchPage() = default;
    OperationContext::AllocationLease storage_;
    std::vector<SchemaBatchSegment> segments_;
};

// Open exact catalog bindings in input order. Keep the directory stable
// during open and the files unchanged for the lifetime of all reader copies.
class SchemaBatch {
public:
    [[nodiscard]] static DocumentResult<SchemaBatch> open(
        const std::filesystem::path& directory, std::span<const SchemaBatchFile> files,
        SchemaBatchLimits bounds, ReadLimits limits = {});

    [[nodiscard]] std::uint64_t row_count() const noexcept {
        return blocks_.empty() ? 0 : blocks_.back().end;
    }
    // Empty optional for an out-of-range global row. The result retains its reader.
    [[nodiscard]] DocumentResult<std::optional<SchemaBatchRow>> locate(std::uint64_t row) const;

    // Global ordinal, verified row and stored extents in this reader's descriptor
    // order. Both arguments are borrowed for the callback. Keep the batch stable
    // throughout the scan. False stops all blocks. Callback exceptions propagate.
    using RecordVisitor = std::function<bool(std::uint64_t, const SchemaBatchRow&,
                                             std::span<const RecordFieldExtent>)>;
    [[nodiscard]] std::optional<DocumentError> visit_records(const RecordVisitor& visitor) const;

    // Plan [first, first + count) in input order, one range per nonempty
    // intersection. max_bytes counts complete encoded records across files.
    [[nodiscard]] DocumentResult<std::vector<SchemaBatchRange>> plan_range(
        std::uint64_t first, std::uint64_t count, std::size_t max_segments,
        std::uint64_t max_bytes) const;

    // Read complete record frames after checking the entire plan.
    [[nodiscard]] DocumentResult<SchemaBatchPage> read_page(
        std::uint64_t first, std::uint64_t count, std::size_t max_segments,
        std::uint64_t max_bytes) const;

private:
    [[nodiscard]] DocumentResult<std::vector<SchemaBatchRange>> make_plan(
        std::uint64_t first, std::uint64_t count, std::size_t max_segments,
        std::uint64_t max_bytes, OperationContext::AllocationLease& storage) const;
    SchemaBatch() = default;
    struct Block {
        std::uint64_t end;
        SchemaCatalogKey key;
        DocumentReader reader;
    };
    std::shared_ptr<OperationContext> context_;
    OperationContext::AllocationLease storage_;
    std::vector<Block> blocks_;
};

// Rewrite one independent mode 9 SchemaDDM block with a strictly larger
// inline capacity. Preserve logical identity and existing metadata widths.
[[nodiscard]] DocumentResult<std::vector<std::byte>> grow_schema_block(
    const DocumentReader& source, std::uint64_t field_id, std::size_t capacity,
    std::size_t max_bytes = 64 * 1024 * 1024, std::shared_ptr<OperationContext> context = {});

// Grow one mode 9 or 12 field to its largest stored payload, up to max_capacity.
// No growth or a ceiling below the required width yields constraint_violation.
[[nodiscard]] DocumentResult<std::vector<std::byte>> fit_schema_block(
    const DocumentReader& source, std::uint64_t field_id, std::size_t max_capacity,
    std::size_t max_bytes = 64 * 1024 * 1024, std::shared_ptr<OperationContext> context = {});

// Fit one independent mode 9 or 12 file and publish a fresh snapshot. Existing
// targets are never replaced. Durable publication follows storage.hpp,
// including the visible durability_uncertain outcome.
[[nodiscard]] std::optional<DocumentError> fit_schema_block_file(
    const std::filesystem::path& source, const std::filesystem::path& destination,
    std::uint64_t field_id, std::size_t max_capacity,
    std::size_t max_bytes = 64 * 1024 * 1024, ReadLimits limits = {}, bool durable = false);

struct SchemaCapacityLimit {
    std::uint64_t field_id;
    std::size_t max_capacity;
};

// Fit a nonempty selection of distinct fields in one mode 9 or 12 block.
// Every field must grow within its own ceiling. Selection order is immaterial.
[[nodiscard]] DocumentResult<std::vector<std::byte>> fit_schema_fields(
    const DocumentReader& source, std::span<const SchemaCapacityLimit> selection,
    std::size_t max_bytes = 64 * 1024 * 1024, std::shared_ptr<OperationContext> context = {});

// Publish the complete fitted block using the same fresh snapshot contract.
[[nodiscard]] std::optional<DocumentError> fit_schema_fields_file(
    const std::filesystem::path& source, const std::filesystem::path& destination,
    std::span<const SchemaCapacityLimit> selection,
    std::size_t max_bytes = 64 * 1024 * 1024, ReadLimits limits = {}, bool durable = false);

struct SchemaGrowthBudget {
    std::size_t max_capacity; // Applies only to columns that grow.
    std::size_t max_added_slot_bytes; // Across all rows, before tail savings.
};

struct SchemaFieldGrowth {
    std::uint64_t id;
    std::size_t capacity;
    std::size_t proposed_capacity;
    std::uint64_t overflow_count;
    std::uint64_t tail_bytes;
};

class SchemaGrowthPreview {
public:
    std::size_t rows = 0;
    std::size_t added_slot_bytes = 0;
    std::uint64_t removed_tail_bytes = 0;
    std::uint64_t projected_bytes = 0;

    // Descriptor order. The span borrows this report's storage.
    [[nodiscard]] std::span<const SchemaFieldGrowth> fields() const & noexcept { return fields_; }
    std::span<const SchemaFieldGrowth> fields() const && = delete;

private:
    friend DocumentResult<SchemaGrowthPreview> preview_schema_overflows(
        const DocumentReader&, SchemaGrowthBudget, std::size_t);
    OperationContext::AllocationLease storage_;
    std::vector<SchemaFieldGrowth> fields_;
};

// Estimate unchanged-width geometry without encoding. This does not guarantee
// a writable target. max_report_bytes bounds the owned field array.
[[nodiscard]] DocumentResult<SchemaGrowthPreview> preview_schema_overflows(
    const DocumentReader& source, SchemaGrowthBudget budget, std::size_t max_report_bytes);

// Fit every overflowing column in one mode 9 or 12 block. No growth or
// exceeding either policy limit is a constraint violation.
[[nodiscard]] DocumentResult<std::vector<std::byte>> fit_schema_overflows(
    const DocumentReader& source, SchemaGrowthBudget budget,
    std::size_t max_bytes = 64 * 1024 * 1024, std::shared_ptr<OperationContext> context = {});

[[nodiscard]] std::optional<DocumentError> fit_schema_overflows_file(
    const std::filesystem::path& source, const std::filesystem::path& destination,
    SchemaGrowthBudget budget, std::size_t max_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {}, bool durable = false);

// Publish the next physical revision of an existing mode 9 catalog entry.
// Same directory requirements as publish_schema_layout. Never rewrite rows.
[[nodiscard]] DocumentResult<SchemaCatalogKey> grow_schema_layout(
    const std::filesystem::path& directory, SchemaCatalogKey key,
    std::uint64_t field_id, std::size_t capacity,
    std::size_t max_bytes = 4 * 1024 * 1024, ReadLimits limits = {});

// Borrowed rule spans need only live for the duration of the call.
// max_bytes also bounds the migration's intermediate row and cell tables.
struct SchemaMigrationOptions {
    ReadLimits limits{};
    std::size_t max_bytes = 64 * 1024 * 1024;
    std::size_t max_catalog_bytes = 4 * 1024 * 1024;
    std::span<const SchemaFieldConstraint> constraints{};
    std::span<const SchemaFieldRelation> relations{};
    bool resolve_defaults = false;
    bool durable = false;
};

// Both calls read the current catalog and input, convert and verify all rows.
// A missing catalog key returns constraint_violation. Preview never stages.
// Publication uses a fresh snapshot only. A durable directory-sync failure
// can leave the candidate visible (durability_uncertain).
[[nodiscard]] DocumentResult<SchemaMigrationReport> preview_schema_file(
    const std::filesystem::path& source, const std::filesystem::path& catalog,
    SchemaCatalogKey key, SchemaMigrationOptions options = {});

[[nodiscard]] DocumentResult<SchemaMigrationReport> migrate_schema_file(
    const std::filesystem::path& source, const std::filesystem::path& catalog,
    SchemaCatalogKey key, const std::filesystem::path& destination,
    SchemaMigrationOptions options = {});

}  // namespace ddm
