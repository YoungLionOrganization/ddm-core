# DDM-76 · Match a SchemaDDM block to catalog keys (7.1.9.3)

Call match_schema_layouts when the block is available but its physical
catalog key is unknown. Supply a stable reader and a trusted catalog
directory that remains unchanged during the query.

```cpp
#include <ddm/schema.hpp>

auto candidates(const std::filesystem::path& directory,
                const ddm::DocumentReader& block) {
    return ddm::match_schema_layouts(directory, block, 1024, 64);
}
```

This example permits 1,024 directory entries, 64 canonical candidates
for the logical revision and the default 4 MiB per catalog entry.
All candidates consume the limit, including those eliminated during
comparison. The operation returns a diagnostic or an owned vector of
SchemaLayoutSummary in numeric layout ID and physical revision order.
An empty vector means no match. Multiple keys can describe identical
layouts. The caller must choose among them. Even a single match cannot
establish where a block came from or whether migration is safe.

## Comparison and validation

The source must be SchemaDDM 1.1. The query validates the whole block
before scanning, including records that the caller has never accessed.
A zero-row descriptor also works. The source reader uses its own
validation limits. Catalog reads and comparisons use the supplied
ReadLimits context or inherit the reader context when omitted.

The query applies these equality checks to each validated candidate.

- Logical schema ID and revision determine the catalog scope.
- Physical mode and ID, TYPE, LEN, REF and OFFSET widths must match.
- Fields must agree in order, ID, type, width, flags and default
  presence. Each stored default must agree in both type and bytes.
- Features must agree in order, ID, required bit and payload bytes.
  This conservative local rule avoids assuming that opaque features
  are interchangeable. It adds no requirement to the wire grammar.

Row count and values do not affect the comparison after validation.
The catalog still requires zero-row entries. A damaged entry in scope
fails the entire query even if other keys matched.

src/schema_catalog.cpp shares the [inventory](SCHEMA-INVENTORY.md)
scan, sort and exact validation loop. It compacts matching summaries
in place, retaining capacity proportional to candidate count. It opens
each candidate once and releases the reader before the next open.
In addition to source validation and inventory costs, comparison work
is linear in the fields, features and payload bytes examined. The
context charges payload lengths before byte comparisons. Results own
their summaries independently of the readers and directory.

This API reads existing format 1 entries. Mixed layouts in one document
and persistent policy decisions remain open under WD-027.

## Evidence

- ddm-core `e9f9a8ac7c84a2be64af16f363ba9894e0de230e130dec402da194b583a8e851`
- ddm-spec SCHEMA-CATALOG-1.md and FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-catalog.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The initial tests/schema_migration.cpp client failed to compile without
match_schema_layouts. In independent_catalog the literal container
matched a derived one-row document carrying UINT 42 at logical 23/4
and physical 8/1. A container as source and a derived invalid BOOL
row were rejected.

The same-core reverse_catalog control excluded 13 variants and returned
2/2, 2/10 and 10/1 for the identical descriptor. A later mismatched
entry failed the query while previously returned summaries remained
usable. Controls include short directory, candidate and byte limits,
inherited cancellation, work and live allocation limits and cleanup.
catalog_inventory also distinguished modes 9 and 12.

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
test directly exercises reverse lookup.
