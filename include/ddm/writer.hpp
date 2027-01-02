// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/compression.hpp"
#include "ddm/document.hpp"

#include <string_view>

namespace ddm {

struct StandardField {
    std::uint64_t id;
    std::string_view name;
    ValueType type;
    std::span<const std::byte> bytes;
};

// Encode one standalone candidate StandardDDM field root. Select minimal
// shared metadata widths while preserving the supplied payload bytes.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_standard_fields(
    std::span<const StandardField> fields, std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});

struct MetadataWidths {
    std::size_t id;
    std::size_t type;
    std::size_t length;
    std::size_t reference;
    std::size_t offset;
};

// Encode a 1.1 root and retain opaque optional features in input order.
// Context-dependent payloads require the exact widths with which they were encoded.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_standard_fields_v1_1(
    std::span<const StandardField> fields, std::span<const FeatureEnvelope> features = {},
    std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});

[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_standard_fields_v1_1(
    std::span<const StandardField> fields, std::span<const FeatureEnvelope> features,
    MetadataWidths widths, std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});

// Build the required 1.1 registry envelope. Definitions
// are supplied in ascending local ID order. Include it in a StandardDDM root.
[[nodiscard]] DocumentResult<FeatureEnvelope> encode_type_registry(
    TypeRegistryIdentity registry, std::span<const TypeDefinition> definitions,
    std::size_t max_payload_bytes = 64 * 1024 - 1);

// Add strictly ordered local types and optional new fields to a 1.1
// Standard field root. Expect absence with nullopt, otherwise supply the
// exact source registry ID and revision. Keep its ID in the target.
// Payloads use the source widths. All input storage is borrowed for the call.
[[nodiscard]] DocumentResult<std::vector<std::byte>> declare_standard_types(
    std::span<const std::byte> source, std::optional<TypeRegistryIdentity> expected,
    TypeRegistryIdentity target, std::span<const TypeDefinition> additions,
    std::span<const StandardField> fields = {}, std::size_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

struct TypeIdMapping {
    std::uint16_t donor;
    std::uint16_t destination;
};

struct ScalarFieldImport {
    std::uint64_t donor;
    std::uint64_t destination;
};

struct ScalarRegistryMerge {
    std::optional<TypeRegistryIdentity> expected_destination;
    TypeRegistryIdentity expected_donor;
    TypeRegistryIdentity target;
    std::span<const TypeIdMapping> types;
    std::span<const ScalarFieldImport> fields = {};
};

// Merge a complete scalar type table and selected present custom fields
// between Standard 1.1 field roots. Both maps use increasing donor IDs.
// Destination type IDs may reuse matching definitions. Field IDs must be
// fresh. Keep both documents and mapping spans stable throughout the call.
[[nodiscard]] DocumentResult<std::vector<std::byte>> merge_standard_types(
    std::span<const std::byte> destination, std::span<const std::byte> donor,
    ScalarRegistryMerge request, std::size_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

struct StreamedScalarField {
    std::uint64_t id;
    std::string_view name;
    ValueType type;
    std::istream& input;
    std::uint64_t length;
};

// StandardDDM 1.1, direct STRING, BYTES, INT, UINT, BOOL, NULL, FLOAT,
// TIMESTAMP, DURATION and OPAQUE. For raw DECIMAL use explicit-width StreamedTree.
// Inputs can share a stream. Discard partial output on any failure.
[[nodiscard]] std::optional<DocumentError> write_standard_scalar_fields(
    std::span<const StreamedScalarField> fields, std::ostream& output,
    std::uint64_t max_output_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});

struct StreamedBytesField {
    std::uint64_t id;
    std::string_view name;
    std::istream& input;
    std::uint64_t length;
    static constexpr ValueType type = ValueType::bytes;
};

// Write a StandardDDM 1.1 BYTES-only field root. Read exactly length bytes
// per field in order from current input positions. Streams need not seek.
// On any error discard the output, which may contain a partial document.
[[nodiscard]] std::optional<DocumentError> write_standard_bytes_fields(
    std::span<const StreamedBytesField> fields, std::ostream& output,
    std::uint64_t max_output_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});

struct FieldDefinition {
    std::uint64_t id;
    std::string_view name;
    ValueType type;
};

// Preorder, with one ID per root or RECORD field and none for positional
// children. Supply the concrete type even for a DYNAMIC declaration.
// Composites specify immediate children only. MAP counts alternating
// key and value nodes (two per pair). SET counts scalar members.
// Keys and members require bounded identity storage. Scalar lengths are bytes.
struct StreamedNode {
    std::optional<std::uint64_t> id;
    ValueType type;
    std::uint64_t children = 0;
    std::istream* input = nullptr;
    std::uint64_t length = 0;
};

struct StreamedTree {
    std::span<const FieldDefinition> registry;
    std::span<const StreamedNode> nodes;
    MetadataWidths widths;
    // Optional borrowed required 0x0002 envelope from encode_type_registry.
    // Use local IDs on nodes and declarations, never their base in place of the ID.
    const FeatureEnvelope* type_registry = nullptr;
    // Alternatively borrow the full ordered header sequence, e.g. reader.features().
    // Leave type_registry null. Only 0x0002 may be required on a field root.
    std::span<const FeatureEnvelope> features{};
};

// All spans, names and streams are borrowed for this call. Shared sources
// advance in preorder. On any error discard the external output.
[[nodiscard]] std::optional<DocumentError> write_standard_tree(
    StreamedTree tree, std::ostream& output, std::uint64_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

struct FieldInput {
    std::uint64_t id;
    std::span<const std::byte> bytes;
};

// Registry-only entries can define fields used inside nested records.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_standard_document_v1_1(
    std::span<const FieldDefinition> registry, std::span<const FieldInput> values,
    MetadataWidths widths, std::span<const FeatureEnvelope> features = {},
    std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});

// Change metadata widths of a StandardDDM field root. Nested framing is
// re-encoded, while stable field IDs, declarations and scalar bytes survive.
// Opaque values and optional features require unchanged widths.
[[nodiscard]] DocumentResult<std::vector<std::byte>> reencode_standard_fields(
    std::span<const std::byte> source, MetadataWidths widths,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

struct FieldMutation {
    std::uint64_t id;
    // nullopt removes the root value. An empty span stores an empty payload.
    std::optional<std::span<const std::byte>> replacement;
};

// Apply a batch against existing registry declarations. Preserve the source
// wire version, widths, declaration order and optional feature envelopes.
[[nodiscard]] DocumentResult<std::vector<std::byte>> mutate_standard_fields(
    std::span<const std::byte> source, std::span<const FieldMutation> changes,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

struct FieldRename {
    std::uint64_t id;
    std::string_view name;
};

// Declare new IDs and rename existing entries without changing their types.
// Field changes may use newly declared IDs. The edit preserves wire widths,
// declaration order, existing payloads and optional feature envelopes.
[[nodiscard]] DocumentResult<std::vector<std::byte>> edit_standard_fields(
    std::span<const std::byte> source, std::span<const FieldDefinition> declarations,
    std::span<const FieldRename> renames, std::span<const FieldMutation> changes,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Edit the required local registry of a 1.1 Standard or Packed list.
// Append declarations and rename existing IDs without changing the body.
// An optional 0x0001 envelope cannot be replaced by a required descriptor.
[[nodiscard]] DocumentResult<std::vector<std::byte>> edit_list_registry(
    std::span<const std::byte> source, std::span<const FieldDefinition> declarations,
    std::span<const FieldRename> renames, std::size_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

// Remove distinct, unused local IDs from Standard field roots or 1.1
// Standard/Packed lists. Validate both the source and unchanged body under
// the surviving registry. Opaque features prevent nonempty removals.
[[nodiscard]] DocumentResult<std::vector<std::byte>> remove_unused_fields(
    std::span<const std::byte> source, std::span<const std::uint64_t> ids,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Replace an existing value at a path of registered IDs through RECORDs.
// Supply encoded leaf bytes in the source width context, including TYPE for
// a dynamic leaf. Unrelated payloads and the source metadata widths survive.
[[nodiscard]] DocumentResult<std::vector<std::byte>> replace_standard_record_field(
    std::span<const std::byte> source, std::span<const std::uint64_t> path,
    std::span<const std::byte> replacement, std::size_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

// Native replacement policy for dynamic field payloads, independent of metadata.
enum class ValueGrowthPolicy { strict, value_grow };
enum class WidthGrowthPolicy { reject, reencode };

struct MetadataMaxima {
    std::uint64_t max_id = 0;
    std::uint64_t max_type = 0;
    std::uint64_t max_length = 0;
    std::uint64_t max_reference = 0;
    std::uint64_t max_offset = 0;
    std::uint64_t max_count = 0;
};

enum class WidthPlanAction { unchanged, reencode, reject };

struct WidthPlanOutcome {
    WidthPlanAction action = WidthPlanAction::unchanged;
    MetadataWidths current_widths{};
    MetadataWidths planned_widths{};
    std::uint64_t header_bytes = 0;
    std::uint64_t total_bytes = 0;
    bool id_widened = false;
    bool type_widened = false;
    bool length_widened = false;
    bool reference_widened = false;
    bool offset_widened = false;
    std::vector<std::uint64_t> affected_sections{};
    std::optional<DocumentError> reason{};
};

// Compute minimum 1..8-byte widths independently for each observed metadata maximum.
[[nodiscard]] MetadataWidths plan_minimal_widths(MetadataMaxima maxima) noexcept;

// Plan metadata widths for editing a StandardDDM field root to a fixed point.
[[nodiscard]] DocumentResult<WidthPlanOutcome> plan_standard_fields_widths(
    std::span<const std::byte> source,
    std::span<const FieldDefinition> declarations = {},
    std::span<const FieldRename> renames = {},
    std::span<const FieldMutation> changes = {},
    WidthGrowthPolicy policy = WidthGrowthPolicy::reencode,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Width-policy-aware overloads that automatically re-encode widths when policy == reencode.
[[nodiscard]] DocumentResult<std::vector<std::byte>> mutate_standard_fields(
    std::span<const std::byte> source, std::span<const FieldMutation> changes,
    WidthGrowthPolicy policy, std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

[[nodiscard]] DocumentResult<std::vector<std::byte>> edit_standard_fields(
    std::span<const std::byte> source, std::span<const FieldDefinition> declarations,
    std::span<const FieldRename> renames, std::span<const FieldMutation> changes,
    WidthGrowthPolicy policy, std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

[[nodiscard]] DocumentResult<std::vector<std::byte>> replace_standard_record_field(
    std::span<const std::byte> source, std::span<const std::uint64_t> path,
    std::span<const std::byte> replacement, WidthGrowthPolicy policy,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

enum class NestedMutationKind {
    replace,
    record_set,
    record_erase,
    list_append,
    list_insert,
    list_replace,
    list_erase,
    list_move,
    list_clear,
    tuple_replace,
    map_insert,
    map_replace,
    map_upsert,
    map_erase,
    set_insert,
    set_erase,
    // Exact arithmetic on existing built-in INT, UINT or DECIMAL leaves.
    // value supplies a same-type operand in the input width context.
    // expected, when present, guards the result of all preceding edits.
    add,
    subtract,
};

struct NestedMutation {
    std::span<const NestedPathSegment> path{};
    NestedMutationKind kind = NestedMutationKind::replace;
    std::uint64_t index = 0;
    std::uint64_t destination = 0;
    std::string_view member_name{};
    TypedValueInput key{};
    TypedValueInput value{};
    std::optional<TypedValueInput> expected{};
    std::optional<ValueType> expected_element_type{};
    bool allow_heterogeneous_conversion = false;
};

[[nodiscard]] DocumentResult<std::vector<std::byte>> mutate_standard_nested(
    std::span<const std::byte> source,
    std::span<const NestedMutation> mutations,
    WidthGrowthPolicy policy = WidthGrowthPolicy::reencode,
    std::size_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

enum class PackedUIntLayout { variable = 1, fixed = 2, run_length = 7, bit_packed = 8 };

struct PackedUIntPlan {
    PackedUIntLayout layout;
    std::size_t fixed_bytes;
    std::size_t run_length_bytes;
    std::size_t bit_packed_bytes;
    std::size_t variable_bytes;

    [[nodiscard]] constexpr std::size_t selected_bytes() const noexcept {
        switch (layout) {
            case PackedUIntLayout::variable: return variable_bytes;
            case PackedUIntLayout::fixed: return fixed_bytes;
            case PackedUIntLayout::run_length: return run_length_bytes;
            case PackedUIntLayout::bit_packed: return bit_packed_bytes;
        }
        return 0;
    }
};

struct EncodedPackedUInt {
    PackedUIntPlan plan;
    std::vector<std::byte> bytes;
};

// Choose the smallest complete encoding for machine-width UINT values.
// Ties prefer fixed, then bit-packed, run-length and variable storage.
// An explicit layout is mandatory when supplied, even if another is smaller.
// Empty input defaults to fixed. Planning checks the selected byte cap
// and charges work without reserving or charging the encoded output.
[[nodiscard]] DocumentResult<PackedUIntPlan> plan_packed_uint(
    std::span<const std::uint64_t> values, std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {},
    std::optional<PackedUIntLayout> requested = std::nullopt);

// Estimate from a feature-free Standard or Packed list of machine-width
// UINTs. Uses the reader context and per-value scratch. Packed input is
// fully validated first, including unreferenced dictionary entries.
[[nodiscard]] DocumentResult<PackedUIntPlan> plan_packed_uint_list(
    const DocumentReader& reader, std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::optional<PackedUIntLayout> requested = std::nullopt);

[[nodiscard]] DocumentResult<EncodedPackedUInt> encode_packed_uint(
    std::span<const std::uint64_t> values, std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {},
    std::optional<PackedUIntLayout> requested = std::nullopt);

// Plan and then revisit a stable source under the reader's operation
// context. Retains the selected output and per-value scratch without
// collecting the logical list. Eligibility matches plan_packed_uint_list.
[[nodiscard]] DocumentResult<EncodedPackedUInt> encode_packed_uint_list(
    const DocumentReader& reader, std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::optional<PackedUIntLayout> requested = std::nullopt);

struct ContainerSection {
    std::uint64_t id;
    std::uint8_t profile;
    bool required;
    std::span<const std::byte> document;
    bool encrypted = false;
};

struct BlobChunkInput {
    std::span<const std::byte> bytes;
    bool compress = false;
};

struct BlobCodecChunk {
    std::span<const std::byte> bytes;
    CompressionCodec codec = CompressionCodec::none;
};

[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_container(
    std::span<const ContainerSection> sections, std::size_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits verification = {}, std::span<const FeatureEnvelope> features = {});

// Plan directory and header metadata widths for a container to a fixed point.
[[nodiscard]] DocumentResult<WidthPlanOutcome> plan_container_widths(
    std::span<const ContainerSection> sections,
    std::span<const FeatureEnvelope> features = {},
    std::optional<MetadataWidths> current_widths = std::nullopt,
    WidthGrowthPolicy policy = WidthGrowthPolicy::reencode,
    std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});

// Re-encode one StandardDDM field section inside a container (supporting
// REFERENCE width migration) and rebuild the enclosing container directory.
[[nodiscard]] DocumentResult<std::vector<std::byte>> reencode_container_section(
    std::span<const std::byte> container, std::uint64_t section_id,
    MetadataWidths widths, std::size_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

struct ContainerFieldSection {
    std::uint64_t id;
    bool required;
    std::span<const FieldDefinition> registry;
    std::span<const FieldInput> values;
    MetadataWidths widths;
    std::span<const FeatureEnvelope> features{};
};

// Build StandardDDM field children in the completed parent scope. Section
// references may address generated children or pre-encoded sections.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_container_with_fields(
    std::span<const ContainerSection> sections, std::span<const ContainerFieldSection> field_sections,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits verification = {},
    std::span<const FeatureEnvelope> features = {});

struct ContainerMutation {
    std::uint64_t id;
    // nullopt removes this section. An inserted or replacement section
    // must carry the mutation's ID.
    std::optional<ContainerSection> replacement;
};

// Rebuild a verified ContainerDDM with new directory offsets. Unchanged
// payloads, including opaque and encrypted extents, are copied byte-for-byte.
// If supplied, order must be a permutation of all resulting section IDs.
[[nodiscard]] DocumentResult<std::vector<std::byte>> mutate_container(
    std::span<const std::byte> source, std::span<const ContainerMutation> changes,
    std::span<const std::uint64_t> order = {},
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits verification = {});

[[nodiscard]] DocumentResult<WidthPlanOutcome> plan_container_mutation(
    std::span<const std::byte> source, std::span<const ContainerMutation> changes,
    std::span<const std::uint64_t> order = {},
    WidthGrowthPolicy policy = WidthGrowthPolicy::reencode,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits verification = {});

[[nodiscard]] DocumentResult<std::vector<std::byte>> mutate_container(
    std::span<const std::byte> source, std::span<const ContainerMutation> changes,
    std::span<const std::uint64_t> order, WidthGrowthPolicy policy,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits verification = {});

// Wrap complete StandardDDM field and list documents in a 1.1 mixed root.
// Each child retains its own wire version and metadata widths.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_standard_mixed(
    std::span<const std::byte> fields, std::span<const std::byte> list,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits verification = {},
    std::span<const FeatureEnvelope> features = {});

// Prepare an encrypted extent for a directory entry with the same identity.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_encrypted_section(
    ContainerSection plaintext, std::uint64_t key_id, const Aes256Key& key,
    std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_blob(
    std::span<const BlobChunkInput> chunks, std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});

[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_blob_with_codecs(
    std::span<const BlobCodecChunk> chunks, std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {});

// Encrypt each encoded chunk independently with a fresh nonce. The caller
// supplies a unique identity for every independently authored blob under a key.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_authenticated_blob(
    std::span<const BlobCodecChunk> chunks, const BlobIdentity& identity, std::uint64_t key_id,
    const Aes256Key& key, std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {});

struct RecordValueInput {
    ValueType type;
    std::span<const std::byte> bytes;
};

struct SchemaFieldInput {
    std::uint64_t id;
    ValueType type;
    std::size_t fixed_width;
    bool optional = false;
    bool nullable = false;
    std::optional<RecordValueInput> default_value{};
    bool allow_overflow = false;
};

using RecordInput = std::span<const std::optional<RecordValueInput>>;
enum class SchemaLayout {
    inline_fields = 5, presence_without_defaults = 6, presence = 7, offset_tail = 8, capacity = 9, hybrid_capacity = 12,
};

// Record entries follow schema declaration order. Widths govern both
// metadata and the framing of any supplied context-dependent payloads.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_schema_records(
    SchemaInfo schema, std::span<const SchemaFieldInput> fields, std::span<const RecordInput> records,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {});

// Snapshot-relative placement of a present mode 9 or 12 payload. The
// logical key assumes stable row order. This is not a content digest.
struct SchemaValueRef {
    SchemaInfo schema;
    std::uint64_t row;
    std::uint64_t field_id;
    bool overflow;
    std::uint64_t offset;
    std::uint64_t length;
};

enum class SchemaOverflowPolicy { overflow_ref, relocate };

[[nodiscard]] DocumentResult<SchemaValueRef> resolve_schema_value(
    std::span<const std::byte> source, std::uint64_t row, std::uint64_t field_id,
    ReadLimits limits = {});

// Recheck placement before rewriting. overflow_ref requires a spill.
// relocate requires an existing spill and permits a return inline.
[[nodiscard]] DocumentResult<std::vector<std::byte>> replace_schema_value(
    std::span<const std::byte> source, SchemaValueRef expected, RecordValueInput replacement,
    SchemaOverflowPolicy policy, std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Rebuild one SchemaDDM row with the same schema, version and metadata widths.
// nullopt means absent. Dynamic inputs include the declared-width type prefix.
[[nodiscard]] DocumentResult<std::vector<std::byte>> replace_schema_field(
    std::span<const std::byte> source, std::uint64_t row, std::uint64_t field_id,
    std::optional<RecordValueInput> replacement, std::size_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

enum class SequenceLayout {
    heterogeneous = 0, variable = 1, fixed = 2, adaptive = 3, offsets = 4,
    run_length = 7, bit_packed = 8, dictionary = 9,
};

[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_sequence(
    Profile profile, SequenceLayout layout, ValueType element_type,
    std::span<const RecordValueInput> values, MetadataWidths widths,
    std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {});

// Write a StandardDDM or PackedDDM list whose nested RECORD fields use a
// single required, document-local registry descriptor.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_registered_sequence(
    Profile profile, SequenceLayout layout, ValueType element_type,
    std::span<const RecordValueInput> values, std::span<const FieldDefinition> registry,
    MetadataWidths widths, std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {});

[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_record_sequence(
    Profile profile, SchemaInfo schema, std::span<const SchemaFieldInput> fields,
    std::span<const RecordInput> records, SchemaLayout layout, MetadataWidths widths,
    std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {});

[[nodiscard]] DocumentResult<std::vector<std::byte>> repack_sequence(
    const DocumentReader& source, Profile target, SequenceLayout layout,
    std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::shared_ptr<OperationContext> context = {});

// Separate decoded FieldValue storage from the final wire size. The
// single-cap entry points continue to use the same limit for both.
struct SequenceBudgets {
    std::size_t max_materialized_bytes = 64 * 1024 * 1024;
    std::size_t max_output_bytes = 64 * 1024 * 1024;
};

[[nodiscard]] DocumentResult<std::vector<std::byte>> repack_sequence_bounded(
    const DocumentReader& source, Profile target, SequenceLayout layout,
    SequenceBudgets budgets, std::shared_ptr<OperationContext> context = {});

enum class ListMutationKind {
    append,
    insert,
    replace,
    erase,
    move,
    clear,
};

struct ListMutation {
    ListMutationKind kind = ListMutationKind::append;
    std::uint64_t index = 0;
    std::uint64_t destination = 0;
    RecordValueInput value{};
    std::optional<RecordValueInput> expected{};
    bool allow_heterogeneous_conversion = false;
};

[[nodiscard]] DocumentResult<std::vector<std::byte>> mutate_standard_list(
    std::span<const std::byte> source,
    std::span<const ListMutation> mutations,
    WidthGrowthPolicy policy = WidthGrowthPolicy::reencode,
    std::size_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

[[nodiscard]] DocumentResult<std::vector<std::byte>> mutate_standard_list_bounded(
    std::span<const std::byte> source, std::span<const ListMutation> mutations,
    SequenceBudgets budgets, WidthGrowthPolicy policy = WidthGrowthPolicy::reencode,
    ReadLimits limits = {});

// Apply the batch in logical order and encode only the final Standard
// layout (0–4). Per-edit fallback flags cannot override this target.
// Present values determine the common type. Without them a declared
// type survives, so conversion to an untyped mode 0 can fail.
[[nodiscard]] DocumentResult<std::vector<std::byte>> mutate_standard_list_as(
    std::span<const std::byte> source, std::span<const ListMutation> mutations,
    SequenceLayout target, SequenceBudgets budgets = {},
    WidthGrowthPolicy policy = WidthGrowthPolicy::reencode, ReadLimits limits = {});

}  // namespace ddm
