# DDM-09 · Streaming StandardDDM scalar fields

## Choosing an operation

For direct fields in a StandardDDM field root, provide the wire payload
and its exact byte count. The 1.1 writer emits one registry and writes
each ID, LEN and payload in declaration order. A shared input advances
by exactly the lengths supplied. Keep the streams and names alive until
the call returns. For example, to create a file containing a three-byte
STRING and an explicit NULL from one stream, use the following C++20 code.

```cpp
#include <ddm/writer.hpp>
#include <ddm/storage.hpp>
#include <array>
#include <sstream>

std::optional<ddm::DocumentError> save(const std::filesystem::path& path) {
    std::istringstream data("Ali");
    const std::array fields{
        ddm::StreamedScalarField{1,"name",ddm::ValueType::string,data,3},
        ddm::StreamedScalarField{2,"note",ddm::ValueType::null,data,0}};
    ddm::ReadLimits limits;
    limits.context = ddm::OperationContext::create({.max_temp_storage_bytes=4096});
    return ddm::publish_standard_scalar_fields(path,fields,4096,limits);
}
```

For a pipe use `write_standard_scalar_fields(fields, output, 4096, limits.context)`.
The writer checks the registry, types, fixed lengths, widths, total size
and output budget before reading payload bytes. It never seeks. A short
source, bad payload, cancellation or I/O failure can leave a prefix on
an external stream. Discard it and retry with fresh inputs.

File publication reserves the exact temporary extent before transfer,
finishes private staging in the destination directory, reopens it, runs
`validate_scalar_fields()` and commits only to an unused path. The same
context covers writing and verification. Allow for reads during reopening.
A rejected stage releases its temporary lease and leaves an existing
destination intact. Directory durability follows the existing fresh
snapshot contract. The default writer output ceiling is 64 MiB.

## Reading and validation

Use `reader.stream_scalar_field(id, output)` on an opened document or
`ddm::DocumentReader::read_streamed_scalar_field(input, file_bytes, id, output, limits)`
for a forward source. Inspect the result for a DocumentError first.
An empty optional means absent. A present ScalarFieldInfo carries type
and length even for zero bytes. The forward path scans framing to the
declared end, including frames after the selected ID. On success the
next document remains unread. Discard partial output on error.

Selective reads validate the selected value. Use `validate_scalar_fields()`
on a backed reader to check all stored values, including skipped fields.
The transfer buffer is bounded by 64 KiB and the reader's value and
allocation limits. The registry and framing still require metadata
space. Validation byte and node limits apply to the full pass.

STRING accepts UTF-8 across chunks including embedded zero. BYTES is
opaque. INT and UINT retain every byte of a nonempty payload, including
sign and magnitude padding. BOOL accepts one byte, 0 or 1. NULL requires
zero length. See [DDM-19](OPAQUE-STREAMS.md) for OPAQUE and direct
DYNAMIC scalar reads. For 1.1 FLOAT, DECIMAL and temporal payloads see
[numeric streams](NUMERIC-STREAMS.md). Existing byte-only lookup still rejects STRING. Nested
paths, dynamic dispatch, other encodings and unknown-length input remain
outside 6.1.8.2.1 and 6.1.8.3.1.

## Evidence and reproduction

Tested on Linux x86-64 with GCC 14.2 using these revisions.

- ddm-core `ac24121309acfb02e707b1bfd9d426fdc05ef7779337e2c80d59008c55dabc67`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
  (BOOTSTRAP-DRAFT.md and FORMAT-1.1.md)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
  (STD-FIELD-001 in standard-field.md and standard-bytes-fields.md)

In tests/scalar_stream.cpp the 1.0 example yields Ali, and the BYTES
writer reproduces the independent 1.1 example. The additional local
mixed expectation uses 41 header bytes, one count, six ID/LEN pairs
and 14 payload bytes. Both pipe and file match all 68 bytes. The tests
cover one-byte validation, indexed and sequential reads, a four-byte
character spanning the writer boundary, a nine-byte integer, malformed
UTF-8 and BOOL, trailing duplicate ID, short input and failed output.
A 67-byte staging or output cap rejects before consumption. A 13-byte
validation cap rejects during reopening. Exact limits of 68 and 14
succeed. Cancellation during reopening leaves an empty directory.

Repeat with flag set to ON and OFF in separate temporary directories.

```sh
flag=ON
d=$(mktemp -d)
cmake -S . -B "$d/core" -DCMAKE_BUILD_TYPE=Release \
  -DDDM_WITH_OPENSSL=$flag -DDDM_WITH_ZSTD=$flag -DDDM_WITH_DEFLATE=$flag -DDDM_ENABLE_MMAP=$flag
cmake --build "$d/core" -j4
ctest --test-dir "$d/core" --output-on-failure
cmake --install "$d/core" --prefix "$d/pkg"
cmake -S tests/consumer -B "$d/client" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$d/pkg"
cmake --build "$d/client" -j3
ctest --test-dir "$d/client" --output-on-failure
"$d/core/ddm-test-scalar-stream" "$d/scale" 8388611
make test-scalar-stream CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
```

Each build passed 19/19 CTests and 6/6 installed consumers. The focused
strict Make target passed. To check sensitivity, copy tests/consumer
and its sibling test sources to a temporary tree. In the mixed literal
in scalar_stream.cpp change only the last name byte from 'n' to 'x'.
Build ddm-scalar-stream-consumer against the enabled install. The run
failed at `exact mixed output` before creating the scratch directory.

Both large runs generated 8,388,611 ASCII bytes on demand and checked
every extracted byte in a counting sink. The file occupied 8,388,647
bytes. Input requests peaked at 65,536 bytes and sink writes at 4,096.
Under a 128 KiB live allocation cap the shared context charged 65,568
peak live bytes, 58 materialized bytes across the two header reads
(128-byte limit) and 25,165,835 work units. Live and temporary charges
returned to zero. These counters measure library charges only. The
131,075-byte default case had the same peak.

Repeat the [adapter procedure](CONTAINER-EXTRACTION.md#reproduction)
for both installs with the revisions above. Each passed 397/397 cases
with no skips, 19 lazy checks, 19 observations each for mapped and
buffered modes, and 35 large Blob checks each at one and four workers.
OFF exercised buffered fallback. The mixed scalar checks are local
regressions. The independent corpus and format are unchanged.
