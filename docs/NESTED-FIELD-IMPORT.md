# DDM-12 · Validating and importing an encoded field root

## Choosing a reader

Use `reader.validate_nested_fields()` on a StandardDDM field root to
check every stored value without assembling entire collections. This includes
unselected siblings and all root frames even on an indexed reader.
The forward entry point consumes one known-size document on success.
It leaves the following byte unread. Both return an empty optional
on success and a DocumentError on failure.

[Path extraction](NESTED-SCALAR-STREAMS.md) skips unselected payloads.
A successful projection says nothing about their contents.
For extraction and bounded validation in one forward pass, use
[verified projection](VERIFIED-FIELD-PATHS.md).
`validate_scalar_fields()` checks direct scalars only. Use `validate_all()`
for general profile and value support within its materialization limits.

The bounded traversal supports STRING, BYTES, BOOL, NULL, INT, UINT,
[1.1 numeric payloads](NUMERIC-STREAMS.md) and [OPAQUE](OPAQUE-STREAMS.md)
through RECORD, LIST, TUPLE, UNION and DYNAMIC. [DDM-15](MAP-SET-VALIDATION.md)
adds MAP and SET with bounded retention of keys and members. [Registered
types](REGISTERED-STREAMS.md) use the current document’s base definitions. The implementation
uses the field registry for RECORD IDs and consumes dynamic discriminators
inside their enclosing length. Each composite ends exactly at its declared
boundary. Value failures retain absolute offsets and the root field ID.

## C++20 example

Choose one operation for a given forward input. Import performs its own
verification after staging. Both calls consume input and can stop early
on failure.

```cpp
#include <ddm/storage.hpp>

auto verify(std::istream& source, std::uint64_t bytes) {
    ddm::ReadLimits limits;
    limits.max_value_bytes = 4096;
    return ddm::DocumentReader::validate_streamed_fields(source,bytes,limits);
}

auto save(const std::filesystem::path& path, std::istream& source, std::uint64_t bytes) {
    ddm::ReadLimits limits;
    limits.max_file_bytes = 64 * 1024 * 1024;
    limits.max_value_bytes = 4096;
    limits.context = ddm::OperationContext::create({.max_temp_storage_bytes=limits.max_file_bytes});
    return ddm::import_standard_fields(path,source,bytes,limits);
}
```

Use a binary source and a stable caller-controlled destination directory.
The importer copies exactly the supplied extent to private staging,
closes it, reopens it and verifies the complete root before create-only
publication. All encoded bytes survive unchanged. Existing destinations
remain intact. The usual fresh snapshot durability conditions apply.
On failure use fresh input and allow for cumulative budget charges.

## Limits

For an encoded size E, reserve 2E input bytes for copying and reopening,
E output bytes and E temporary bytes. The preflight uses division to
avoid doubling overflow. Transfer size is bounded by 64 KiB,
max_value_bytes and max_reader_allocation_bytes. Opening still requires
header and registry metadata. Set max_file_bytes to bound import size.

Each root payload spends its length once from max_validation_bytes.
Nested framing and child payloads are included in that extent. Every
visited value spends one validation node. A dynamic discriminator
resolves the value within that node. Child frames share max_canonical_work
and duplicate indexes use the shared allocation budget. Counts respect
max_fields. Composite nesting is limited by max_value_depth and 256.
OperationContext additionally limits work, allocations and recursion.
Cancellation is cooperative between transfers and frames.

## Reproduction and evidence

Linux x86-64, GCC 14.2. Tested ddm-core
`f8c2c9ced49bd815d99d0219300a424d5ea6dca2d23711e25938a5edec6bd69d`
with ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
(BOOTSTRAP-DRAFT.md and FORMAT-1.1.md) and ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
(standard-field.md, nested-values.md and dynamic-field.md). Repeat
the [DDM-11 commands](NESTED-SCALAR-STREAMS.md#evidence) with this core
revision and both flags, including the strict Make target and the
8,388,611-byte sibling size. Use the [adapter procedure](CONTAINER-EXTRACTION.md#reproduction)
for each install.

In tests/nested_stream.cpp the 34-byte LIST/TUPLE consumes ten validation
bytes and four nodes. One below either limit fails. The RECORD/UNION
shares a seven-byte payload budget across two roots. Replacing byte 33
of the LIST with 255 preserves the UINT projection and fails full
validation at 33. Changing byte 40 of the second example to 2 reports
invalid BOOL under field 3. The independent legacy STD-FIELD-001 also
passes in backed, indexed and forward modes.

Import accepts exactly 68 input, 34 output and 34 temporary bytes for
the LIST. Lowering any by one rejects before the first source byte.
Malformed siblings, cancellation on reopening, short input and budget
failure leave no file. A retry yields the independent bytes and a
second import preserves the occupied destination.

Both builds passed 20/20 CTests, 7/7 installed consumers, 397 independent
cases with no skips, 19 lazy checks, 19 observations each for mapped and
buffered modes and 35 large Blob checks each at one and four workers.
OFF exercised buffered fallback. Strict Make passed. For a negative
control, copy tests/consumer and its sibling test sources to a disposable
tree. In nested_stream.cpp change only the expected invalid_utf8 offset
in whole_cases from 33 to 32. The installed ddm-nested-stream-consumer
failed at `full nested diagnostic` before creating the scratch directory.

The 16,777,272-byte generated LIST was checked via open_file and a
forward stream and imported from a fresh source. A chunked comparison
confirmed every byte. The largest measured transfer was 4,096 bytes.
Peak charged live bytes were 6,373 enabled and 6,357 disabled under a
128 KiB cap. Full validation charged 16,777,227 work units, import
33,554,499. Validation used no temporary storage. Import peaked at
16,777,272 temporary bytes. All temporary and live leases were released.
The measurements cover library charges only and exclude process RSS.
