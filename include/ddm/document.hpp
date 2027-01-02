// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/context.hpp"
#include "ddm/transform.hpp"
#include "ddm/view.hpp"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace ddm {

enum class DocumentErrorCode {
    io_error,
    truncated_input,
    invalid_magic,
    invalid_width,
    unsupported_feature,
    invalid_structure,
    invalid_utf8,
    resource_limit,
    provider_unavailable,
    integrity_failure,
    destination_exists,
    key_unavailable,
    durability_uncertain,
    constraint_violation,
    cancelled,
    conflict,
};

enum class Profile { standard = 1, schema = 2, packed = 3, delta = 0x0d, blob = 0x10, container = 0x14 };

struct FormatVersion {
    std::uint8_t major;
    std::uint8_t minor;
    bool operator==(const FormatVersion&) const = default;
};

struct SchemaInfo {
    std::uint64_t id;
    std::uint64_t revision;
};

struct DiagnosticPath {
    std::optional<Profile> profile{};
    std::optional<FormatVersion> version{};
    std::vector<std::uint64_t> section_chain{};
    std::optional<SchemaInfo> schema{};
    std::optional<std::uint64_t> field_id{};
    std::optional<std::uint64_t> logical_index{};
};

struct DocumentError {
    DocumentErrorCode code;
    std::uint64_t offset;
    std::optional<std::uint64_t> field_id;
    DiagnosticPath path{};
};

template<class T>
using DocumentResult = std::variant<T, DocumentError>;

using BlobIdentity = std::array<std::byte, 16>;

struct ReadLimits {
    std::size_t max_header_bytes = 64 * 1024;
    std::uint64_t max_fields = 100'000;
    std::size_t max_container_depth = 16;
    std::size_t max_value_bytes = 16 * 1024 * 1024;
    std::size_t max_value_depth = 64;
    std::function<std::optional<Aes256Key>(std::uint64_t)> section_key{};
    std::uint64_t max_file_bytes = std::numeric_limits<std::uint64_t>::max();
    // Per validate_all() call, shared by all nested documents.
    std::uint64_t max_validation_bytes = 1024ULL * 1024 * 1024;
    std::uint64_t max_validation_nodes = 1'000'000;
    std::uint64_t max_decompressed_chunk_bytes = std::numeric_limits<std::uint64_t>::max();
    // Zero disables the optional expansion ratio cap. Raw chunks are exempt.
    std::uint64_t max_decompression_ratio = 0;
    std::uint64_t max_canonical_work = 64ULL * 1024 * 1024;
    std::function<std::optional<Aes256Key>(std::uint64_t)> blob_key{};
    // Cumulative parser allocation charges per open, section or validate_all.
    std::uint64_t max_reader_allocation_bytes = 1024ULL * 1024 * 1024;
    // Optional unified operation budget and cancellation context.
    std::shared_ptr<OperationContext> context{};
    // Nonzero indexes every Nth frame in list modes 0 and 1 and variable
    // record layouts at open, without decoding their payloads.
    // Zero keeps lazy frame discovery and allocates no checkpoints.
    std::uint64_t list_checkpoint_interval = 0;
    // Verify field framing at open and retain extents by registry slot.
    // Payload validation remains selective until validate_all().
    bool index_fields = false;
    // Optional nonthrowing, thread-safe observer of physical source reads.
    // Direct shared/mapped spans do not issue reads.
    std::function<void(std::uint64_t, std::size_t)> trace_read{};
    // Upper bound per mapping, rounded down to the OS granularity.
    // Zero forces buffered access. Retained slices pin evicted windows.
    std::size_t mapping_window_bytes = 1024 * 1024;
    // DDM-03 (2026-12-25). Opting into concurrent stream decoding requires
    // a thread-safe, stable key resolver. At most eight tasks per batch.
    // The byte cap covers speculative chunk buffers. Larger individual
    // chunks use the serial path under the ordinary operation limits.
    std::size_t blob_workers = 1;
    std::uint64_t blob_parallel_bytes = 16 * 1024 * 1024;
    // Optional nonthrowing thread-safe observer after chunk verification.
    std::function<void(std::uint64_t)> blob_verified{};
};

enum class RootKind { fields, list, sections, mixed };

enum class ValueType { null = 0, boolean = 1, integer = 2, unsigned_integer = 3, floating = 4, string = 5, bytes = 6,
    decimal = 7, timestamp = 8, duration = 9,
    record = 0x10, list = 0x11, map = 0x12, set = 0x13, tuple = 0x14, reference = 0x15, union_value = 0x19, opaque = 0x1a, dynamic = 0x1b };

struct TypedValueInput {
    ValueType type = ValueType::null;
    std::span<const std::byte> bytes{};
};

enum class PathSegmentKind {
    field_id,
    field_name,
    index,
    map_key,
    union_branch,
    dynamic_inner,
};

struct NestedPathSegment {
    PathSegmentKind kind = PathSegmentKind::field_id;
    std::uint64_t id_or_index = 0;
    std::string_view field_name{};
    TypedValueInput key{};
    ValueType expected_type = ValueType::null;
};

struct FeatureEnvelope {
    std::uint16_t id;
    bool required;
    std::vector<std::byte> payload;
};

struct DocumentInfo {
    Profile profile;
    RootKind root;
    std::uint64_t file_bytes;
    std::uint64_t header_bytes;
    std::uint64_t entry_count;
    std::size_t id_width;
    std::size_t type_width;
    std::size_t length_width;
    std::size_t ref_width;
    std::size_t offset_width;
};

struct FieldRegistryEntry {
    std::uint64_t id;
    std::uint64_t type_id;
    std::string_view name;
};

using StableTypeIdentity = std::array<std::byte, 16>;

struct TypeRegistryIdentity {
    StableTypeIdentity id;
    std::uint64_t revision;
};

struct TypeDefinition {
    std::uint16_t local_id;
    StableTypeIdentity stable_id;
    std::uint64_t revision;
    ValueType base;
    std::string_view name_space;
    std::string_view name;
};

// Half-open chunk indices and encoded byte offsets to replace. The byte
// range includes the affected chunk headers. Keep the indicated logical
// bytes before and after the edit when rebuilding those chunks.
struct BlobSplicePlan {
    std::uint64_t first_chunk;
    std::uint64_t past_last_chunk;
    std::uint64_t stored_begin;
    std::uint64_t stored_end;
    std::uint64_t keep_prefix;
    std::uint64_t keep_suffix;
    std::uint64_t result_bytes;
    bool operator==(const BlobSplicePlan&) const = default;
};

struct SectionEdge {
    std::uint64_t source, target;
    auto operator<=>(const SectionEdge&) const = default;
};

struct SectionGraph {
    OperationContext::AllocationLease allocation;
    std::vector<SectionEdge> edges;
};

// Explicitly authorize section_key lookups during container relocation.
// Authenticated identity and stored envelope must remain unchanged.
enum class SectionRelocationPolicy { plaintext_only, preserve_authenticated };

struct SectionInfo {
    std::uint64_t id;
    std::uint64_t profile;
    bool required;
    bool encrypted;
    std::uint64_t offset;
    std::uint64_t length;
};

// Registered scalars retain their document-local type ID. Resolve it
// with the originating reader's type_definition() before interpreting bytes.
struct ScalarFieldInfo {
    ValueType type;
    std::uint64_t length;
};

struct FieldValue {
    ValueType type;
    // Integer payloads retain their full little-endian representation.
    std::vector<std::byte> bytes;
};

enum class RecordStorage { missing, null_value, payload };

struct RecordFieldExtent {
    RecordStorage storage = RecordStorage::missing;
    // Absolute payload range, including a dynamic discriminator if present.
    // Only meaningful for payload, which can itself have zero length.
    std::uint64_t offset = 0;
    std::uint64_t length = 0;
};

struct SchemaFieldLayout {
    std::uint64_t id;
    std::uint64_t type_id;
    // A zero width denotes inline or tail storage except in capacity mode,
    // where width is the inline capacity.
    std::uint64_t width;
    std::uint64_t flags;
    std::optional<FieldValue> default_value;
};

struct SchemaLayoutView {
    SchemaInfo logical;
    Profile profile;
    std::uint8_t mode;
    std::span<const SchemaFieldLayout> fields;
};

struct DeltaInfo {
    std::uint64_t base_bytes;
    std::uint64_t target_bytes;
    Sha256Digest base_digest;
    Sha256Digest target_digest;
};

struct StoredDeltaEdit {
    std::uint64_t offset;
    std::uint64_t remove_bytes;
    std::vector<std::byte> inserted;
};

struct MapEntry {
    FieldValue key;
    FieldValue value;
};

struct DecimalParts {
    std::span<const std::byte> coefficient;
    std::span<const std::byte> exponent;
};

namespace detail { struct ListScratch; }

class MemorySource;

class DocumentReader {
    struct State;

public:
    // Retains parsed declarations and their ancestor scopes. Pointers returned
    // by accessors borrow from the binding. No document body access is needed.
    class FieldBinding {
    public:
        [[nodiscard]] std::uint64_t id() const noexcept;
        [[nodiscard]] ValueType declared_type() const noexcept;
        // DYNAMIC has no single storage type until an instance is decoded.
        [[nodiscard]] std::optional<ValueType> storage_type() const noexcept;
        [[nodiscard]] const FieldRegistryEntry* entry() const noexcept { return entry_; }
        [[nodiscard]] const SchemaFieldLayout* column() const noexcept { return column_; }
        [[nodiscard]] std::optional<SchemaInfo> schema_info() const noexcept;
        [[nodiscard]] std::optional<TypeRegistryIdentity> type_registry() const noexcept;
        [[nodiscard]] const TypeDefinition* custom_type() const noexcept;
        // Same starting reader state, ordered section IDs and local field ID.
        [[nodiscard]] bool same_declaration(const FieldBinding& other) const noexcept;

    private:
        friend class DocumentReader;
        FieldBinding(std::shared_ptr<const State> scope, std::size_t hops,
                     const FieldRegistryEntry* entry, const SchemaFieldLayout* column)
            : scope_(std::move(scope)), hops_(hops), entry_(entry), column_(column) {}
        std::shared_ptr<const State> scope_;
        std::size_t hops_;
        const FieldRegistryEntry* entry_;
        const SchemaFieldLayout* column_;
    };

    // Resolve a declaration by field_id or unique field_name (schema by ID
    // only). Explicit section IDs are relative to this reader. No inheritance.
    [[nodiscard]] DocumentResult<std::optional<FieldBinding>> bind_field(
        const NestedPathSegment& selector, std::span<const std::uint64_t> sections = {}) const;

    // Memory input must remain alive and unchanged for every copy of the reader.
    [[nodiscard]] static DocumentResult<DocumentReader>
    open_memory(std::span<const std::byte> bytes, ReadLimits limits = {});
    // Share an immutable buffer with readers and any views that outlive them.
    [[nodiscard]] static DocumentResult<DocumentReader>
    open_shared_memory(std::shared_ptr<const std::vector<std::byte>> bytes, ReadLimits limits = {});
    // Retain the selected window. Document offsets start at zero within it.
    [[nodiscard]] static DocumentResult<DocumentReader>
    open_source(const MemorySource& source, ReadLimits limits = {});
    // File contents must remain unchanged while the reader is in use.
    [[nodiscard]] static DocumentResult<DocumentReader>
    open_file(const std::filesystem::path& path, ReadLimits limits = {});
    // Map a stable file read-only, falling back to bounded file I/O when
    // the platform cannot map it. Do not mutate or truncate mapped bytes.
    [[nodiscard]] static DocumentResult<DocumentReader>
    open_mapped(const std::filesystem::path& path, ReadLimits limits = {});
    [[nodiscard]] bool is_mapped() const noexcept;

    // Directory order. The span borrows storage from this reader and its copies.
    [[nodiscard]] std::span<const SectionInfo> sections() const noexcept;
    // Validate all children. Return sorted unique immediate section pairs.
    // The cap counts decoded references before deduplication.
    [[nodiscard]] DocumentResult<SectionGraph> section_dependencies(
        std::size_t max_references = 1'000'000) const;
    // Directory order, one open child at a time. Unknown optional sections
    // have a null child. Copy the reader to retain it beyond the call.
    using SectionVisitor = std::function<bool(const SectionInfo&, const DocumentReader*)>;
    [[nodiscard]] std::optional<DocumentError> visit_sections(const SectionVisitor& visitor) const;
    // Return the stored extent without parsing or authenticating it. This includes
    // opaque optional sections and ciphertext. Use section() to open logical data.
    [[nodiscard]] DocumentResult<std::optional<ByteView>> section_bytes(std::uint64_t id) const;
    // Copy stored bytes without decrypting or authenticating them. False means
    // absent. An I/O failure or cancellation may leave a prefix in the sink.
    [[nodiscard]] DocumentResult<bool> stream_section_bytes(std::uint64_t id, std::ostream& output) const;
    [[nodiscard]] DocumentResult<std::optional<DocumentReader>> section(std::uint64_t id) const;
    [[nodiscard]] DocumentResult<DocumentReader> resolve_reference(const FieldValue& value) const;
    // Registry declarations in wire order, including declarations with no root value.
    // The span and names borrow storage from this reader and its copies.
    [[nodiscard]] std::span<const FieldRegistryEntry> field_registry() const noexcept;
    [[nodiscard]] const FieldRegistryEntry* field_definition(std::uint64_t id) const noexcept;
    // Names need not be unique. Return every matching ID in declaration order.
    [[nodiscard]] std::vector<std::uint64_t> field_ids(std::string_view name) const;
    [[nodiscard]] FormatVersion version() const noexcept;
    // The view borrows storage from this reader and its copies.
    [[nodiscard]] std::span<const FeatureEnvelope> features() const noexcept;
    [[nodiscard]] DocumentInfo info() const noexcept;
    [[nodiscard]] Profile profile() const noexcept;
    [[nodiscard]] RootKind root_kind() const noexcept;
    [[nodiscard]] DocumentResult<std::optional<FieldValue>> at(std::uint64_t index) const;
    // Visit stored fields in wire order. Values live through the callback.
    // Return false to leave the remaining frames unchecked.
    using FieldVisitor = std::function<bool(std::uint64_t, const FieldValue&)>;
    [[nodiscard]] std::optional<DocumentError> visit_fields(const FieldVisitor& visitor) const;
    // Logical order for modes 0–4 and PackedDDM 7–9. Copy values to retain
    // them beyond a callback. Use validate_all for unused dictionary entries.
    // Returning false stops before the next frame, leaving its bytes unchecked.
    using ListVisitor = std::function<bool(std::uint64_t, const FieldValue&)>;
    [[nodiscard]] std::optional<DocumentError> visit_list(const ListVisitor& visitor) const;
    // Supported common type declared by a standalone homogeneous sequence,
    // including empty and all-NULL lists. No inference from individual values.
    [[nodiscard]] std::optional<ValueType> list_element_type() const noexcept;
    // Decodes the whole standalone scalar/composite list under one memory budget.
    [[nodiscard]] DocumentResult<std::vector<FieldValue>>
    list_values(std::size_t max_materialized_bytes = 64 * 1024 * 1024) const;
    [[nodiscard]] DocumentResult<std::optional<FieldValue>> field(std::uint64_t id) const;
    // Direct Standard fields support STRING, BYTES, INT, UINT, BOOL, NULL
    // and the 1.1 FLOAT, DECIMAL, TIMESTAMP, DURATION and OPAQUE payloads.
    // A DYNAMIC field returns the actual scalar type and excludes the tag.
    // Stream the exact payload. An empty optional means absent. On failure
    // discard any prefix. max_value_bytes bounds each transfer.
    [[nodiscard]] DocumentResult<std::optional<ScalarFieldInfo>> stream_scalar_field(
        std::uint64_t id, std::ostream& output) const;
    // RECORD field IDs or zero-based LIST, TUPLE, UNION and SET positions.
    // MAP pair i uses slots 2*i (key) and 2*i+1 (value) in stored order.
    // Projection skips sibling payloads. Use validate_nested_fields()
    // for MAP and SET uniqueness before trusting the whole collection.
    // Resolve DYNAMIC tags. Validate selected framing and the scalar leaf.
    // Discard output on error, including errors after the selected leaf.
    [[nodiscard]] DocumentResult<std::optional<ScalarFieldInfo>> stream_scalar_path(
        std::uint64_t id, std::span<const std::uint64_t> path, std::ostream& output) const;
    // Standard list modes 0–4. Verify the selected item including siblings,
    // not other items. An empty path selects a scalar item. Discard output
    // on error, even when the requested scalar was already written.
    [[nodiscard]] DocumentResult<std::optional<ScalarFieldInfo>> stream_list_scalar_path(
        std::uint64_t index, std::span<const std::uint64_t> path, std::ostream& output) const;
    // As above, consuming all remaining frames of one known-size root
    // on success, including a missing path. No seeks or lookahead.
    [[nodiscard]] static DocumentResult<std::optional<ScalarFieldInfo>> read_streamed_scalar_path(
        std::istream& input, std::uint64_t file_bytes, std::uint64_t id,
        std::span<const std::uint64_t> path, std::ostream& output, ReadLimits limits = {});
    // Project one scalar while validating the entire supported field root
    // as in validate_streamed_fields. Output is provisional until success.
    // A valid missing path returns an empty optional after full validation.
    [[nodiscard]] static DocumentResult<std::optional<ScalarFieldInfo>> read_verified_scalar_path(
        std::istream& input, std::uint64_t file_bytes, std::uint64_t id,
        std::span<const std::uint64_t> path, std::ostream& output, ReadLimits limits = {});
    // Consume one known-size root, checking all framing and the selected value.
    [[nodiscard]] static DocumentResult<std::optional<ScalarFieldInfo>> read_streamed_scalar_field(
        std::istream& input, std::uint64_t file_bytes, std::uint64_t id,
        std::ostream& output, ReadLimits limits = {});
    // Check supported leaves through LIST, TUPLE, RECORD, UNION, MAP, SET and
    // DYNAMIC. MAP keys and SET members require budgeted identity storage.
    [[nodiscard]] std::optional<DocumentError> validate_nested_fields() const;
    // Consume exactly one known-size root on success. No seeks or lookahead.
    [[nodiscard]] static std::optional<DocumentError> validate_streamed_fields(
        std::istream& input, std::uint64_t file_bytes, ReadLimits limits = {});
    // Validate all stored direct scalars without materializing their contents.
    [[nodiscard]] std::optional<DocumentError> validate_scalar_fields() const;
    // Stream a directly declared BYTES field in a Standard field root.
    // False means absent. On error discard any written prefix.
    [[nodiscard]] DocumentResult<bool> stream_bytes_field(std::uint64_t id, std::ostream& output) const;
    // Consume a single known-size field root from a forward-only stream.
    // Check all framing, skip unselected values, and leave the next byte
    // unread on success. Discard output on any error, including late errors.
    [[nodiscard]] static DocumentResult<bool> read_streamed_bytes_field(
        std::istream& input, std::uint64_t file_bytes, std::uint64_t id,
        std::ostream& output, ReadLimits limits = {});
    // Bounded encoded document bytes. Mapped, shared and decoded storage is
    // retained directly. Borrowed memory and file I/O use a bounded copy.
    [[nodiscard]] DocumentResult<ByteView> byte_view(std::uint64_t offset, std::size_t length) const;
    // Return the validated field payload, resolving any dynamic type prefix.
    [[nodiscard]] DocumentResult<std::optional<FieldValueView>> field_view(std::uint64_t id) const;
    // Validate a Standard field root and resolve a nonempty editor path.
    // Missing targets return absence. Explicit NULL has a view. Index also
    // reads SET in stored order. A child view retains its root backing.
    [[nodiscard]] DocumentResult<std::optional<FieldValueView>>
    resolve_field_path(std::span<const NestedPathSegment> path) const;
    // Return the encoded payload of a contiguous homogeneous fixed-width list.
    [[nodiscard]] DocumentResult<FixedSequenceView> fixed_sequence_view() const;
    [[nodiscard]] DocumentResult<std::optional<FieldValue>>
    record_field(std::uint64_t index, std::uint64_t id) const;
    // Absolute byte offset of a record frame. entry_count selects the end
    // boundary. This scans lengths only. Use validate_all() to check payloads.
    [[nodiscard]] DocumentResult<std::uint64_t> record_boundary(std::uint64_t index) const;
    // Maximum record length prefixes inspected per row lookup.
    // Fixed-stride and non-record roots need none.
    [[nodiscard]] std::uint64_t record_scan_bound() const noexcept;
    // One pass over validated rows. The extent span is in descriptor order
    // and lives only through the callback. Return false to stop early.
    using RecordVisitor = std::function<bool(std::uint64_t, std::span<const RecordFieldExtent>)>;
    [[nodiscard]] std::optional<DocumentError> visit_records(const RecordVisitor& visitor) const;
    // Validate one record and locate its stored fields in descriptor order.
    [[nodiscard]] DocumentResult<std::vector<RecordFieldExtent>> record_extents(std::uint64_t index) const;
    // Resolve a field in a fixed-stride schema record. The returned payload
    // retains mapped or shared backing, with a bounded copy for file I/O.
    [[nodiscard]] DocumentResult<std::optional<FieldValueView>>
    fixed_record_field_view(std::uint64_t index, std::uint64_t id) const;

    [[nodiscard]] std::optional<TypeRegistryIdentity> type_registry() const noexcept;
    // Returned entries and their names borrow this reader's lifetime.
    [[nodiscard]] std::span<const TypeDefinition> type_definitions() const noexcept;
    [[nodiscard]] const TypeDefinition* type_definition(std::uint64_t id) const noexcept;

    [[nodiscard]] std::optional<SchemaInfo> schema_info() const noexcept;
    // The physical fields borrow storage from this reader and its copies.
    [[nodiscard]] std::optional<SchemaLayoutView> schema_layout() const noexcept;
    [[nodiscard]] DocumentResult<std::optional<FieldValue>>
    resolved_record_field(std::uint64_t index, std::uint64_t id) const;
    [[nodiscard]] DocumentResult<std::optional<FieldValue>>
    nested_at(const FieldValue& value, std::uint64_t index) const;
    [[nodiscard]] DocumentResult<std::optional<FieldValue>>
    nested_field(const FieldValue& value, std::uint64_t id) const;
    [[nodiscard]] DocumentResult<std::optional<MapEntry>>
    map_entry(const FieldValue& value, std::uint64_t index) const;
    // Returned parts borrow the supplied field's storage.
    // The returned parts borrow the supplied payload.
    [[nodiscard]] DocumentResult<DecimalParts> decimal_parts_view(BorrowedFieldValue value) const;
    [[nodiscard]] DocumentResult<DecimalParts> decimal_parts(const FieldValue& value) const;
    [[nodiscard]] std::optional<std::uint64_t> blob_size() const noexcept;
    // Verified plaintext in chunk order. The span expires on return.
    using ChunkVisitor = std::function<bool(std::uint64_t, std::span<const std::byte>)>;
    [[nodiscard]] std::optional<DocumentError> visit_blob_chunks(const ChunkVisitor& visitor) const;
    // Logical boundary in the indexed directory. entry_count names EOF.
    [[nodiscard]] std::optional<std::uint64_t> blob_chunk_offset(std::uint64_t index) const noexcept;
    // Directory-only mode 10 plan. Does not read or authenticate payloads.
    [[nodiscard]] DocumentResult<BlobSplicePlan> plan_blob_splice(
        std::uint64_t offset, std::uint64_t remove_bytes, std::uint64_t insert_bytes) const;
    // The identity is authenticated when a chunk is opened.
    [[nodiscard]] std::optional<BlobIdentity> blob_identity() const noexcept;
    [[nodiscard]] DocumentResult<std::vector<std::byte>>
    blob_range(std::uint64_t offset, std::size_t length) const;
    // Read one known-size encoded BlobDDM from a forward-only stream.
    // Always sequential. Consume all framing, verify selected chunks and
    // discard the sink on any failure, including a late range/EOF error.
    [[nodiscard]] static std::optional<DocumentError> read_streamed_blob_range(
        std::istream& input, std::uint64_t file_bytes, std::uint64_t offset,
        std::uint64_t length, std::ostream& output, ReadLimits limits = {});
    // Write a logical range to a caller-owned binary stream, one verified
    // chunk at a time. On failure the stream may contain a verified prefix.
    [[nodiscard]] std::optional<DocumentError> stream_blob_range(
        std::uint64_t offset, std::uint64_t length, std::ostream& output) const;

    [[nodiscard]] DocumentResult<std::optional<BorrowedFieldValue>>
    nested_at_view(BorrowedFieldValue value, std::uint64_t index) const;
    [[nodiscard]] DocumentResult<std::optional<BorrowedFieldValue>>
    nested_field_view(BorrowedFieldValue value, std::uint64_t id) const;
    [[nodiscard]] DocumentResult<std::optional<BorrowedMapEntry>>
    map_entry_view(BorrowedFieldValue value, std::uint64_t index) const;
    // Linear scan with map_entry_view semantics. Entries borrow the input
    // bytes. Composite values remain deferred. False stops before the next pair.
    using MapVisitor = std::function<bool(std::uint64_t, const BorrowedMapEntry&)>;
    [[nodiscard]] std::optional<DocumentError> visit_map(BorrowedFieldValue value, const MapVisitor& visitor) const;

    // Iterative pre-order composite traversal with explicit bounded stack
    // and lazy element decoding. Returning false stops traversal early.
    [[nodiscard]] std::optional<DocumentError> visit_composite_iterative(
        BorrowedFieldValue value,
        const std::function<bool(const CompositeNodeView&)>& visitor) const;
    [[nodiscard]] std::optional<DocumentError> visit_composite_iterative(
        const FieldValue& value,
        const std::function<bool(const CompositeNodeView&)>& visitor) const;

    // Stream canonical bytes directly to sink in bounded chunks without
    // materializing full canonical vectors.
    [[nodiscard]] std::optional<DocumentError> stream_canonical_bytes(
        BorrowedFieldValue value,
        const std::function<bool(std::span<const std::byte>)>& sink) const;
    [[nodiscard]] std::optional<DocumentError> stream_canonical_bytes(
        const FieldValue& value,
        const std::function<bool(std::span<const std::byte>)>& sink) const;

    [[nodiscard]] DocumentResult<std::vector<std::byte>>
    canonical_bytes(const FieldValue& value) const;
    // Ordering is lexicographic over canonical bytes. Both values use
    // this reader's type, registry and metadata context.
    [[nodiscard]] DocumentResult<std::strong_ordering>
    canonical_compare(const FieldValue& lhs, const FieldValue& rhs) const;
    [[nodiscard]] DocumentResult<bool>
    canonical_equal(const FieldValue& lhs, const FieldValue& rhs) const;
    [[nodiscard]] DocumentResult<Sha256Digest> canonical_hash(const FieldValue& value) const;
    [[nodiscard]] DocumentResult<Sha256Digest> canonical_sha256(BorrowedFieldValue value) const;
    [[nodiscard]] DocumentResult<Sha256Digest> canonical_sha256(const FieldValue& value) const;
    [[nodiscard]] std::optional<DeltaInfo> delta_info() const noexcept;
    [[nodiscard]] DocumentResult<std::optional<StoredDeltaEdit>> delta_edit(std::uint64_t index) const;
    // An empty optional is a successful validation.
    [[nodiscard]] std::optional<DocumentError> validate_all() const;
    [[nodiscard]] std::shared_ptr<OperationContext> operation_context() const noexcept;

private:
    struct ValidationBudget;
    struct ReferenceCollector;
    friend class LazyReader;
    friend struct detail::ListScratch;
    struct Projection;
    std::optional<DocumentError> validate_fields_impl(bool nested, Projection* projection = nullptr) const;
    DocumentResult<std::optional<ScalarFieldInfo>> stream_field_impl(
        std::uint64_t id, std::ostream& output, bool bytes_only) const;
    static DocumentResult<std::optional<ScalarFieldInfo>> read_forward_field(
        std::istream& input, std::uint64_t file_bytes, std::uint64_t id,
        std::ostream& output, ReadLimits limits, bool bytes_only,
        std::optional<std::span<const std::uint64_t>> path = std::nullopt);
    DocumentResult<std::optional<FieldValueView>>
    field_path_view(std::uint64_t id, std::span<const std::uint64_t> path) const;
    bool cacheable_section(std::uint64_t id) const;
    std::size_t metadata_charge() const;
    DocumentResult<std::uint64_t> reference_target(const DocumentReader&, const FieldValue&) const;
    [[nodiscard]] DocumentResult<std::optional<DocumentReader>>
    open_section(std::uint64_t id, ValidationBudget* budget, ReferenceCollector* collector = nullptr) const;
    [[nodiscard]] std::optional<DocumentError> validate(ValidationBudget& budget, ReferenceCollector* collector = nullptr) const;
    [[nodiscard]] FieldValueView load_value_view(
        std::uint64_t id, std::uint64_t type, std::uint64_t offset, std::uint64_t length,
        std::size_t depth = 0) const;
    static DocumentResult<DocumentReader> open_retained(ByteView view, ReadLimits limits);
    explicit DocumentReader(std::shared_ptr<const State> state);
    [[nodiscard]] static DocumentResult<DocumentReader> open(std::shared_ptr<State> state, ValidationBudget* budget = nullptr);

    std::shared_ptr<const State> state_;
};

}  // namespace ddm
