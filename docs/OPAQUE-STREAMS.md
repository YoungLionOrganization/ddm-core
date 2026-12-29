# DDM-19 · Dynamic scalar resolution and OPAQUE streams

## Preserve stored bytes

In StandardDDM 1.1, OPAQUE (0x1A) is an extension value with no
canonical comparison rule. Reading it copies every byte, including
zero and invalid UTF-8 octets. No extension handler runs. Keep the
returned type alongside the bytes. A successful empty optional means
absence. A present OPAQUE with length zero is an explicit empty value.

A DYNAMIC declaration (0x1B) uses one TYPE_WIDTH discriminator inside
its field LEN. The direct scalar reader and the path reader return
the actual type and payload length, excluding that discriminator.
Static field bodies omit it. A short, unknown or repeated discriminator
fails within the field. For a composite use a path to a scalar leaf.
Direct scalar validation rejects composites. Full nested validation
also visits unselected siblings.

For example, the independent dynamic-field.md vector contains UINT 42
in field 1 and OPAQUE bytes AA BB in field 2. This C++20 function writes
the same field tree from a single measured source.

```cpp
#include <ddm/writer.hpp>
#include <array>
#include <sstream>

auto write_example(std::ostream& output) {
    using T = ddm::ValueType;
    using Node = ddm::StreamedNode;
    const std::array defs{ddm::FieldDefinition{1,"d",T::dynamic},
                          ddm::FieldDefinition{2,"x",T::opaque}};
    std::istringstream in(std::string("\x2a\xaa\xbb",3));
    const std::array nodes{Node{1,T::unsigned_integer,0,&in,1},
                           Node{2,T::opaque,0,&in,2}};
    return ddm::write_standard_tree({defs,nodes,{1,1,1,1,1}},output,34);
}
```

Use a concrete type on each node. For independent EOF sources supply
zero lengths and use the [EOF tree API](EOF-TREES.md). For static
OPAQUE use either direct scalar writer. Preserve the original document
context when copying an existing extension. Use [verified import](NESTED-FIELD-IMPORT.md)
for a byte-exact field root. Discard a sink prefix after any failure.
Create-only publication verifies a private stage and protects an
occupied destination. Retry with fresh input.

The BYTES-only operation requires a static BYTES declaration, even when
a DYNAMIC field resolves to BYTES. OPAQUE has no canonical form and
cannot be a MAP key or SET member. See [DDM-20](REGISTERED-STREAMS.md) for registered types.
Reference resolution remains outside these streaming operations. The 1.0 reader
does not admit the two 1.1 assignments.

## Evidence for 6.1.8.2.9 and 6.1.8.3.9

Assignment 73b9ccb. Linux x86-64, GCC 14.2.

- ddm-core `bf32e335c0ddd8c074fa5ed6e33540b4bd7bd3da101e5b484457b50f1255c7c5`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0` (FORMAT-1.1.md, Dynamic and opaque fields)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e` (fixtures/dynamic-field.md)

Run the [Release, install, Make and scale commands](NESTED-SCALAR-STREAMS.md#evidence)
for ON and OFF and the [adapter procedure](CONTAINER-EXTRACTION.md#reproduction)
at these revisions. Also run
`make test-scalar-stream CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`.

The original full traversal rejected the second field at offset 32.
The local tests in tests/nested_stream.cpp exercise src/document.cpp,
src/scalar_stream.hpp, src/writer.cpp and src/storage.cpp. They now
read both fields on indexed memory, unindexed memory and a forward
source with one-byte transfers. Repeating 0x1B at offset 28 still
fails on field 1. A two-byte discriminator split across a one-byte
extent fails at 25. Known-length publication, EOF publication and
import reproduce all 34 bytes. Invalid dynamic input leaves scratch
empty. Fresh input succeeds and a collision keeps the original bytes.

Each configuration passed 20/20 CTests, 7/7 installed consumers,
397/397 independent cases, 19 lazy checks, 19 observations per mapped
and buffered path and 35 large Blob cases at each of one and four
workers. OFF exercises buffered fallback. Both strict Make targets
passed. The C++20 example compiled and produced 34 bytes. In a disposable
copy of tests/consumer and its sibling sources, change only the expected
field 2 bytes in the direct call in opaque_fields from AA BB to AA BA.
Rebuilding ddm-nested-stream-consumer against the ON install and running
with a fresh scratch path failed at `direct opaque payload` before
scratch creation.

An 8,388,611-byte generated OPAQUE under a DYNAMIC declaration produced
8,388,648 bytes. The test verified every payload byte via a backed path
and direct forward read. The discriminator was excluded both times.
The live limit was 128 KiB, the materialization limit was 128 bytes
and the largest source and sink transfers were 4,096 bytes.

| Input | Peak temporary bytes | Peak live ON | Peak live OFF |
| --- | ---: | ---: | ---: |
| Measured | 8,388,648 | 6,373 | 6,357 |
| EOF | 16,777,259 | 6,549 | 6,533 |

Library charges cover publication, validation and both projections.
They exclude RSS and OS caching. Live and temporary leases returned
to zero.
