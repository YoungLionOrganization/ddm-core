# DDM-75 · Verified physical layout inventory (7.1.9.2)

Use list_schema_layouts to discover all physical layouts and revisions
for an exact logical schema revision in a stable directory under caller
control. The following query accepts up to 1,024 directory entries,
64 matching layouts including historical revisions, and 4 MiB per file.

```cpp
#include <ddm/schema.hpp>

auto inventory(const std::filesystem::path& directory, ddm::ReadLimits limits) {
    return ddm::list_schema_layouts(directory, {23, 4}, 1024, 64,
                                    4 * 1024 * 1024, limits);
}
```

A successful vector contains one SchemaLayoutSummary per canonical
match. Each summary owns a complete key, the descriptor mode and its
field count. Results sort by numeric layout ID then numeric layout
revision. Use open_schema_layout with a returned key to obtain a reader.
The summaries remain usable after the files change. A later open reads
the catalog again.

## Which query to use

| Need | Operation | Entries validated |
| --- | --- | --- |
| One known revision | open_schema_layout | Exact key |
| Newest revision of a known layout | [open_latest_schema_layout](LATEST-SCHEMA-LAYOUT.md) | Highest matching revision |
| Discover layouts and verify their history | list_schema_layouts | Every matching physical revision |

src/schema_catalog.cpp shares the directory scan and name parser between
the last two operations. Only immediate names with the exact logical
prefix, two canonical positive decimal components and the .ddm suffix
qualify. The scan counts unrelated entries against max_entries. It
ignores malformed names and never traverses subdirectories. An empty
result means no matching name. A missing directory gives io_error.

After sorting, the inventory opens each entry through the exact reader,
checks the embedded key and descriptor and releases the reader before
opening the next file. A corrupt older revision, symlink, nonregular
entry or disappearing candidate fails the whole query. No partial list
escapes. The scan provides no isolation from concurrent changes.
Keep writers separate and use a trusted directory throughout.

For N entries and M matches, traversal examines N names, sorting uses
O(M log M) comparisons and verification opens M files. Summary storage
grows geometrically with M. Both buffers count during reallocation.
No summary buffer is reserved for an empty inventory. Use max_matches
to limit the returned count and ReadLimits to bound individual reads.
Supply an operation context for cumulative work, live allocation and
cancellation across traversal, sorting and validation. The operation
releases its accounting leases on return. The caller owns the result.

This query uses catalog format 1. Mixed layouts within a document
and persistent schema policy remain open under WD-027.

## Evidence

- ddm-core `f52415bab1f9b897986259ebd328cbe4b1cdb762fdf631a7f82e776a5cd1ce65`
- ddm-spec SCHEMA-CATALOG-1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-catalog.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

In tests/schema_migration.cpp the initial client failed to compile
without SchemaLayoutSummary. independent_catalog read the literal
independent entry for logical 23/4 as layout 8 revision 1, mode 5,
one field.

The separate catalog_inventory control used the core writer to publish
modes 5 and 12. A scan of 13 names returned four entries, ordered
2/2, 2/10, 10/1 and UINT64_MAX/UINT64_MAX. Nine unrelated or invalid
names consumed scan capacity without adding matches. Replacing the
2/2 contents with 10/1 caused integrity_failure while latest lookup
still returned 2/10. Tests also cover retained summaries, nonregular
entries, empty and missing directories, cancellation, short file,
entry and match limits, and scratch release under work and memory limits.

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
test directly exercises inventory behavior.
