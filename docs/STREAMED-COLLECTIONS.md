# DDM-17 · Writing MAP and SET field trees

## Describe a collection

Pass preorder nodes to the existing [tree writer](STREAMED-TREES.md).
For StandardDDM 1.1, MAP children alternate between key and value.
Supply two immediate children per pair, with no IDs. An odd count
fails preflight. The writer stores the pair count. SET takes one
child per member. A nested value and all its descendants occupy one
child position in its parent. Empty collections have zero children.
A field declared DYNAMIC still needs its concrete type on the node.

This C++20 example writes the independent 45-byte map-set.md document.

```cpp
#include <ddm/writer.hpp>
#include <array>
#include <sstream>

auto write_example(std::ostream& output) {
    using T = ddm::ValueType;
    using N = ddm::StreamedNode;
    const std::array registry{ddm::FieldDefinition{1,"m",T::map},
                              ddm::FieldDefinition{2,"s",T::set}};
    std::istringstream in(std::string("\1A\1\0\1",5));
    const std::array nodes{
        N{1,T::map,2}, N{{},T::unsigned_integer,0,&in,1}, N{{},T::string,0,&in,1},
        N{2,T::set,2}, N{{},T::unsigned_integer,0,&in,1}, N{{},T::unsigned_integer,0,&in,2}};
    return ddm::write_standard_tree({registry,nodes,{1,1,1,1,1}},output,45);
}
```

Measured leaves may share a source. For [EOF trees](EOF-TREES.md)
supply separate sources, all lengths zero, and use write_standard_eof_tree
with a scratch directory. Discard any output prefix on error. Invalid
UTF-8, a short source or a duplicate can be discovered during emission.
For a fresh path use publish_standard_tree or publish_standard_eof_tree.
They verify the staged document before create-only publication. Retry
with fresh input. An existing destination stays intact.

## Identity and bounds

Only scalar identities from the [1.1 collection grammar](MAP-SET-VALIDATION.md)
are accepted. This includes nonempty TIMESTAMP and DURATION keys and
members. Ordinary values use the existing streamed tree types. The
writer preserves stored order and physical widths. It compares logical
type and normalized bytes within the owning preorder frame. Two equal
keys in different maps are independent. The reader and writer share
normalization in src/scalar_stream.hpp.

The planner bounds immediate children by max_fields, including both
halves of each pair. It checks explicit widths, total output, depth
and node counts before measured transfer. It limits the sum of original
identity lengths across the tree to max_reader_allocation_bytes. With
an operation context, it reserves these bytes against live allocation
and charges materialization before emission. Metadata charges include
128 bytes per node for possible index entries. Retained identities
live through emission. Ordinary value payloads use the transfer buffer.
Apply input, work and scratch limits for the extra EOF capture pass and
allow separate verification costs for publication.

## Evidence for 6.1.8.2.7 and 6.1.8.3.7

Assignment abf1819. Linux x86-64 and GCC 14.2.

- ddm-core `2f90b84a813c4b252fef50e2ed6d0a4455de3b4e97fec35ea1694c677d616df0`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
  (FORMAT-1.1.md, MAP and SET with scalar identities)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
  (fixtures/map-set.md and STD-VISIT-MAP-PAIR)

Use the [build, install, strict Make and scale commands](NESTED-SCALAR-STREAMS.md#evidence)
for both ON and OFF, then the [adapter procedure](CONTAINER-EXTRACTION.md#reproduction)
at the revisions above. The new local tests in tests/nested_stream.cpp
exercise src/writer.cpp, src/storage.cpp and src/document.cpp. The
initial writer failed the independent 45-byte comparison. One-byte
transfers now produce those exact bytes with the sentinel unread.
The two-pair extension matches all 51 bytes. A repeated key fails at
37 in field 1. A widened duplicate SET member fails at 43 in field 2
on both publication paths, leaving the directory empty. A fresh retry
succeeds. A second write with a different value preserves the first file.

Both builds passed 20/20 CTests, 7/7 installed consumers, 397/397
independent cases, 19 lazy checks, 19 observations per mapped and
buffered path and 35 large Blob checks at each of one and four workers.
OFF exercises buffered fallback. Strict Make passed. The C++20 example
compiled and produced 45 bytes. In a disposable installed consumer
copy change the expected comparison length in write_collections from
45 to 44, rebuild ddm-nested-stream-consumer against the ON install
and run with a fresh scratch path. The test failed at
`exact streamed collections` before scratch creation.

For an 8,388,611-byte generated STRING value and one-byte BYTES key,
both publications produced 8,388,662 bytes. The test projected slot 1
and checked every byte under a 128 KiB live cap and a 128-byte
materialization limit. Largest input and output requests were 4,096
bytes. The EOF spool adds the two source lengths to scratch usage.

| Source | Peak temporary bytes | Peak live ON | Peak live OFF | Work units |
| --- | ---: | ---: | ---: | ---: |
| Measured | 8,388,662 | 6,502 | 6,486 | 25,165,846 |
| EOF | 16,777,274 | 7,030 | 7,014 | 33,554,462 |

The library counters cover publication and projection. Live and temporary
charges returned to zero. They exclude process RSS and OS caching.
