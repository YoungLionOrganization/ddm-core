# Getting started with DDM Core

Run `make all` to build `ddm-inspect` and `make test test-inspect` to test the library and CLI. To install the C++20 library and CLI, use CMake 3.20 or later.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix "$PWD/ddm-install"
```

Set `CMAKE_PREFIX_PATH` to that installation prefix in a consuming project.
Call `find_package(DDMCore CONFIG REQUIRED)` and link your target with
`target_link_libraries(your_target PRIVATE DDM::Core)`.

## Read one field

```cpp
#include "ddm/document.hpp"
#include <iostream>

int main() {
    auto result = ddm::DocumentReader::open_file("sample.ddm");
    if (const auto* error = std::get_if<ddm::DocumentError>(&result)) {
        std::cerr << "Cannot open document at byte " << error->offset << '\n';
        return 1;
    }
    const auto& reader = std::get<ddm::DocumentReader>(result);
    auto lookup = reader.field(2);
    if (const auto* error = std::get_if<ddm::DocumentError>(&lookup)) {
        std::cerr << "Cannot read field at byte " << error->offset << '\n';
        return 1;
    }
    const auto& field = std::get<std::optional<ddm::FieldValue>>(lookup);
    if (!field) {
        return 3;
    }
    std::cout << field->bytes.size() << " payload bytes\n";
}
```

`open_memory` borrows a buffer. Keep it alive and unchanged while copies of the reader exist. `open_file` opens its own stream and requires stable file contents. Returned fields own their payloads. Integer payloads are little-endian and arbitrary-width. Use the logical type to distinguish signed two's complement, unsigned magnitude and raw bytes.

A lookup scans earlier entry framing and skips those payloads. A successful lookup can precede a malformed later entry. Use `validate_all()` for exact file consumption and validation of every field. Its empty optional means success. `ReadLimits` sets header, field-count and per-value limits. Its defaults are 64 KiB, 100,000 fields and 16 MiB respectively.
Set `max_file_bytes` to cap the stored file extent. Each `validate_all()`
call shares `max_validation_bytes` (1 GiB by default) and
`max_validation_nodes` (one million) across its descendants. The byte
budget charges materialized payloads, child headers, presence bitmaps
and additional authenticated or decompressed buffers. The node budget
counts values, nested values and directory entries visited by validation.
Raise these limits when validating large trusted inputs. Selected reads
keep their per-value limits and do not consume a previous validation's budget.

`max_reader_allocation_bytes` (1 GiB by default) independently caps cumulative
parser allocation charges for each open, section open or full validation.
Indexes and descriptor arrays are charged as they grow. Full validation
also charges child metadata, payloads, duplicate-detection structures,
and application-owned decryption and decompression buffers against the same
allocation budget. The charge includes a conservative allowance for index
nodes and buckets. It measures parser requests. Libraries, streams and
application-provided callbacks may allocate additional memory.

## Preserve a FLOAT payload

Include `<ddm/numeric.hpp>`. For a 1.1 FLOAT field, `ddm::decode_float(field)`
returns a `FloatValue` or a `DocumentError`. The value exposes its byte
`width()`, raw `bits()`, sign through `negative()`, and `classify()`. The
classes distinguish zero, subnormal, normal, infinity and quiet or signaling
NaNs. A different logical type returns `unsupported_feature`. A FLOAT with
any width other than four or eight returns `invalid_structure`.

```cpp
constexpr auto value = ddm::FloatValue::from_binary32_bits(0x80000000u);
static_assert(value.negative() && value.classify() == ddm::FloatClass::zero);
static_assert(value.canonical_bits() == 0);
auto encoded = ddm::encode_float(value);  // FieldValue payload 00 00 00 80
```

Use `from_binary64_bits` for an eight-byte payload. These constructors take
integer bit patterns. Encoding preserves the original width, zero sign and
NaN payload. Only `canonical_bits()` applies the DDM 1.1 binary64 identity
rules. It maps zeros to positive zero and NaNs to 0x7ff8000000000000.

## Reading a list once

For Standard list modes 0–4 and Packed modes 1–3 and [7–9](PACKED-VISITS.md), use
`reader.visit_list(callback)` to process sequential items without retaining
the full list. The callback takes a zero-based ordinal and a
`const ddm::FieldValue&` valid only during that call. Copy any data you
need to retain. Return true to continue or false to stop successfully.
An early stop leaves the remaining items unchecked. Inspect the returned
optional error even after receiving items, since a later item can fail.
The traversal shares validation limits across items.

Use `visit_fields(callback)` for Standard fields in stored order, including
the field child of a mixed root. The callback receives the field ID and
a temporary `const ddm::FieldValue&`. A duplicate ID fails before the
duplicate callback. Use `visit_records(callback)` for a schema sequence.
It validates one row at a time and supplies a zero-based ordinal and a
borrowed `std::span<const ddm::RecordFieldExtent>` in descriptor order.
Check `storage` before using an extent. An empty payload, an explicit
null and a missing field have distinct states. Copy any retained extents
before returning. Both methods stop on false and return an optional
error. A callback can observe a valid prefix before a later failure.

Use these visitors to stop after a prefix. Returning false ends the scan
successfully. Later entries remain unchecked.

- `visit_map(value, callback)` passes a zero-based ordinal and borrowed
  key/value spans. Keep the input storage alive. Scalar checks match
  `map_entry_view`. Nested values, uniqueness and canonical ordering
  require separate validation.
- `visit_sections(callback)` opens children in directory order and passes
  the directory entry and a pointer to the child reader. Unknown optional
  sections have a null pointer. Copy a reader to retain it, respecting
  the original backing storage lifetime. Opening a child does not check
  all its payloads.
- `visit_blob_chunks(callback)` passes a chunk ordinal and a plaintext
  span valid for the duration of the call. The reader verifies each
  chunk before delivery. Inspect the final error before publishing output.

For repeated `at(i)` calls on Standard modes 0–1 or Packed mode 1, or
`record_field`, `record_extents` and `record_boundary` lookups on variable-length
SchemaDDM rows, set `ReadLimits::list_checkpoint_interval` before opening. A positive interval
N scans frame boundaries once at open and stores one 64-bit offset every
N items after the first. Each lookup then reads at most N frame headers.
`record_scan_bound()` reports the worst-case number of row headers per
lookup. Migration uses that bound when estimating scan work.
Index space counts against the reader allocation limit. Opening can now
reject truncated frames or trailing bytes early. Use `validate_all()` to
check the payloads. The default zero keeps lazy reads without an index.

For repeated `field(id)` or `field_view(id)` lookups on Standard field
roots, set `ReadLimits::index_fields = true` before opening. The reader
checks all IDs, lengths and the exact body boundary once, retaining two
64-bit values per registry slot. It rejects duplicate or unknown stored
IDs, truncation, trailing data and insufficient index space at open.
Missing fields return an empty optional. Lookup validates only the
selected payload. Full validation still checks the original framing and
all payloads. Leave the option off for lazy framing and no extent table.

## Checking two fields in a record

`validate_schema_relation(reader, row, {6, SchemaRelation::less_equal, 4})`
checks that field 6 is at most field 4. The caller supplies one rule per
call. Both IDs must be declared. The numeric relations `less`, `less_equal`
and `equal` compare INT, UINT and DECIMAL exactly. Missing, null or
nonnumeric operands fail at the offending ID. A false comparison fails
at the right ID. Errors include the record ordinal and schema identity.

`requires_present` means that a present left field requires a present
right field. Explicit NULL counts as present. Passing true as the fourth
argument resolves descriptor defaults before testing presence or comparing
values. Use the reader's operation context to bound work across calls.
This API does not add a stored expression or run document-supplied code.

## Previewing a schema rewrite

Call `preview_schema_migration` from `ddm/schema.hpp` with the same reader,
target revision, fields, layout, metadata widths and limits as
`migrate_schema_records`. The preview performs a full in-memory conversion
and discards the bytes. It incurs the same work and allocation charges.
Use the byte counts to plan a full replacement. A successful report lists
retained and added field counts, missing target cells, how many of those
have defaults, and explicit nulls. A missing value remains absent in the
stored record even when it resolves to a default. Removing a field or
attempting an unsupported conversion returns an error. Neither operation
publishes a file.

## Building a container from streams

`publish_streamed_container` in `ddm/storage.hpp` accepts a target path
and a span of `StreamedSection` descriptors. Each descriptor supplies an
ID, profile, required flag, input stream, exact stored byte count and
optional encrypted flag. Inputs need no seeking. Several consecutive
sections can share one stream. The caller must keep inputs and descriptors
alive and stable throughout the call.

The writer plans a 1.1 directory, stages the prefix and copies sections in
order with at most 64 KiB per transfer. Memory also includes the directory,
planning indexes and reader validation state. The staged file must fit the
temporary storage budget. Input charges include the payload transfers and
validation of the completed file. Known encrypted children need the normal
validation key callback. Opaque sections retain their bytes. Publication
replaces the target only after validation. An error can consume part of an
input stream. Use a caller-controlled destination directory.

To update an existing section, call `replace_streamed_section` with a
stable source path, a destination, the section ID, an input stream and
its stored length. The function verifies the source, copies each sibling
by stored extent, recalculates the directory and validates the result.
A changed child must keep its original profile and flags. Use a distinct
destination if the platform prevents replacing an open source file.

## Streaming a stored section

Use `reader.stream_section_bytes(id, output)` to copy a section to an
output stream. The result is true on success, false for an absent ID or
a `DocumentError`. The scratch buffer is capped at 64 KiB and by the
reader's value and allocation limits. The operation context reserves
the full output budget before the first write. A sink failure or
cancellation can leave a partial copy.

This operation copies the stored envelope as is, including ciphertext,
without key lookup, authentication or decompression. Treat the bytes as
untrusted. Use `section(id)` to open the logical child.

## CLI exit codes

| Code | Meaning |
|---:|---|
| 0 | Successful validation or field lookup |
| 1 | I/O or document error |
| 2 | Invalid command line or field ID |
| 3 | Requested field or element is absent |

The field command prints the logical type, byte count and payload as hexadecimal. Diagnostics include absolute byte offsets and available field context.

Use `ddm-inspect element FILE INDEX` for a zero-based list index. The C++ equivalent is `reader.at(index)`. A fixed-width list checks its entire extent at open and reads the selected element directly. Heterogeneous and variable-width lists traverse earlier framing to locate the requested element.

## Records and mixed-profile files

For the supported SchemaDDM records and PackedDDM fixed record arrays,
`reader.record_field(index, id)` resolves a field against the schema
descriptor. Both IDs and indexes are numeric. Fixed record arrays compute
the record address by stride. Variable records scan preceding envelopes
and keep each field inside its owning record.

A ContainerDDM root uses `reader.section(id)` to open a bounded child
document without loading its payload. `reader.sections()` enumerates directory
metadata in physical order. `reader.section_bytes(id)` returns the stored
extent, including unknown optional bytes or ciphertext. Use `section(id)`
for parsed, authenticated access where applicable. The child inherits the original
source lifetime. It uses its own header widths and registry. Call
`child.resolve_reference(value)` to open the target section of a
REFERENCE returned by that child. Calls on a child ordinarily report
positions starting at the child's byte zero. A parent validation rebases
child errors into the container. Reference resolution reports target
opening errors relative to the parent container.

See the [candidate wire rules](https://github.com/YoungLionOrganization/ddm-spec/blob/main/BOOTSTRAP-DRAFT.md).

## Write a StandardDDM field root

Include `ddm/writer.hpp` and link `DDM::Core`.
Pass a span of `StandardField` descriptors to `encode_standard_fields`.
Each descriptor supplies a numeric ID, field name, logical type and encoded
payload bytes. The encoder selects shared widths, writes type information in
the registry, and writes ID, length and value in the body. It returns an
owned byte vector or a structured error. The output-size limit defaults to
64 MiB. The encoder validates its result before returning it.

## Work with 1.1 files

Use `ddm-inspect convert INPUT OUTPUT` to validate an existing document and
write it with a 1.1 outer header. Existing profile payloads, optional feature
envelopes and embedded document versions are preserved. Conversion validates
before replacement and has a 64 MiB input budget. It preserves the original
file if validation or publication fails.

`encode_standard_fields_v1_1` writes a 1.1 field root. For pre-encoded
compound or decimal payloads, supply the metadata widths already used
by those payloads. `nested_at` and `nested_field` access bounded child
values. `decimal_parts` returns byte views of the exact coefficient and
exponent. The original writer entry point continues to produce 1.0.

`DocumentReader::open_mapped` opens a stable file through a read-only
mapping when available and falls back to buffered reads. Do not modify or
truncate the mapped file while a reader or one of its copies is in use.
`publish_document` validates a same-directory staged file before replacing
the target. Serialize writes and control the target directory.

## Additional 1.1 operations

- `map_entry(value, index)` returns a typed key and value. `nested_at`
  also supports SET. Scalar identities normalize redundant sign or zero
  extension. See the format for the admitted key/member types.
- `schema_info()` identifies the stored descriptor. `record_field()`
  preserves absence. `resolved_record_field()` applies a descriptor
  default only to an absent field. Explicit NULL stays NULL. Use
  `migrate_schema_records()` to re-encode compatible revisions under the same
  schema ID. Hybrid mode 12 stores variable fields inline up to their declared
  capacity and puts larger values in an overflow tail.
- `encode_packed_uint()` measures complete fixed, bit-packed, RLE and
  variable-length files for machine-width UINT, including optional
  envelopes. It selects the smallest in that tie order and keeps fixed
  storage for empty input by default. Pass the optional last argument
  `PackedUIntLayout` to force one of these layouts. Unsupported requests
  and insufficient space fail without falling back to another mode.
  Offsets are available through Standard mode 4 only.
- `blob_range()` checks each touched chunk and reads across boundaries.
  `publish_snapshot()` uses a fresh path without replacing a prior
  snapshot. `apply_snapshot_delta()` verifies a SHA-256 base, applies
  ordered byte edits and validates the result before publication. Delta
  edits can be stored using `encode_delta_document()` or `ddm-inspect delta-create`.
  Use `--stream` to generate the edits with bounded buffers. `apply_field_delta()`
  applies a guarded batch to distinct registered StandardDDM root fields.
  Use [apply_ordered_field_delta()](ORDERED-FIELD-DELTA.md) for repeated
  updates whose guards depend on earlier edits. Only the final document
  is returned. Every intermediate document counts toward the staging limit.
  Use [publish_field_transaction()](FIELD-TRANSACTION-ROLLBACK.md) to mix
  these edits with RECORD leaf replacements and write the validated result
  to a new path. An existing destination stays intact.
- Use [resolve_field_path()](TYPED-FIELD-PATHS.md) to inspect a typed
  field or collection path before and after an edit. Check for an error
  and distinguish an absent target from a present NULL. Each lookup
  validates the whole document and may retain the full root field.
- Use [mutate_standard_nested()](NESTED-ARITHMETIC.md) to add or subtract
  an exact INT, UINT or DECIMAL at an existing field or collection path.
  Supply an operand of the same type. Choose `WidthGrowthPolicy::reject`
  if changing metadata widths would be unacceptable.
- Set `DDM_WITH_ZSTD=ON` and `DDM_WITH_OPENSSL=ON` in CMake to enable
  compressed BlobDDM and SHA-256/AES-256-GCM helpers. The default build
  has no codec dependencies. AES-GCM helpers authenticate before returning
  plaintext. Callers provide keys and associated data. CRC32C detects
  corruption in stored chunks.

## Select providers and access modes

- Set `DDM_WITH_LZ4=ON` and `DDM_WITH_DEFLATE=ON` to add the standalone
  LZ4-frame and zlib-wrapped DEFLATE providers to `ddm/compression.hpp`.
  BlobDDM 1.1 maps raw, Zstd, LZ4-frame and zlib-wrapped DEFLATE chunks.
  A build without a provider returns `provider_unavailable` if its codec
  is requested. Set `max_decompressed_chunk_bytes` or `max_decompression_ratio`
  in `ReadLimits` to restrict expansion further. Use
  `encode_authenticated_blob()` with OpenSSL for mode 13. Configure
  `ReadLimits::blob_key` to resolve the stored key IDs. Each touched chunk
  must authenticate before the reader returns or streams that chunk.
  `write_authenticated_blob_stream()` writes the same mode from a known
  logical size using bounded chunk buffers and works with nonseekable streams.
  It checks that the supplied logical size matches the input and enforces
  an optional total output cap. Discard partial output after an error.
- `open_shared_memory()` lets the reader and its views retain an owning
  buffer. `open_mapped()` offers borrowed byte views when the file can be
  mapped. `fixed_sequence_view()` decodes supported scalar values from
  bounded bytes with explicit little-endian interpretation. `MappedEdit`
  supplies mutable private bytes and bounded resize. Its publish method
  validates the edited document before creating a fresh output path.
- `LazyReader` supports bounded LRU or CLOCK caching, selective prefetch,
  and cache metrics. Valid missing fields can be cached. Read failures
  cannot. A cache hit still checks cancellation on both source and cache
  contexts. `clear_cache()` invalidates all copies, drops retained storage
  and forgets the last sequential read. It preserves cumulative counters.
  Reads in progress may finish without restoring invalidated entries.
  Cache storage uses both retained and live allocation budgets. A cache
  hit charges the owning result to the reader context, or to the cache
  context when the reader has none.
  Mode 13 chunk reads via `at()` and ranges via `blob_range()` recheck
  the key provider by default. Sequential prefetch skips those chunks.
  Only set
  `LazyOptions::cache_authenticated_ranges` when authorization and key
  material are fixed for the entire reader lifetime. This retains verified
  plaintext and skips the resolver on hits. To switch sources or key
  policies, open a new reader.
- [`write_blob_stream_exact()`](FORWARD-BLOB.md) writes a known-size record
  between binary cursors. It leaves following bytes unread and can return
  the logical SHA-256 alongside logical and encoded counts.
- `write_blob_stream()` processes one chunk at a time.
  If the output must be published atomically, give it a temporary stream
  and publish only after a successful write.

## Inspect and publish files from the CLI

```sh
ddm-inspect analyze input.ddm --json
ddm-inspect map sample.ddm --field 1
ddm-inspect map sample.ddm --field 1 --key UINT 0100
ddm-inspect map list.ddm --element 0 --at 2
ddm-inspect registry input.ddm
ddm-inspect registry input.ddm --field 2
ddm-inspect registry input.ddm --name age
ddm-inspect registry custom.ddm --type 300
ddm-inspect sections archive.ddm
ddm-inspect sections archive.ddm --id 7
ddm-inspect sections archive.ddm --dependencies --max-references 500
ddm-inspect schema-batch catalog 23 4 2 3 --block first.ddm 8 1 --block second.ddm 12 2
ddm-inspect schema records.ddm
ddm-inspect schema records.ddm --row 0
ddm-inspect schema records.ddm --growth 1024 65536
ddm-inspect record records.ddm 0 7 --resolved
ddm-inspect blob-range data.ddm 7 5
ddm-inspect blob-splice data.ddm --bytes 7 5 --insert patch.bin --output revised-blob.ddm
ddm-inspect optimize values.ddm --dry-run
ddm-inspect snapshot input.ddm snapshot.ddm
ddm-inspect delta-create snapshot.ddm revised.ddm change.ddm --stream
ddm-inspect delta-apply snapshot.ddm change.ddm restored.ddm
ddm-inspect delta-compact snapshot.ddm final.ddm first.ddm second.ddm
```

Use [blob-splice](BLOB-SPLICE-CLI.md) to replace a byte range or whole
chunks in a mode 10 blob. Supply a nonempty binary file or use
`--delete` to remove a range. The command validates the original and
the staged result and requires a fresh output name.

Use [MAP inspection](MAP-INSPECTION.md) to list keys in stored order
or select a pair by position or typed key. A UINT query for 0100 also
matches 01. The response preserves the stored key bytes. The command
validates the entire document before reporting a match or absence.

Use [registry inspection](REGISTRY-INSPECTION.md) for StandardDDM
field or list roots and PackedDDM lists. It validates the full document
and reports declarations, including fields without a stored value.
Name queries return every match. Use a custom type's local number with
`--type` to see its namespace, stable identity, revision and base type.

Use [section inspection](SECTION-INSPECTION.md) to list ContainerDDM
directory entries or find an ID without opening children. The
`--dependencies` query validates known children before reporting
immediate references. It has no key provider.

Use [schema-batch](SCHEMA-BATCH-CLI.md) to locate a global row
interval across separate files with exact catalog bindings. The example
requests three records starting at row 2. Insert `--hex` before the
first `--block` to include the complete encoded frames. Keep all inputs
stable during the query.

Use [schema inspection](SCHEMA-INSPECTION.md) for JSON descriptors,
physical row offsets or a growth estimate. The last example with
`--growth` allows capacities up to 1024 bytes for growing fields and
65536 added slot bytes across all rows. These queries validate the
records without printing their contents.

Use [catalog queries](SCHEMA-CATALOG-CLI.md) to list verified keys for a
logical revision or check which layouts match a file. Inspect the
selected descriptor before choosing an explicit migration target.

```sh
ddm-inspect schema-catalog catalog list 23 4
ddm-inspect schema-catalog catalog match v3.ddm
ddm-inspect schema-catalog catalog show 23 4 8 latest
ddm-inspect schema-catalog catalog show 23 4 8 1
```

To [migrate through a catalog](SCHEMA-MIGRATION-CLI.md), specify the
target schema ID, revision, layout ID and layout revision. Preview the
conversion, then choose a fresh destination. Both calls check the inputs.

```sh
ddm-inspect schema-migrate v3.ddm catalog 23 4 8 1 --dry-run
ddm-inspect schema-migrate v3.ddm catalog 23 4 8 1 --output v4.ddm
```

Use `ddm-inspect optimize values.ddm optimized.ddm` with a fresh path.
Starting with DDM-29, an existing destination (including the input path)
returns `destination_exists` and keeps its original bytes. Both previews
use the same layout planner as the two-pass reader encoder.

`list_element_type()` reports the shared type of a homogeneous sequence
even if it has no values. Repacking into another homogeneous layout
retains the type for empty sequences. All-NULL typed offset lists require
a nullable destination to preserve their type and validity bits. For an
empty input, `optimize` requires an explicit UINT descriptor.

Snapshot and delta commands require a fresh output path. Delta creation
and application require OpenSSL for SHA-256. The buffered writer uses
multiple ranges for distant equal-size changes and a prefix/suffix
replacement for size changes. With [--stream](STREAMING-DELTA.md),
the writer can also skip long equal runs after local insertions or
deletions. It compares full patch costs before choosing the output.
Compaction verifies each intermediate revision in order and publishes only the final snapshot.


## Edit and inspect logical fields

- [bind_field()](FIELD-BINDINGS.md) resolves a declaration in the current
  reader or an explicit chain of sections. Supply a local ID or a unique
  name. Schema columns require an ID. A binding keeps the descriptor
  available even when no value is stored.
- `field_registry()` enumerates declarations, including fields that only
  occur inside nested RECORD values. `field_ids(name)` preserves all
  matches when names are reused.
- `encode_registered_sequence()` uses a required, versioned registry
  envelope to describe nested record fields once for the list. Pass the
  same metadata widths used in the framed payloads. Use
  `ddm-inspect element-field FILE INDEX ID` to inspect a nested field.
- [remove_unused_fields()](UNUSED-FIELDS.md) drops a batch of local
  field IDs from a Standard field root or a 1.1 Standard or Packed
  list. A single live ID, even in a nested RECORD, blocks the batch.
  Opaque optional features also block nonempty requests.
- [edit_list_registry()](LIST-REGISTRY-EDITS.md) appends declarations
  and renames existing IDs in 1.1 Standard and Packed lists. The body
  and unrelated envelopes stay byte-identical. An optional 0x0001
  blocks the edit because that feature ID is already in use.
- `mutate_standard_fields()` preserves the source version, widths and
  optional feature bytes. A missing replacement removes a value. An
  empty replacement span stores an empty value for an admitted type.
- `schema_layout()` shows physical widths and modes alongside the
  logical schema revision. `validate_schema_record()` in `ddm/schema.hpp`
  evaluates caller-owned rules using exact integer and decimal comparisons.
  `fixed_record_field_view()` borrows a fixed-stride payload where the
  backing supports views.

## Edit StandardDDM field roots

`edit_standard_fields()` adds declarations and renames existing ones in the
same batch as root-value changes. New values can use IDs declared by that
batch. Retained children keep their encoded payloads and declaration IDs.
`replace_standard_record_field()` takes an array of registered field IDs.
Each intermediate value must be a RECORD, including records wrapped in
DYNAMIC. Encode a replacement with the existing widths and include the
TYPE prefix for a dynamic leaf. The operation validates the rebuilt
document before returning bytes.

Use `reencode_standard_fields()` or
`ddm-inspect reencode-widths source.ddm target.ddm 2 2 2 1 1` to change
the ID, TYPE, LENGTH, REF and OFFSET widths of a field root. Nested
metadata is rewritten and the CLI publishes at a fresh path. Unknown
optional metadata and opaque values require their original widths.

`encode_type_registry()` builds the required StandardDDM 1.1 type
descriptor. Assign IDs 256–65,535 and choose at least two-byte TYPE
metadata. `type_definition()` resolves the stored type and exposes its
built-in representation. Compare canonical bytes computed by each
owning reader to compare custom scalars across documents. These bytes
use the stable type identity, namespace and type revision.
[Type registry wire rules](https://github.com/YoungLionOrganization/ddm-spec/blob/main/FORMAT-1.1.md#document-local-custom-type-registry)

To add types and their first values to an existing StandardDDM 1.1
field root, use [declare_standard_types()](TYPE-DECLARATIONS.md).
Pass the expected registry state, target identity and revision, ordered
type additions and any new fields. A conflict or invalid value prevents
the entire edit.

To import a scalar type table from another StandardDDM 1.1 field
root, use [merge_standard_types()](SCALAR-REGISTRY-MERGE.md).
Map every donor type to a free ID or a matching definition. Optionally
map selected custom scalar fields to fresh field IDs in the same call.

## Insert or delete SchemaDDM records

Include `<ddm/schema.hpp>` and supply complete SchemaDDM files as byte spans.
Use `encode_schema_records` to prepare a batch under the same descriptor.

```cpp
auto inserted = ddm::splice_schema_records(original, 2, 0, batch);
auto removed = ddm::splice_schema_records(original, 2, 1);
auto replaced = ddm::splice_schema_records(original, 2, 1, batch);
```

Ordinals start at zero. Insert at the record count to append. The batch
must have an identical bootstrap, feature envelopes, mode and schema
descriptor. The two counts may differ. A mismatch returns `conflict`.
The writer retains the original count width and rejects overflow. Only
complete record frames move, including their local overflow tails. Field
IDs and schema identity stay fixed. Later row ordinals can change.

Both inputs and the rebuilt file undergo full structural validation.
Caller-defined business rules remain the responsibility of
`validate_schema_record`. The result owns new storage. Existing readers
continue to borrow their original input. For inspection,
`reader.record_boundary(i)` locates the frame prefix or fixed row start
without decoding its payload. Pass the count to locate the end boundary.
Use `reader.record_extents(i)` for validated field offsets in descriptor
order. Payloads retain their dynamic tag. Missing and explicitly null
slots have distinct storage states and no byte range.

## Replace a SchemaDDM field

Use `replace_schema_field` from `<ddm/writer.hpp>` to change one stored
value while keeping its field ID, schema revision and physical layout.

```cpp
const std::array text{std::byte{0x58}, std::byte{0x59}};
auto updated = ddm::replace_schema_field(original, 0, 8,
    ddm::RecordValueInput{ddm::ValueType::string, text});
```

Pass `std::nullopt` to remove an optional value, or
`RecordValueInput{ValueType::null, {}}` to store an explicit null when
allowed. For a dynamic field, supply `ValueType::dynamic` and include the
actual type prefix in its bytes. A fixed-width field must fit exactly.

The operation validates the source, rebuilds one frame and validates the
result. Other frames and the descriptor are copied unchanged. In modes 9
and 12, values beyond inline capacity require overflow permission. Editing
a value compacts the row's tail and recomputes later offsets. This is a
copy of the file, so keep the returned buffer alive for any new reader.

## Persist schema layouts

Use `encode_schema_records()` with an empty record sequence to produce a
layout descriptor. `publish_schema_layout()` persists it at a key that
combines logical schema ID and revision with physical layout ID and
revision. Multiple layout keys can coexist. `open_schema_layout()`
checks the stored key and returns a reader for the chosen descriptor.
The caller is responsible for publishing mutually compatible layouts
under a logical revision. Policy descriptors and mixed physical layouts
within one data file remain open.
[Schema catalog entry format](https://github.com/YoungLionOrganization/ddm-spec/blob/main/SCHEMA-CATALOG-1.md)

## Rebuild directories and store immutable snapshots

`mutate_container()` rebuilds offsets from the requested section order and
copies retained opaque and encrypted extents exactly. Encrypted sections
must authenticate against their stable directory identities. Supply the
section-key callback through `ReadLimits`. Use
`encode_container_with_fields()` to build reference-bearing children in
their parent directory scope.

### Publishing files safely (12.2.3)

Use a caller-controlled directory and serialize updates. Core creates a
temporary file in that directory, writes and flushes it, closes the handle,
then validates the staged document. A failed validation, cancellation or
insufficient output budget before the move leaves the old name intact.
The final output reservation counts against the operation's cumulative
budget even if the filesystem subsequently refuses the move.

| Operation | POSIX | Windows |
| --- | --- | --- |
| Stage and flush | `mkstemp` creates an owner-only file subject to the umask. `fsync` flushes its data. | `CreateFileW` uses `CREATE_NEW` and the default security descriptor. `FlushFileBuffers` flushes its data. |
| `publish_document()` | `rename` replaces an existing destination atomically. | `MoveFileExW` requests replacement and write-through. Sharing modes may prevent replacement. |
| `publish_snapshot()` | Link the new file at a fresh name, then unlink the staging name. | Move with write-through and without the replacement flag. |
| Durable variants | After the name becomes visible, sync the parent directory. A failed sync returns `durability_uncertain`. | Return `unsupported_feature` before staging. |

Snapshot collisions return `destination_exists` and preserve the earlier
snapshot. Replacement publishes the staged file's permissions. Core does
not copy the old file's ownership, access policy or extended attributes.
Ordinary publication does not promise directory-entry survival after power
loss. These guarantees depend on filesystem support for the stated
operations. Cleanup of a temporary name after an error is best effort.

In `ddm/blocks.hpp`, use `store_block_snapshot()` for an in-memory document
or `store_block_snapshot_file()` for a stable source file. Both deduplicate
blocks and produce the same ordered identities. Persist them with
`encode_block_manifest()`. Restore through `decode_block_manifest()` and
`restore_block_snapshot()`. Restoration verifies the Merkle root and each
block, validates the staged document and publishes it at a fresh path.
File capture and restore keep a block buffer and the digest metadata in
memory, with separate limits for document parsing. Keep source files and
the caller-controlled block directory stable during these operations.

Run `ddm-inspect blob-extract FILE OFFSET LENGTH > output.bin` to stream
a binary range. If extraction fails, the file can contain a verified
prefix. Publish the destination only after the command succeeds.

## Check StandardDDM version compatibility

From a full Core checkout on Linux with a C++20 compiler, run
`python3 tests/version_skew.py /path/to/ddm-inspect`. The test builds
the historical 1.0 reader and writer at `9f97a94` in a temporary directory.
It checks exact writer bytes, reads a UINT before and after changing
widths with the current CLI, then verifies that the legacy reader refuses
the 1.1 upgrade. The test uses only local Git objects.

## When a view can share storage

Keep a file stable until the final reader **and** retained view have been
destroyed. A mapped range can become unsafe if another process truncates
the file. Publish replacements at a controlled path instead of changing
mapped bytes. For in-memory input, use immutable shared ownership when
a view must point into the original buffer.

A retained copy counts against both live allocation and retained-byte
limits until the last view or slice is destroyed. A small slice keeps
the full original copy alive. Sharing a slice adds no second charge.

| Requested bytes | Backing and validation |
| --- | --- |
| `byte_view` or stored `section_bytes` | A bounded range shares mapped or immutable shared storage. Ordinary file I/O and borrowed memory use a bounded copy for retained views. A raw range proves bounds only. |
| Standard field or fixed-schema field | The field view validates the selected value and resolves a dynamic type prefix. It retains a slice of the backing when possible. Variable schema records use the value API. |
| Standard or Packed mode 2 | `fixed_sequence_view` checks fixed framing and descriptor support. Use `validate_all` before relying on all payloads. Other list encodings require logical access through the reader. |
| Plain child section | A child can share the parent range. The section extent bounds every child access. |
| Encrypted child section | Stored bytes include the encrypted envelope. Logical access verifies and decrypts into separate storage. Child views retain that plaintext buffer and cannot point directly into ciphertext. |
| Blob logical ranges | Use `blob_range` or `stream_blob_range`. Stored chunks may need checksum verification, authentication and decompression. There is no contiguous raw view of arbitrary logical ranges. |

Even directly shared bytes may be unaligned. Use the little-endian view
accessors and check their optional results. Wide integers can exceed a
native return type. Do not cast the byte pointer to a typed array.
Private edit spans expire when resized, moved or destroyed. Shrinking
a buffered edit retains its capacity and allocation charge. A replacement
allocation must fit alongside the previous buffer until the copy succeeds.

## Edit a mode 10 BlobDDM snapshot

Use `DocumentReader::plan_blob_splice(offset, remove_bytes, insert_bytes)`
to inspect the affected interval without decoding the file. Chunk indices
and stored file offsets are half-open. The stored interval includes chunk
headers. Insertions between chunks touch no existing chunk. For an edit
inside a chunk the plan identifies the logical prefix and suffix to keep.
The plan checks arithmetic and framing. It does not validate chunk contents.

```cpp
#include <ddm/revisions.hpp>

std::optional<ddm::DocumentError> replace_bytes(
    const std::filesystem::path& old_file, const std::filesystem::path& fresh_file,
    std::span<const std::byte> replacement) {
    return ddm::splice_blob_file(old_file, fresh_file, 7, 5, replacement);
}
```

Use zero removal for insertion, the current logical size as the offset
for append, and empty replacement for deletion. To truncate, delete from
the new logical end through the old end. Keep the input file stable.
An existing destination is never replaced.

For whole chunks, use `splice_blob_chunks_file(old_file, fresh_file,
first_chunk, remove_chunks, replacement)`. The indexes refer to the
original directory. Append at `reader.info().entry_count` with zero
removals. Use `reader.blob_chunk_offset(index)` for logical offsets,
including the end boundary. Out-of-range indexes return no offset.

The file operation verifies the entire source including removed bytes,
copies untouched frames verbatim, and emits the changed interval as raw
chunks. The default chunk cap is 64 KiB. The existing length width and
reader value limit can lower it. A new chunk count that cannot fit the
original width is rejected. The writer checks the staged file before
publication. Budget for two validation passes and a complete temporary
file. Peak data buffers depend on chunk size and codec, plus directory
storage proportional to chunk count. For large files, explicitly set
the file, validation, allocation and operation budgets. This API uses
existing mode 10 framing. It rejects authenticated mode 13 pending WD-029.

### Optional 10 GiB BlobDDM stress test

Use a 64-bit build and a volume with at least 22 GiB free. The test
requires a new directory and removes its own files on completion.
It writes a sparse source where supported and a full output file.
The ordinary test suite uses a smaller fixture.

```sh
cmake -S . -B build-stress -DCMAKE_BUILD_TYPE=Release -DDDM_ENABLE_MMAP=OFF
cmake --build build-stress --target ddm-stress-blob
build-stress/ddm-stress-blob build-stress/blob-work
```

The program replaces 4 KiB across a chunk boundary in a 10 GiB raw
blob with 1 MiB chunks. It raises the file and cumulative validation
budgets while limiting live allocations tracked by OperationContext to
16 MiB. It checks both sides of the edit, the beginning and end, the
original reader, and release of temporary storage and allocation leases.

## Streaming StandardDDM BYTES fields

For a 1.1 field root containing only BYTES, provide the ordered registry,
input streams and exact lengths before writing. Both ends can be
forward-only binary streams. This example consumes two consecutive
extents of the same stream.

```cpp
#include "ddm/writer.hpp"
#include <array>

std::optional<ddm::DocumentError> write_fields(std::istream& source,
                                                std::ostream& destination) {
    const std::array fields{
        ddm::StreamedBytesField{1, "prefix", source, 10},
        ddm::StreamedBytesField{2, "payload", source, 131075},
    };
    return ddm::write_standard_bytes_fields(fields, destination);
}
```

The writer checks the registry and total encoded size before emission.
It reads exactly the declared number of bytes per field. Zero consumes
nothing. Trailing bytes remain available to the caller. No backpatch or
trailer is needed. Besides metadata, scratch space is at most 64 KiB.
The default file size limit is 64 MiB. Supply a larger third argument
when required. A successful return completes the document. The caller
must check flushing or closing the stream before publishing a file.
Discard the entire output on error, including a short source or a failed
write. A source read error identifies the field and intended output offset.

For existing documents call `reader.stream_bytes_field(2, destination)`.
It returns true for present values including empty bytes, false for
absence, or a diagnostic. It skips earlier payloads and can use the
optional field index. It only accepts a directly declared BYTES field
in a Standard field root. The copy buffer is bounded by 64 KiB,
`max_value_bytes` and `max_reader_allocation_bytes`. Use an operation
context to cap the total output independently. A successful selected
read does not validate the rest of the document.

For a forward-only source of known encoded length, call
`DocumentReader::read_streamed_bytes_field(input, file_bytes, id, output, limits)`.
The length covers exactly one document starting at the current position.
The reader checks every field frame in one pass and discards unselected
payloads through a bounded buffer. There is no index to revisit, so
`index_fields` has no effect on this operation. Success consumes exactly
one document and leaves a following document untouched. The result
distinguishes absence from a present empty field. A late duplicate ID
or a truncated skipped field invalidates earlier output. Discard that
output and do not assume the input is at the next boundary after failure.
