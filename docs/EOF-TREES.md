# DDM-14 · Constructing nested fields from EOF sources

## C++20 usage

Use the [DDM-13 preorder description](STREAMED-TREES.md) with explicit
metadata widths. For EOF calls every length must be zero. Assign each
supplied leaf its own binary stream with a distinct stream buffer.
The first leaf below supplies the unsigned integer 42. The second
supplies the string A inside a TUPLE.

```cpp
#include <ddm/writer.hpp>
#include <ddm/storage.hpp>
#include <array>
#include <sstream>

std::optional<ddm::DocumentError> save(const std::filesystem::path& path) {
    using namespace ddm;
    const std::array registry{FieldDefinition{1,"x",ValueType::list}};
    std::istringstream number("*"), text("A");
    const std::array nodes{
        StreamedNode{1,ValueType::list,2},
        StreamedNode{{},ValueType::unsigned_integer,0,&number},
        StreamedNode{{},ValueType::tuple,1},
        StreamedNode{{},ValueType::string,0,&text}};
    const StreamedTree tree{registry,nodes,{1,1,1,1,1}};
    ReadLimits limits;
    limits.context = OperationContext::create({.max_temp_storage_bytes=36});
    return publish_standard_eof_tree(path,tree,34,limits);
}
```

For an external binary sink use
`write_standard_eof_tree(directory,tree,output,34,limits)` with fresh
sources. Keep all streams, spans and names stable throughout the call.
Use a controlled scratch directory or destination parent. The output
ceiling defaults to 64 MiB. Existing known-length entry points continue
to consume exactly their declared lengths and permit shared sources.

## Capture and replay

Composite nodes carry no stream. A missing scalar source denotes an
empty value. NULL must be empty. STRING and BYTES may be empty. INT
and UINT require a nonempty source, as do TIMESTAMP and DURATION.
See [numeric streams](NUMERIC-STREAMS.md) for FLOAT and DECIMAL minima. BOOL needs a single byte, 0 or 1.
A DYNAMIC declaration takes a concrete node type. Field IDs and
positional children follow the same rules as known-length trees.

The writer checks the minimum plan before capture, including required
one-byte minima. Sources must start in good state. A clean EOF ends a
leaf, including a short final read under an EOF exception mask. Use
blocking streams that report failures explicitly. All supplied sources
advance in preorder into one private payload file. The writer measures
the tree again using actual lengths before emitting any prefix.
An enclosing length may exceed its explicit width even if every leaf
fits. This failure consumes input and leaves the sink untouched.

Late validation, cancellation or I/O failure can leave partial external
output. Discard it and retry with fresh sources. File publication reopens
the encoded stage and checks all supported values before creating an
unused destination. Existing fresh snapshot durability conditions apply.

For P bytes of payload and E encoded bytes, allow P temporary bytes for
external output or P + E for publication. The shared context charges
input and work for capture and replay plus verification on publication.
Encoded output is charged once. Cumulative charges can survive failure.
Metadata grows with the description. Capture and replay chunks are
bounded by 64 KiB, max_value_bytes and max_reader_allocation_bytes.
Keep enough room for registry and duplicate indexes. Cancellation is
cooperative between transfers. MAP, SET, mixed length conventions and
automatic width selection remain outside this operation.

## Evidence for 6.1.8.3.5

Linux x86-64 with GCC 14.2. Tested ddm-core
`13c6d316eccbc5022b58727b7575dd4f64a7556fbe9fec7c8c57ba1286ab6153`,
ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
(FORMAT-1.1.md nested values and dynamic fields) and ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
(nested-values.md). Repeat the [DDM-11 commands](NESTED-SCALAR-STREAMS.md#evidence)
using this core revision, both flag settings, strict Make and the
8,388,611-byte size. Use the [adapter commands](CONTAINER-EXTRACTION.md#reproduction)
with both installs.

tests/nested_stream.cpp compares both independent examples and a local
31-byte DYNAMIC LIST. One-byte transfers preserve the euro sign. The
34-byte example with two payload bytes succeeds at exactly 36 temporary
and 34 output bytes. Lowering either by one rejects it. A failed leaf,
invalid final UTF-8 and verification cancellation leave the directory
empty. A retry succeeds and a collision preserves the original bytes.

Each build passed 20/20 CTests, 7/7 installed consumers, 397 independent
cases without skips, 19 lazy checks, 19 observations per mapped and
buffered mode and 35 large Blob checks each at one and four workers.
OFF exercised buffered fallback. Strict Make passed. In a disposable
copy of tests/consumer and sibling sources, change only the final euro
byte in the eof_tree expectation from 172 to 173. The installed
ddm-nested-stream-consumer rejected it at `EOF dynamic tree`.

The generated 8,388,611-byte STRING yielded an 8,388,689-byte file
with 16,777,300 peak temporary bytes. The counting sink checked every
extracted byte. Both transfer directions peaked at 4,096 bytes. The
shared context charged 33,554,479 work units and 7,605 peak live bytes
enabled or 7,589 disabled under a 128 KiB cap. The exact 65,536-byte
case had the same live peaks. All live and temporary charges returned
to zero. These counters exclude process RSS and caller-owned storage.
