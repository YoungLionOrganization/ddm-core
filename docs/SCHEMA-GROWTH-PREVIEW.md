# DDM-81 · Preview overflow growth (7.1.8.5)

Before [moving all tails inline](OVERFLOW-DISCOVERY.md), inspect the
space cost of growing a SchemaDDM 1.1 mode 9 or mode 12 block. This
example limits growing fields to 1 KiB each, gross slot growth to
64 KiB and the report to 128 descriptors.

```cpp
#include <ddm/schema.hpp>

auto estimate(const ddm::DocumentReader& source) {
    return ddm::preview_schema_overflows(source, {1024, 65536},
                                        128 * sizeof(ddm::SchemaFieldGrowth));
}
```

Check the result for DocumentError. On success, the move-only
SchemaGrowthPreview owns the descriptor summaries. The reader can
be destroyed. The read-only fields() span borrows the report. Discard
the span before moving, replacing or destroying its owner.

Each entry gives the field ID, current capacity, proposed capacity,
overflow count and total tail bytes in descriptor order. The proposed
capacity is the larger of the current width and the longest stored
payload. Dynamic tags contribute to payload length. Missing fields,
resolved defaults and explicit nulls contribute no tail bytes.

## Interpreting the estimate

For each growing field, multiply the increase by rows, including
absent and null cells. The sum is added_slot_bytes. Each overflow
stores the entire payload in the tail, so removed_tail_bytes sums
full lengths. At unchanged metadata widths the projection is

    projected_bytes = source file bytes - removed_tail_bytes + added_slot_bytes

Use projected_bytes to compare space costs. A successful estimate
does not guarantee a writable target. For example, maxima from
different records can produce a combined slot region that exceeds
the record length width. The writer still checks encoding limits,
memory and output budgets. Publication also requires a fresh path.

The fit and preview paths share reserve_growth in src/schema.cpp.
The first growing column above either ceiling yields constraint_violation
with its ID. An unchanged wide column is exempt. A block with no
growth returns constraint_violation without a field ID. Unsupported
layouts return unsupported_feature. Malformed records fail validation
before a report can be returned.

The preview uses one DocumentReader::visit_records pass. For F fields
and R rows, it inspects R × F extents plus two descriptor walks.
The report holds F × sizeof(SchemaFieldGrowth) bytes of array storage
against the reader's operation context until released. max_report_bytes
limits that array. Reader validation scratch is separate. The scan
neither encodes output nor retains a row collection.

## Evidence

- ddm-core `b2b02075a6ecca060defd88bd270bc8f9dde7c7c31abf5c715f780302e30200d`
- ddm-spec FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-capacity.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The first tests/schema_migration.cpp client failed to compile without
the preview API. In batch_fit the independent two-tail input has two
rows and 66 bytes. Fields 1 and 2 grew from 2 to 3 and 4 respectively.
Each overflowed twice. Removing 6 and 8 tail bytes and adding 6 slot
bytes predicted 58 bytes, matching the literal target and actual fit.

In the separate same-core wide_fit control, five hybrid rows added 30
slot bytes and removed 24 tail bytes. Growth by 6 matched the encoded
target. A nine-byte sibling stayed unchanged under a five-byte ceiling.
Tests cover tagged null and empty values, missing defaults, malformed
tail offsets, cancellation, work exhaustion, no growth, unsupported
layout and short policy limits. An exact two-entry report survived
reader destruction with zero output budget. The last owner released
the charge. A report cap one byte smaller failed without a live leak.

On Linux x86-64, GCC 14 syntax checks and Clang 19 object builds
passed for src/schema.cpp and tests/schema_migration.cpp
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
test directly exercises overflow growth previews.
