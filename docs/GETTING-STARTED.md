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
  default only to an absent field. Explicit NULL stays NULL.
- `encode_packed_uint()` compares complete fixed, RLE and bit-packed
  sizes and writes the smallest candidate. It accepts machine-width UINT
  values and returns all three sizes with its decision.
- `blob_range()` checks each touched chunk and reads across boundaries.
  `publish_snapshot()` uses a fresh path without replacing a prior
  snapshot. `apply_snapshot_delta()` verifies a SHA-256 base, applies
  ordered byte edits and validates the result before publication. Delta
  edits can be stored using `encode_delta_document()` or `ddm-inspect delta-create`.
- Set `DDM_WITH_ZSTD=ON` and `DDM_WITH_OPENSSL=ON` in CMake to enable
  compressed BlobDDM and SHA-256/AES-256-GCM helpers. The default build
  has no codec dependencies. AES-GCM helpers authenticate before returning
  plaintext. Callers provide keys and associated data. CRC32C detects
  corruption in stored chunks.

## Select providers and access modes

- Set `DDM_WITH_LZ4=ON` and `DDM_WITH_DEFLATE=ON` to add the standalone
  LZ4-frame and zlib-wrapped DEFLATE providers to `ddm/compression.hpp`.
  BlobDDM 1.1 defines raw and Zstd chunks. A build without a provider returns
  `provider_unavailable` if that codec is requested.
- `open_shared_memory()` lets the reader and its views retain an owning
  buffer. `open_mapped()` offers borrowed byte views when the file can be
  mapped. `fixed_sequence_view()` decodes supported scalar values from
  bounded bytes with explicit little-endian interpretation.
- `LazyReader` supports bounded LRU or CLOCK caching, selective prefetch,
  and cache metrics. `write_blob_stream()` processes one chunk at a time.
  If the output must be published atomically, give it a temporary stream
  and publish only after a successful write.

## Inspect and publish files from the CLI

```sh
ddm-inspect analyze input.ddm --json
ddm-inspect record records.ddm 0 7 --resolved
ddm-inspect blob-range data.ddm 7 5
ddm-inspect optimize values.ddm --dry-run
ddm-inspect snapshot input.ddm snapshot.ddm
ddm-inspect delta-create snapshot.ddm revised.ddm change.ddm
ddm-inspect delta-apply snapshot.ddm change.ddm restored.ddm
ddm-inspect delta-compact snapshot.ddm final.ddm first.ddm second.ddm
```

Snapshot and delta commands require a fresh output path. Delta creation
and application require OpenSSL for SHA-256. The delta writer emits a
byte-range replacement based on the longest common prefix and suffix.
Compaction verifies each intermediate revision in order and publishes only the final snapshot.
