# DDM-20 · Registered values in StandardDDM 1.1 field streams

## Local types and payloads

A required 0x0002 feature defines local IDs from 256 through 65535.
The registered base controls framing and validation. A static field
stores ID, LEN and payload. A dynamic field stores its discriminator
inside LEN. Neither adds a second tag for the base. A scalar result
retains the selected local ID and raw bytes, including integer padding.

With a reader opened on the first type-registry.md document, this C++20
example checks the local definition and extracts UINT bytes 2A 00.

```cpp
#include <ddm/document.hpp>
#include <sstream>

bool read_count(const ddm::DocumentReader& reader) {
    std::ostringstream sink;
    auto result = reader.stream_scalar_field(1, sink);
    auto info = std::get_if<std::optional<ddm::ScalarFieldInfo>>(&result);
    if (!info || !*info) return false;
    auto id = static_cast<unsigned>((*info)->type);
    auto def = reader.type_definition(id);
    return id == 300 && def && def->base == ddm::ValueType::unsigned_integer &&
           def->name_space == "org.test" && def->revision == 3 &&
           sink.str() == std::string("*\0",2);
}
```

Keep the reader alive while borrowing a definition. For identity across
documents consult the namespace, stable type identity and type revision.
Local ID alone cannot identify a type outside the source document.
The forward entry points return the local ID without a registry handle.
Keep the matching registry separately when interpreting their output.

[Path extraction](NESTED-SCALAR-STREAMS.md) follows the base layout
through custom composites. RECORD still resolves field IDs through
the document. A built-in child of a custom parent retains the child's
own type. The direct BYTES-only API requires a static built-in BYTES.
Registered keys and SET members remain unsupported even with UINT
bases. MAP values may be registered. Optional metadata cannot authorize
a custom type. No registry inheritance or external handler is involved.

Selection can skip invalid sibling content. Discard the sink prefix
after an error. Use [full validation and import](NESTED-FIELD-IMPORT.md)
to check all values and preserve the registry and framing exactly.
See [registered trees](REGISTERED-TREES.md) for constructing new declarations.

## Evidence for 6.1.8.2.10 and 6.1.8.3.10

Assignment fa3079d. Linux x86-64, GCC 14.2.

- ddm-core `64f3e7f7ca5e3864ca6304d6974ed8b3ffce424bd031ab70b907c34ac55f5e94`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0` (FORMAT-1.1.md, required feature 0x0002)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e` (fixtures/type-registry.md)

Run the [Release, install, strict Make and scale commands](NESTED-SCALAR-STREAMS.md#evidence)
with ON and OFF and the [adapter procedure](CONTAINER-EXTRACTION.md#reproduction)
at these revisions. The API checks in tests/nested_stream.cpp use three
independent documents and local derivatives. Initially the full walker
rejected ID 300. Now indexed and unindexed memory and one-byte forward
reads return ID 300 with padded 42, ID 400 with unpadded 42 and ID 300
with unpadded 42 in org.other. These agree with ordinary field reads.

Local cases cover custom RECORD, LIST and UNION bases, a dynamic UTF-8
string, a custom MAP value, duplicate-sensitive identity restrictions,
unknown and oversized IDs, validation budgets and cancellation.
Invalid UTF-8 in a registered field fails at 101 under root 1 before
publication. A fresh retry preserves all source bytes. A conflicting
write leaves the first document intact.

Each configuration passed 20/20 CTests, 7/7 installed consumers,
397/397 independent cases, 19 lazy checks, 19 observations each for
mapped and buffered modes and 35 large Blob cases at one and four
workers. OFF uses buffered fallback. Strict Make passed. The example
compiled and read the first independent document successfully. In a
disposable consumer copy change the expected ID for count300 from
300 to 301 in registry_fields. Rebuilding ddm-nested-stream-consumer
against the ON install failed at runtime at `independent nested payload`
before scratch creation.

The scale case derives a registered STRING from the first fixture,
widens LENGTH_WIDTH to four and generates 8,388,611 payload bytes.
The encoded file occupies 8,388,724 bytes. Backed and forward readers
validated it and checked every projected byte. Import matched every
source byte including the registry. With a 128 KiB live limit and
128-byte materialization limit, all five paths charged 104 materialized
bytes and peaked at 6,879 live bytes ON and 6,863 OFF. Transfers
reached 4,096 bytes. Only import used scratch, peaking at 8,388,724
bytes. All live and temporary leases returned to zero. These library
counters exclude process RSS and OS caching.
