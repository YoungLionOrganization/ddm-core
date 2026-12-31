# DDM-58 · Physical capacity growth (5.2.4.2)

Choose BLOCK_GROW to reorganize existing rows in one independent
SchemaDDM 1.1 mode 9 document. Choose SCHEMA_GROW when future writes
need a different physical descriptor under the same logical schema.
These are native operations. [WD-009](WIRE-DECISIONS-OPEN.md) remains
open for persisted policy selection.

## One block

```cpp
#include <ddm/schema.hpp>

ddm::DocumentResult<std::vector<std::byte>> inline_three(
    const ddm::DocumentReader& block) {
    return ddm::grow_schema_block(block, 1, 3);
}
```

The second argument is a field ID. The third is the desired total inline
capacity in bytes. Growth requires a strictly larger capacity. An unknown
ID fails with invalid_structure. A smaller or equal capacity fails with
constraint_violation. A snapshot chunk or a slice of a record stream
does not provide an independent descriptor. Pass the whole framed block.

src/schema.cpp rebuilds the descriptor in declaration order and reuses
the checked record conversion and mode 9 encoder. Only the selected
capacity changes. Logical ID and revision, metadata widths, overflow
permissions and supported optional features survive. Record boundaries,
padding and tail offsets can all change. An oversized LEN fails without
implicit metadata widening. Ordinary migrate_schema_records continues
to require a newer logical revision.

The reader and backing storage must remain stable during the call.
The returned bytes belong to the caller. The original remains readable.
This is a full rewrite of the chosen block. Budget for the field table,
row and cell tables, retained payloads and encoded output. The default
max_bytes is 64 MiB. The field table consumes part of that allowance.
Resource limits can reject a block whose final bytes alone would fit.
Pass an OperationContext for work, cancellation and allocation limits.
By default the operation uses the reader's context.

## One catalog revision

```cpp
ddm::DocumentResult<ddm::SchemaCatalogKey> next_layout(
    const std::filesystem::path& directory, ddm::SchemaCatalogKey key) {
    return ddm::grow_schema_layout(directory, key, 1, 3);
}
```

src/schema_migration.cpp opens the exact zero-row entry through
open_schema_layout, grows the descriptor and calls publish_schema_layout
with the next physical revision. The logical key and layout ID stay
fixed. Keep the catalog directory and ancestors stable, serialize writers
and use a trusted directory. The default bound is 4 MiB. The operation
does not scan for a free key, retarget readers or copy existing rows.
A missing source fails with invalid_structure. Revision exhaustion fails
with constraint_violation. A collision returns destination_exists.
Publication inherits the [snapshot guarantees](PUBLICATION.md).
If durability is uncertain, inspect the next key before retrying.

## Evidence

Tested core `a15bb8bb50b85f995d024b2eecc4d7773e7fa7c89942131bb9120fdff1a59810`.
The mode 9 grammar in FORMAT-1.1.md and physical key rules in
SCHEMA-CATALOG-1.md come from ddm-spec
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
The independent input in fixtures/schema-capacity.md and the catalog
example in fixtures/schema-catalog.md come from ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.

tests/schema_migration.cpp checks native policy behavior locally. The
35-byte input with ABC in overflow became exactly 33 bytes at capacity
three. In a two-field example the second tail offset moved from three
to zero and its binary payload survived. A separate two-row rewrite
retained both strings. The catalog test reopened layout 58 revisions
one and two with capacities two and three after a conflicting request
for four. The original record still read ABC. Rejections covered
malformed overflow, wrong mode, missing ID, shrink, equal capacity,
one-byte length overflow, allocation and size limits, cancellation,
missing catalog entry, exhausted revision and a logical migration with
an unchanged revision.

On Linux x86-64 the client, src/schema.cpp and src/schema_migration.cpp
passed GCC 14 and Clang 19 C++20 checks with -Wall -Wextra -Wconversion
-Werror. GCC checked the examples together. With OpenSSL and
DDM_ENABLE_SANITIZERS, document and schema_migration passed ASan and
UBSan. CMake Release with OpenSSL, Deflate, Zstd and mmap enabled
together and disabled together passed all 28 tests per build via
ctest --output-on-failure. After cmake --install, tests/consumer passed
14 tests against each prefix, including installed_migration.

Separate format regressions used the pinned corpus. Per configuration,
tools/run_vectors.py --verify-providers passed 397 cases with no skips,
lazy_cases.py passed 19 cases and mapped_cases.py recorded 19 mapped and
19 buffered observations with fallback in the disabled build. Large Blob
runs passed 35 cases with one worker and again with four workers.
