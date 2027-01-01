# DDM-80 · Scan stored fields across SchemaDDM files (7.1.9.7)

Use SchemaBatch::visit_records to inspect each verified block once.
The following example finds the first row where a declared field is
stored as missing. A layout without the requested declaration is skipped.

```cpp
#include <ddm/schema.hpp>

ddm::DocumentResult<std::optional<std::uint64_t>>
first_missing(const ddm::SchemaBatch& batch, std::uint64_t id) {
    std::optional<std::uint64_t> found;
    auto error = batch.visit_records([&](std::uint64_t global,
                                         const ddm::SchemaBatchRow& row,
                                         std::span<const ddm::RecordFieldExtent> fields) {
        const auto layout = row.reader.schema_layout();
        for (std::size_t i = 0; i < fields.size(); ++i) {
            if (layout->fields[i].id == id && fields[i].storage == ddm::RecordStorage::missing) {
                found = global;
                return false;
            }
        }
        return true;
    });
    if (error) return *error;
    return found;
}
```

Global and local ordinals start at zero. Each row identifies the original
block_index and exact catalog key. Empty blocks keep their positions.
Repeated files contribute rows each time. Descriptor order can vary
between blocks. Use the current reader's layout to match field IDs.
Missing fields stay missing even when a default exists. Explicit null
and zero-length payload are separate states. Only payload extents have
meaningful absolute file offsets and lengths, including any dynamic tag.

## Ownership and errors

Keep the batch and callback stable during traversal and the source files
unchanged while readers exist. The row reference and extent span expire
on callback return. Copy SchemaBatchRow and individual extent values
to use row.reader.byte_view later, subject to reader limits. For retained
whole records use [read_page](SCHEMA-BATCH-PAGES.md).

An empty visitor yields invalid_structure even with zero rows. False
ends the entire scan successfully. Cancellation is checked before and
after user code, so cancellation during a final false return still
yields cancelled. Application exceptions are saved and rethrown after
the reader and batch error boundaries unwind. Reader diagnostics stop
the scan. Earlier callback effects remain visible in all cases.

In src/schema_catalog.cpp the batch charges one work unit per input,
including empty blocks. Each nonempty reader runs its existing validated
scan in src/document.cpp with the same operation context. Verified
cumulative row ends bound the addition of each local ordinal. The batch
keeps constant traversal state. The reader reuses one extent array sized
to that block's descriptor in addition to its validation scratch.
Caller-retained copies and work done by the visitor are separate.
No file or catalog is reopened. WD-027 still covers mixing within a file.

## Evidence

- ddm-core `88d084ff364682c18d0bfe277c9af742c084c8ee4dce09bf8d3069966c4d3cce`
- ddm-core `00ee574aecfa891fd1fe1b0cb2ae228d4be2c7969d8a7422dc275c675e4a09da`
- ddm-core `dd5c6954fb40dbb29321a9d709bd770d0d7c9edf498c31818628e47b8d08f007`
- ddm-spec SCHEMA-CATALOG-1.md and FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-catalog.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The first tests/schema_migration.cpp client failed to compile because
SchemaBatch lacked visit_records. The independent_catalog test now
observes one row under layout 8 revision 1 and reads UINT 42 at offset
25 from the block derived from the independent descriptor.

The separate same-core mixed_batch control compares every extent and
the ordered file offset and length trace to three direct reader scans
with checkpoint intervals zero and one. Four rows came from inputs
1, 3, 3 and 4 of six. The reversed descriptor exposed missing field 4
and the overflow payload occupied four bytes at offset 58. A separate
nullable block distinguished explicit null from empty bytes. Tests
cover all four stop positions, empty batches, invalid callbacks, a
thrown application exception, cancellation and work exhaustion before
and during traversal. Live allocation returned to baseline on early
stop, exception, late work failure and final cancellation.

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
test directly exercises streaming batch visits.
