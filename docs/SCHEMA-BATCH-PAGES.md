# DDM-79 · Retained record pages across files (7.1.9.6)

Use read_page to fetch a bounded interval from a [verified batch](SCHEMA-BATCH.md).
For example, request rows 100 through 124 in at most eight file
intersections, with at most 1 MiB of encoded records in total.

```cpp
#include <ddm/schema.hpp>

auto fetch(const ddm::SchemaBatch& batch) {
    return batch.read_page(100, 25, 8, 1024 * 1024);
}
```

Check the DocumentResult for DocumentError before taking the move-only
SchemaBatchPage. Each entry in page.segments() pairs the original
[range metadata](SCHEMA-BATCH-RANGES.md) in range with a ByteView in
data. Read data.bytes() for exactly the indicated complete frames,
including any length prefixes, bitmaps and overflow tails. File headers
are excluded. Interpret each segment with its own catalog binding.
Repeated files remain separate in input order. Mixed layouts within
one document remain open under WD-027.

The segment span borrows from the page. Reacquire it after moving the
page and discard it before destruction or replacement. The page can
outlive its batch. Copy a ByteView to keep its backing independently
and keep that copy alive while using its byte span. Keep input files
unchanged while readers or views exist.

## Limits and failure

src/schema_catalog.cpp builds the plan internally using the open readers.
A count of zero through the end position yields an empty page. Out-of-bounds
intervals return constraint_violation. Either short cap returns resource_limit
before payload transfers. Planning may still read record lengths.

For S segments, construction holds both the temporary range array and
the page array, each O(S). The plan lease ends after construction and
the page retains its array charge. After planning, each intersection
costs one additional work unit plus the reader's byte_view operation.
The per-view max_value_bytes applies to the entire intersection. File
reads copy the selected bytes once per segment under the shared context's
allocation, retention and materialization limits. No concatenation or
reopening is required. Cancellation or a later reader failure returns
one diagnostic and releases partial results. Cumulative work and bytes
already materialized remain charged.

## Evidence

- ddm-core `00ee574aecfa891fd1fe1b0cb2ae228d4be2c7969d8a7422dc275c675e4a09da`
- ddm-core `dd5c6954fb40dbb29321a9d709bd770d0d7c9edf498c31818628e47b8d08f007`
- ddm-spec SCHEMA-CATALOG-1.md and FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-catalog.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The tests/schema_migration.cpp client first failed to compile without
SchemaBatchPage and read_page. In independent_catalog the literal catalog
fixture and derived one-row block yielded UINT 42 at byte 25.

The separate same-core mixed_batch control checks all 15 intervals
across four rows in six blocks with checkpoint intervals zero and one.
The full selection returns 2, 30 and 2 bytes from blocks 1, 3 and 4.
The middle segment includes frames of 13 and 17 bytes. Single-byte
length probes are distinguishable from every payload in this fixture.
The file trace showed one payload transfer per intersection and none
for short caps. Tests also cover repeated paths, extreme positions and
cancellation. With only two retained bytes available, the first segment
was materialized and the second failed. Live allocation and retention
returned to baseline. A copied 17-byte view survived destruction of
both batch and page and released its charge on last use.

On Linux x86-64, GCC 14 syntax checks and Clang 19 object builds
passed for src/schema_catalog.cpp and tests/schema_migration.cpp
with -std=c++20 -Wall -Wextra -Wconversion -Werror -Iinclude.
GCC checked the example above. With DDM_ENABLE_SANITIZERS=ON,
ctest -R '^schema_migration$' passed under ASan and UBSan.
Both Makefile targets passed with

```sh
make -j3 DDM_TEST_DIR="$(mktemp -d)" test-numeric test-schema-migration \
  CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
```

Repeat the [Release and corpus commands](SCHEMA-BLOCK-FIT.md#evidence)
using the core revision above. With mapping, OpenSSL, Deflate and
Zstd enabled together and disabled together, each build passed
29 CTests and 15 installed consumer tests. Each independent report
recorded 397 passes with no failures, errors or untested cases.
Large Blob checks passed 35 cases with one and four workers per
configuration. These suites cover regressions. The native migration
test directly exercises retained batch pages.
