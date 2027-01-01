# DDM-74 · Look up the latest physical revision (7.1.9.1)

Use a stable catalog directory under caller control. For logical schema
23 at logical revision 4, request layout 8 and scan up to 1,024 entries.

```cpp
#include <ddm/schema.hpp>

auto latest(const std::filesystem::path& directory, ddm::ReadLimits limits) {
    return ddm::open_latest_schema_layout(directory, {23, 4}, 8, 1024,
                                          4 * 1024 * 1024, limits);
}
```

On success the optional holds a SchemaCatalogMatch with a complete
key and an owning descriptor reader, or is empty if no canonical name
matches. Keep the reader alive while borrowing the descriptor. Retain
the complete key when a later migration must use that exact revision.
A new query can select a different revision after publication.

## Selection and validation

src/schema_catalog.cpp shares the name prefix with exact lookup.
Only immediate entries matching schema-23-4-8-R.ddm are candidates
in the example. R is a positive ASCII decimal integer without leading
zeroes. The parser checks each digit before multiplying and adding,
up to 18446744073709551615. Matching uses native path characters and
is case sensitive. A higher revision of another layout or logical
schema cannot win. The physical ID need not equal a mode number.

The query counts every directory entry, including unrelated names.
The scan takes linear time in the directory names visited and retains
one key plus iterator and path storage. An exact entry bound succeeds.
Encountering another entry gives resource_limit even after seeing a
candidate. The iterator can observe that extra entry to detect excess.
A supplied operation context charges one work unit per processed name
and also covers the selected open. max_bytes limits the selected file
alongside ReadLimits. Descriptor validation has its ordinary costs.

Only the highest matching name is opened. The existing exact reader
checks the container, both children, all key components and the empty
descriptor. A malformed head fails the query even if older entries
are valid. A missing directory, nonregular selected entry, symlink
or disappearing candidate yields io_error. A zero layout ID yields
invalid_structure. Older and unrelated files are never validated by
this query. It neither audits the catalog nor provides isolation from
concurrent directory changes. Keep writers separate during a scan.

This API uses catalog format 1 unchanged. Mixed layouts within one
document and persistent policy decisions remain open under WD-027.

## Evidence

- ddm-core `9bd898887e2cd1aecf9b63e189e682cb4a63a99aa388664519f03628b2b63267`
- ddm-spec SCHEMA-CATALOG-1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-catalog.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The independent_catalog client in tests/schema_migration.cpp first
failed to compile without SchemaCatalogMatch. The literal independent
container resolved to layout 8 revision 1 and mode 5. Copying it to
revision 2 without changing the embedded key yielded integrity_failure.

Derived controls change the eight-byte revision at offset 132 and the
last width byte. Revision 10 beat 2 despite a corrupt older entry.
UINT64_MAX then selected a four-byte descriptor while the prior reader
still exposed width two. Additional controls cover unrelated names,
numeric overflow, short traversal and file budgets, cancellation,
shared work, empty and missing directories, and a directory as the
newest entry. Linux also rejected a symlink head.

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
test directly exercises the new lookup.
