# DDM-11 · Reading one nested scalar (6.1.8.2.2)

For a StandardDDM field root, supply the root field ID separately.
Each following component selects a RECORD field ID or a zero-based
LIST, TUPLE, UNION, [SET or MAP](MAP-SET-PATHS.md) position. UNION has just position zero. DYNAMIC
resolves without consuming a path component. An empty path selects
the root field itself. The existing direct BYTES and scalar calls
keep their original restrictions.

## C++20 example

The independent LIST/TUPLE example contains the string A under field 1,
list position 1 and tuple position 0. With an open reader, call the
following function and inspect the result before accepting the output.

```cpp
#include <ddm/document.hpp>
#include <array>

auto extract(const ddm::DocumentReader& reader, std::ostream& sink) {
    constexpr std::array<std::uint64_t,2> path{1,0};
    return reader.stream_scalar_path(1,path,sink);
}

auto extract_next(std::istream& source, std::uint64_t size, std::ostream& sink) {
    constexpr std::array<std::uint64_t,2> path{1,0};
    ddm::ReadLimits limits;
    limits.max_value_bytes = 4096;
    return ddm::DocumentReader::read_streamed_scalar_path(source,size,1,path,sink,limits);
}
```

Check for DocumentError. Discard all output on any error, including
a malformed sibling following the selected leaf. A successful empty
optional means absence. A present ScalarFieldInfo gives the resolved
type and payload length excluding the dynamic discriminator. NULL,
empty BYTES and empty STRING each have length zero. BOOL false has
one zero byte. INT and UINT preserve every stored byte. STRING passes
through incremental UTF-8 validation.

## Validation and cost

The backed call reuses ordinary or indexed root lookup. It visits
the direct frames of every selected composite to the end, checking
local bounds, counts, RECORD declarations and duplicate IDs. It skips
unselected payloads by extent. The forward call consumes skipped bytes
in chunks, scans remaining root frames even on a miss and stops at the
declared file boundary on success. Neither call recursively validates
skipped siblings. For a single forward pass that also checks siblings,
use [read_verified_scalar_path](VERIFIED-FIELD-PATHS.md). Use validate_all
for whole-document validation.

Descending through a scalar gives invalid_structure. Ending at a
composite, a repeated dynamic discriminator or selecting an unsupported
type gives unsupported_feature. [Registered types](REGISTERED-STREAMS.md)
retain their local IDs. Other profiles and nested writing remain outside this API.

Path length is bounded by max_value_depth and 256. Each visited
composite observes max_fields. Its child frames spend one unit each
from a shared max_canonical_work allowance. RECORD indexes charge 128
bytes per entry against the reader allocation limit. OperationContext
also bounds recursion, nodes, live allocations, work and output. Opening
charges the declared input size even when the file reader skips bytes.
Transfer chunks are limited by max_value_bytes, the reader allocation
limit and 64 KiB. Allow for registry and duplicate tracking in addition
to transfer memory.

## Evidence

Tested on Linux x86-64 with GCC 14.2.

- ddm-core `d520ab58a674abc5845e2d79ad8a9ea3860018bdada7e1e3ee5b09501b5d2826`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
  (FORMAT-1.1.md nested values and dynamic fields)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
  (nested-values.md and dynamic-field.md)

tests/nested_stream.cpp checks the public API in include/ddm/document.hpp
and the scanner in src/document.cpp against independent literal bytes.
The LIST returns UINT 42 and STRING A. RECORD resolves UINT 9, UNION
returns true and DYNAMIC yields UINT 42. Changing byte 32 of the LIST
to 2 reports truncated input at 33. Extending the RECORD child into
the next root frame fails at 35. Duplicate IDs after a match, invalid
UTF-8, unsupported discriminators, depth, count, work, cancellation,
output caps and sink failure have dedicated checks.

Repeat with flag set to ON and OFF in fresh directories.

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
"$d/core/ddm-test-nested-stream" "$d/scale" 8388611
make test-nested-stream CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
```

Each build passed 20/20 CTests and 7/7 installed consumers. Strict Make
passed. In a disposable copy of tests/consumer and its sibling sources,
change the expected STRING A to B in nested_stream.cpp. Building
ddm-nested-stream-consumer against the enabled install and running it
with a fresh scratch path failed at `independent nested payload`.

The generated 16,777,272-byte file contains two 8,388,611-byte siblings.
The backed reader requested 8,388,661 bytes including framing and never
requested a range overlapping the skipped sibling. Forward input reached
EOF after the whole document. The trace callback measures backed reads
only. Both sinks checked every selected byte in writes of at most 4,096.
Peak live charges were 6,373 bytes enabled and 6,357 disabled under a
128 KiB cap. Both paths charged 8,388,613 work units and released live
leases. These are library counters, excluding process RSS and OS caching.

Use the [adapter commands](CONTAINER-EXTRACTION.md#reproduction) with
the above revisions for each install. Both configurations passed 397
independent cases without skips, 19 lazy checks, 19 observations each
for mapped and buffered modes and 35 large Blob checks each at one
and four workers. OFF exercised buffered fallback. The new API checks
are local regressions using independent vectors. The corpus is unchanged.
