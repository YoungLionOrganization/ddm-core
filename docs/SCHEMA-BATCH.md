# DDM-77 · Read separate SchemaDDM blocks as one batch (7.1.9.4)

SchemaBatch accepts an ordered list of paths and exact physical keys.
A row number addresses the concatenation of their records without
copying the records into a new document. All keys must name one logical
schema ID and revision. The caller supplies every path and association.

```cpp
#include <array>
#include <ddm/schema.hpp>

auto open_blocks(const std::filesystem::path& catalog,
                 const std::filesystem::path& first,
                 const std::filesystem::path& second) {
    const std::array files{
        ddm::SchemaBatchFile{first, {{41, 2}, 7, 1}},
        ddm::SchemaBatchFile{second, {{41, 2}, 7, 2}}};
    return ddm::SchemaBatch::open(catalog, files, {2, 64 * 1024 * 1024, 100000});
}

auto lookup(const ddm::SchemaBatch& batch, std::uint64_t index) {
    return batch.locate(index);
}
```

The example allows two blocks, 64 MiB of source files in total and
100,000 rows. The default catalog limit is 4 MiB per entry. Inspect
the DocumentResult before moving out the batch. A successful locate
returns an optional SchemaBatchRow. An empty optional means the index
is outside the batch. Otherwise block_index and local_row are zero
based, key identifies the supplied binding and reader retains the
source. Call record_field(id) for the stored value or
resolved_record_field(id) for default resolution. An absent field
is represented inside the field result, separately from row lookup.
Field errors refer to the local document. Use the block index to
associate them with an input path.

## Validation and lifetime

src/schema_catalog.cpp opens each exact catalog entry and validates
the entire corresponding SchemaDDM 1.1 file. It checks logical identity
and [physical equality](SCHEMA-REVERSE-LOOKUP.md), including defaults
and features. No lookup selects a different revision. An empty file
list or zero physical component gives invalid_structure. Mixed logical
keys and absent entries give constraint_violation. A valid file with
a different descriptor gives integrity_failure. Validation and I/O
errors propagate. No partially opened batch is returned.

Use a trusted directory and keep inputs stable during open. Keep all
source files unchanged while any batch, row or reader copy uses them.
A row retains its own reader after the batch is destroyed. No catalog
reader is needed after opening. This API provides no transaction or
isolation across files. Matching keys and descriptors cannot establish
cross-layout business rules, convert values or guarantee that every
field is available in every block. WD-027 and mixed records inside
one document remain open.

## Cost and limits

Opening B blocks costs B exact lookups plus source validation and
descriptor comparison. Repeated inputs count again. The batch retains
B readers and an O(B) cumulative index. Budget for file handles and
reader metadata as well as source bytes. ReadLimits applies to each
open. Supply a shared operation context for cumulative work, live
allocation and cancellation. The index lease lives with the batch.

The index stores exclusive ends. Binary search selects the first end
greater than the requested row, skipping repeated ends for empty
blocks in O(log B) comparisons. Reading a field then uses the selected
reader's ordinary scan cost. Configure list_checkpoint_interval when
repeated random access requires checkpoints.

## Evidence

- ddm-core `14b330d7a52e51fa249ccff55e18a7336d925df393439a9789431f74fdc162a9`
- ddm-spec SCHEMA-CATALOG-1.md and FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-catalog.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The tests/schema_migration.cpp client initially failed to compile
without SchemaBatchFile. independent_catalog bound the literal catalog
entry to a derived mode 5 file and read UINT 42. A later invalid BOOL
payload failed the whole batch.

The separate mixed_batch same-core control used mode 5 and 12 blocks
with row counts 0, 1, 0, 2, 1, 0. Global rows 0 through 3 mapped to
block/local pairs 1/0, 3/0, 3/1 and 4/0. Tests cover reversed fields,
default resolution, all-empty inputs, row retention, exact and short
limits, invalid keys, descriptor mismatch, cancellation and cleanup.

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
test directly exercises mixed batches.
