# DDM-78 · Physical record ranges across files (7.1.9.5)

Use a [verified batch](SCHEMA-BATCH.md) to map a contiguous page of
rows to complete encoded records in the original files.

```cpp
#include <ddm/schema.hpp>

auto page(const ddm::SchemaBatch& batch) {
    return batch.plan_range(100, 25, 8, 1024 * 1024);
}
```

This requests global rows 100 through 124 with at most eight segments
and 1 MiB of aggregate record data. Inspect the DocumentResult before
using the vector. Each SchemaBatchRange identifies one intersection.

| Member | Meaning |
| --- | --- |
| block_index | Zero-based position in the original input sequence |
| key | Exact logical and physical catalog binding |
| global_row, local_row | First selected row in the batch and in this file |
| row_count | Number of contiguous selected rows in this block |
| offset, length | Absolute starting byte and byte count within this file |

Ranges follow input order. Repeated paths and keys keep their original
positions. File headers are excluded. Variable records include length
prefixes, bitmaps, slots and any selected overflow tails. Decoding a
slice still requires its descriptor and metadata widths. The plan
owns only numbers. Retain the original file mapping and keep the
files unchanged while using it. Planning performs no writes and
provides no protection against concurrent replacement.

## Bounds and work

A zero count is valid from position zero through row_count() inclusive.
The planner rejects a start past the end or a count greater than the
remaining rows with constraint_violation. The segment and byte caps
are inclusive. Either short cap returns resource_limit without a
partial plan. The byte cap limits the selected record data. Operation
context allocation limits cover the vector during construction.

src/schema_catalog.cpp locates the first row by binary search, counts
nonempty intersections and reserves that many entries. It walks the
same block interval again to emit the plan. Both walks charge work
even for empty blocks. For B blocks and K positions crossed the index
work is O(log B + K). Storage is linear in the emitted segment count.
The reader computes two record boundaries per segment. Fixed-stride
positions use arithmetic. Variable records can require length scans
from the beginning of the block or a checkpoint. Configure
list_checkpoint_interval at batch open to bound these scans.
Planning never reads field values or reopens a catalog entry.
Mixed layouts inside a single document remain open under WD-027.

## Evidence

- ddm-core `dd5c6954fb40dbb29321a9d709bd770d0d7c9edf498c31818628e47b8d08f007`
- ddm-spec SCHEMA-CATALOG-1.md and FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-catalog.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The first tests/schema_migration.cpp client failed to compile without
SchemaBatchRange. In independent_catalog the derived one-row block
bound to the independent layout 8 revision 1 yielded one byte at
offset 25, UINT 42.

The separate mixed_batch control compares same-core files with literal
record bytes. All 15 valid intervals over four rows passed with
checkpoint intervals zero and one. The complete plan was

| Block | Global rows | Offset | Length |
| --- | --- | --- | --- |
| 1 | 0 | 28 | 2 |
| 3 | 1–2 | 32 | 30 |
| 4 | 3 | 28 | 2 |

The hybrid frames measured 13 and 17 bytes, including a four-byte
tail in the second frame. Tests cover short budgets for every nonempty
interval, work and memory exhaustion, lease cleanup, cancellation,
extreme indices, repeated files and a batch with no rows.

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
test directly exercises batch range planning.
