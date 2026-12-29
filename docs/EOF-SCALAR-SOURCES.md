# DDM-10 · StandardDDM fields ending at EOF

Use 6.1.8.3.2 when each direct scalar arrives on a separate binary
stream and its length is unknown until EOF. The result follows the
existing StandardDDM 1.1 field grammar. For a single input containing
several values with known boundaries use [DDM-09](SCALAR-STREAMS.md).

## C++20 example

```cpp
#include <ddm/storage.hpp>
#include <array>
#include <sstream>

std::optional<ddm::DocumentError> save(const std::filesystem::path& path) {
    std::istringstream text("Ali"), empty;
    const std::array fields{
        ddm::EofScalarField{1,"name",ddm::ValueType::string,text},
        ddm::EofScalarField{2,"data",ddm::ValueType::bytes,empty}};
    ddm::ReadLimits limits;
    limits.context = ddm::OperationContext::create({.max_temp_storage_bytes=8192});
    return ddm::publish_standard_eof_fields(path,fields,4096,limits);
}
```

For a forward sink call
`ddm::write_standard_eof_fields(directory,fields,output,4096,limits)`.
Keep all names and streams alive throughout the call. Start every
source in good state, including empty sources. A short binary read
ending at EOF completes that value. An exception mask that reports EOF
is supported. A bad stream or a throwing buffer signals I/O failure.
A producer must signal errors explicitly because clean EOF defines
the boundary. Use blocking streams with ordinary binary read semantics.
Cancellation is cooperative between transfers. A blocked read must
return before the next checkpoint.

## Storage and errors

The caller controls a stable scratch directory or destination parent.
Use a private directory appropriate to the sensitivity of the data.
The code in src/storage.cpp checks the minimum plan via src/writer.cpp,
then appends all payloads to one exclusive temporary file. A single
replay stream supplies measured lengths in declaration order. The
DDM-09 writer selects final widths and validates the six scalar types.
Capture offsets are relative to the current input. Replay validation
uses document offsets. A late validation or I/O error may leave a
prefix in an external sink. Discard it and retry with fresh sources.

Publication holds the payload spool while writing and reopening a
second private file. It validates the entire root and creates only
an unused destination. The usual fresh-file durability and cleanup
conditions apply. Neither operation seeks an application stream.

For P payload bytes and E encoded bytes, allow P temporary bytes for
a stream or P + E for publication. The default encoded cap is 64 MiB.
Capture also bounds cumulative payload by this cap. Width growth and
framing can still cause rejection after capture. The shared context
charges input and work for capture and replay, plus verification reads
for publication. Final output is charged once. Cumulative charges can
survive failure. Live metadata scales with field count and transfer
buffers stay within 64 KiB each. At a depleted budget a peek can
confirm EOF without consuming another byte.

## Verification

Linux x86-64, GCC 14.2, ddm-core
`28097a60f05c86007504c44dbbeaeb34bd890da1f94b0840e48cb1fb69b875f2`.
Use the [DDM-09 reproduction commands](SCALAR-STREAMS.md#evidence-and-reproduction)
with this core revision and the same ddm-spec 104b8e5
(BOOTSTRAP-DRAFT.md and FORMAT-1.1.md) and ddm-conformance 8821845.
Run both flag settings. Use the [adapter commands](CONTAINER-EXTRACTION.md#reproduction)
for each install.

In tests/scalar_stream.cpp the EOF writer reproduces the 42 bytes in
standard-bytes-fields.md. The file path reproduces the separate 68-byte
mixed expectation with a nine-byte INT, a false BOOL and explicit NULL.
An output ceiling of 67 bytes or temporary limit of 81 rejects it.
Exactly 68 and 82 succeed. The tests inspect directory contents and
live charges after failure, preserve an occupied destination and
exercise cancellation during staged verification. Split UTF-8 and
a 65,536-byte input exercise length growth and exact EOF probing.

Both builds passed 19/19 CTests, 6/6 installed consumers, 397/397
independent cases without skips, 19 lazy checks, 19 observations each
for mapped and buffered modes (fallback with mapping off) and 35 large
Blob checks each at one and four workers. Strict Make passed. For a
negative control, copy tests/consumer and its sibling test sources into
a disposable tree. Change only 255 to 254 in the byte_fields literal
sequence 2,1,5,0,255,97 and build ddm-scalar-stream-consumer against
the enabled install. It failed at `EOF independent BYTES` with an empty
scratch directory. The independent corpus remains unchanged.

In both configurations the generated 8,388,611-byte STRING yielded
8,388,647 encoded bytes. The counting sink checked each byte. Capture
requested at most 65,536 bytes and extraction wrote at most 4,096 per
transfer. EOF publication and extraction charged 65,616 peak live bytes
under a 128 KiB limit, 58 materialized bytes and 33,554,447 work units.
Scratch peaked at 16,777,258 bytes. The original declared-length path
used 65,568 peak live bytes and 8,388,647 scratch bytes. All live and
temporary leases were released. Figures are library counters, excluding
process RSS and stream implementation overhead.
