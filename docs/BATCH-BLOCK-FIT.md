# DDM-72 · Fit several fields in one SchemaDDM block (7.1.8.3)

Use a nonempty selection of distinct field IDs in a standalone 1.1
mode 9 or 12 document. Keep the selection alive for the call.

```cpp
#include <array>
#include <ddm/schema.hpp>

constexpr std::array limits{
    ddm::SchemaCapacityLimit{2, 4}, ddm::SchemaCapacityLimit{1, 3}};

auto fit(const ddm::DocumentReader& reader) {
    return ddm::fit_schema_fields(reader, limits);
}

auto save(const std::filesystem::path& source,
          const std::filesystem::path& fresh) {
    return ddm::fit_schema_fields_file(source, fresh, limits);
}
```

Each selected field grows to the largest stored payload in that column.
The ceiling is inclusive. Missing cells and explicit NULLs contribute
nothing. Dynamic values include their type prefix, even for a tagged
NULL. See [hybrid storage](HYBRID-BLOCK-FIT.md) for default handling.
A missing ID, duplicate ID or empty selection gives invalid_structure.
If even one maximum exceeds its ceiling or fails to exceed the original
capacity, the entire request fails with constraint_violation. Inspect
the diagnostic field_id to locate the offending column.

The reader call returns owned bytes or a diagnostic. The file call
returns an empty optional on success. Use a stable input and a fresh
destination in a trusted directory. Existing readers retain their old
view. Snapshot verification and no-overwrite rules apply. Passing true
for durable requests synchronization where supported. Directory sync
can report durability_uncertain after publication. Windows does not
support durable publication.

## Work and memory

src/schema.cpp resolves K requests against the existing sorted index
of F fields and sorts them by descriptor position. The extra planning
cost is O(K log F + K log K) comparisons and O(K) storage. A single
request uses stack storage. Larger plans reserve checked workspace
against max_bytes and the operation context. Each row advances one
cursor through the plan during conversion, including missing cells.
The encoder runs once after all maxima pass. It preserves descriptor
order and metadata widths and rebuilds the remaining overflow offsets.
A larger row can still exceed the existing framing limits.

The rewrite buffers converted cells for the block. Use reader
checkpoints for large inputs. src/schema_migration.cpp enables them by
default for file fitting. The memory operation inherits the reader
context unless given another one. The single-field APIs share this
path. Explicit growth remains mode 9 only. Automatic policy across
blocks, catalog changes and multi-file transactions remain outside
this operation. WD-009, WD-026 and WD-027 remain open.

## Evidence

- ddm-core `4a36d6ee4198ff4a39c46df975e7244ef102d9a1b8db3f052c38598e21fb4628`
- ddm-spec FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-capacity.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

In tests/schema_migration.cpp the batch_fit client initially failed to
compile without SchemaCapacityLimit. The second independent mode 9
example supplies 66 input bytes. The test derives expected bytes by
replacing each 17-byte row body with a 13-byte body containing two
inline slots. Both request orders match all 58 bytes. The measured
output charge is 58 bytes and a 57-byte budget fails. File checks
cover a malformed offset, selection failures and a destination collision.
Additional controls exercise cancellation, unsupported mode, bounded
work and memory, and scratch release.

wide_fit is a same-core mode 12 control. It compares the complete
result against a separately configured writer, checks logical values
and physical extents, preserves a third overflow and refuses partial
growth when one column already fits.

On Linux x86-64, GCC 14 syntax checks and Clang 19 object builds
passed for src/schema.cpp, src/schema_migration.cpp and
tests/schema_migration.cpp with -std=c++20 -Wall -Wextra -Wconversion
-Werror -Iinclude. GCC checked the example above. The sanitizer build
with DDM_ENABLE_SANITIZERS=ON passed ctest -R '^schema_migration$'
under ASan and UBSan. Both Makefile targets passed with

```sh
make -j4 DDM_TEST_DIR="$(mktemp -d)" test-numeric test-schema-migration \
  CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
```

Repeat the [Release and corpus commands](SCHEMA-BLOCK-FIT.md#evidence)
with the core revision above. With mmap, OpenSSL, Deflate and Zstd
all enabled and again with all disabled, 29 CTests and 15 installed
consumer tests passed per build. Each independent regression report
recorded 397 passes with no failures, errors or untested cases.
The large Blob suite passed 35 cases with one and four workers in
each configuration. Native tests exercise the new operations directly.
