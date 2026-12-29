# DDM-16 · Scalar paths through MAP and SET (6.1.8.2.6)

## Select by stored position

Use one path component per container level. SET uses a zero-based
member index. For zero-based MAP pair i, the key occupies slot 2*i
and its value occupies 2*i+1. Check that i fits before computing the
slot in caller code. These slots exist only in the reader API. The
file still stores a pair count followed by alternating typed children.

In the two-pair extension of fixtures/map-set.md, field 1 has keys
UINT(1) and UINT(2). The following calls select the second value,
STRING B, from separate copies of that document.

```cpp
#include <ddm/document.hpp>
#include <array>

constexpr std::array<std::uint64_t,1> second_value{3};

auto from_reader(const ddm::DocumentReader& reader, std::ostream& sink) {
    return reader.stream_scalar_path(1, second_value, sink);
}

auto from_stream(std::istream& input, std::uint64_t bytes, std::ostream& sink) {
    ddm::ReadLimits limits;
    limits.max_value_bytes = 4096;
    return ddm::DocumentReader::read_streamed_scalar_path(
        input, bytes, 1, second_value, sink, limits);
}
```

Field 2 with path {1} selects the second SET member, UINT(256),
yielding bytes 00 01. A MAP whose first value is a SET uses {1,0}
for the first member. DYNAMIC consumes no path component. Distinguish
a missing slot (empty optional) from NULL or empty BYTES (present type
and zero length). Selected identities follow the scalar grammar,
including nonempty TIMESTAMP and DURATION. Widths are preserved.

Discard all output on error. A missing value header or trailing bytes
can invalidate a parent after a write. Projection checks framing and
the selected path. It skips sibling payloads and does not index identities.
For example, replacing 00 01 by 01 00 still returns the stored bytes
but makes the SET invalid. Use [complete validation](MAP-SET-VALIDATION.md)
on a separate pass for uniqueness. Forward projection consumes one
known-size document on success. Use fresh input for another pass.

MAP count is limited to max_fields / 2 before expansion. Each child
costs a work unit, including skipped slots. Depth counts containers,
not pairs. See [nested limits](NESTED-SCALAR-STREAMS.md#validation-and-cost)
for output, work and cancellation. See [streamed construction](STREAMED-COLLECTIONS.md)
for the corresponding writer.

## Evidence

Assignment 729038f. Linux x86-64 with GCC 14.2.

- ddm-core `6f1796e4737c4afaa97cc179810b3a9a6ed0d3207770ae7d5d66725cae290b4a`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
  (FORMAT-1.1.md, MAP and SET with scalar identities)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
  (fixtures/map-set.md and STD-VISIT-MAP-PAIR)

Use the [build and scale commands](NESTED-SCALAR-STREAMS.md#evidence)
with ON and OFF and the [adapter procedure](CONTAINER-EXTRACTION.md#reproduction)
at these revisions. Local tests in tests/nested_stream.cpp exercise
include/ddm/document.hpp and src/document.cpp with literal independent
vectors. Before the change the first MAP value failed projection.
Indexed and unindexed memory readers and one-byte forward reads now
return A. The second pair returns UINT(2) and B. Malformed UTF-8 fails
at 27, a missing value at 27 and an overlong sibling at 30 after A.
The nested MAP/SET case passes at depth two, count two, three child
work units and one output byte. Each one-below case fails.

Each Release configuration passed 20/20 CTests, 7/7 installed consumers,
397/397 independent cases, 19 lazy checks, 19 observations each for
mapped and buffered paths and 35 large Blob checks each with one and
four workers. OFF uses buffered fallback. Strict Make passed. In a
disposable installed consumer copy change the second MAP value expected
at slot 3 from B to C, rebuild ddm-nested-stream-consumer against the
ON install and run with a fresh scratch path. It failed at
`independent nested payload` before scratch creation.

The scale run placed 8,388,611 BYTES octets on either side of a MAP
pair with one byte on the other side. Each document was 8,388,662 bytes.
The sink verified every byte with a 4,096-byte transfer ceiling, a
128 KiB live cap and a 128-byte materialization cap.

| Selection and input | Backed bytes traced | Peak charged ON | Peak charged OFF |
| --- | ---: | ---: | ---: |
| Small key or value, file | 51 | 2,278 | 2,262 |
| Large key or value, file | 8,388,661 | 6,373 | 6,357 |
| Either size, forward | n/a | 6,373 | 6,357 |

No traced file read overlapped the skipped payload. Forward reads
consumed the entire document in requests of at most 4,096 bytes.
Projection used no temporary storage and released all live leases.
These are library counters excluding RSS and OS caches. Full validation
still rejects the large key at offset 45 under the same memory limits.
