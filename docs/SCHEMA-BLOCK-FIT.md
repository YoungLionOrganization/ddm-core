# DDM-70 · Fit one inline capacity to stored values (7.1.8.1)

A mode 9 field can overflow into a separate tail in each row. To bring
those values inline, choose one field and set the largest capacity the
application permits. The reader and file APIs in include/ddm/schema.hpp
use the longest stored payload in that field across the entire block.

```cpp
#include <ddm/schema.hpp>

auto fit_names(const ddm::DocumentReader& block) {
    return ddm::fit_schema_block(block, 1, 1024);
}

auto publish_names(const std::filesystem::path& source,
                   const std::filesystem::path& destination) {
    return ddm::fit_schema_block_file(source, destination, 1, 1024);
}
```

For a two-byte slot containing ABC, these calls choose three bytes.
The ceiling of 1024 does not reserve 1024 bytes per row. An empty block,
a column that already fits, or a required size above the ceiling returns
constraint_violation. An unknown field ID returns invalid_structure.
Use [explicit growth](SCHEMA-GROWTH.md) to reserve additional space.

## Scope and cost

Pass one complete independently framed SchemaDDM 1.1 mode 9 document.
For mode 12 see [hybrid fitting](HYBRID-BLOCK-FIT.md).
Keep its backing data stable. The operation preserves logical schema
identity, field IDs and order, types, overflow permissions and metadata
widths. Existing migration restrictions on features apply. Only the
selected capacity can change. Every row in that block is rewritten,
including padding and tail offsets. Other blocks and catalog entries
are untouched. A short metadata width causes an error. No policy or
layout ID is stored. WD-009 and WD-027 remain open.

In src/schema.cpp, resize_schema_block prepares the descriptor and
rewrite_records validates the source and converts the cells. The running
maximum uses the encoded payload size before slot padding. Discovery
requires one comparison per selected cell, constant additional space
and no separate record scan. The rewrite retains the row and cell
tables and converted values. max_bytes defaults to 64 MiB and bounds
the descriptor and migration workspaces and encoded size. A fitting
output alone does not guarantee that the workspace fits. OperationContext
controls work, allocations and cancellation. The default is the reader's
context. The encoder reopens and validates the completed bytes.

In src/schema_migration.cpp, fit_schema_block_file opens the input with
row checkpoints by default. It holds a lease for the candidate during
snapshot publication. Use a fresh destination in a stable, trusted
directory. Existing targets including the source are refused. An empty
optional means success. For durable publication pass true after the
byte budget and ReadLimits. Windows reports unsupported_feature for
this option. On POSIX, durability_uncertain means the result is visible
but directory synchronization failed. Check the destination before
retrying. The file operation never updates the source in place.

## Evidence

- ddm-core `7f3f29245c5769636723d9fb4313e0281e17447e8f49d0447ce1340a2c2239de`
- ddm-spec FORMAT-1.1.md, mode 9 at `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-capacity.md at `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The initial client failed to compile because fit_schema_block was absent.
In tests/schema_migration.cpp, capacity_growth and fit_files use the
independent first input. The expected output is derived locally. Byte
24 becomes 03 and the frame at 26 becomes 06 00 03 00 41 42 43.
The file and memory results matched all 33 bytes.

A separate Linux client used the second 66-byte input directly from
the worksheet. To repeat, call fit_schema_block_file on that file with
field ID 1 and ceiling 100. Keep its first 30 bytes, change byte 24 to
03 and append the following two derived frames. The result matched all
62 bytes. The second field still overflows at offset zero in each row.

```text
0F 00 03 00 41 42 43 01 04 00 00 00 44 45 46 47
0F 00 03 00 78 79 7A 01 04 00 00 00 31 32 33 34
```

Local controls cover a later five-byte maximum, an embedded zero,
a 257-byte row exceeding one-byte LEN, insufficient workspace and
output limits, cancellation and a malformed flag, offset or padding.
File checks retain an open old reader and compare the source, destination
and neighbor after attempted overwrites. No new output appeared after
pre-publication failures.

GCC 14.2 syntax checks and Clang 19.1.7 object compilation passed with
-std=c++20 -Wall -Wextra -Wconversion -Werror -Iinclude on src/schema.cpp,
src/schema_migration.cpp and tests/schema_migration.cpp. The Linux
DDM_ENABLE_SANITIZERS=ON build passed ctest -R '^schema_migration$'
under ASan and UBSan.

Run the following with separate build directories and prefixes, once
with flag ON and once with OFF.

```sh
cmake -S . -B "$build" -DCMAKE_BUILD_TYPE=Release -DDDM_ENABLE_MMAP="$flag" \
  -DDDM_WITH_ZSTD="$flag" -DDDM_WITH_DEFLATE="$flag" -DDDM_WITH_OPENSSL="$flag"
cmake --build "$build"
ctest --test-dir "$build" --output-on-failure
cmake --install "$build" --prefix "$prefix"
cmake -S tests/consumer -B "$consumer" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix"
cmake --build "$consumer"
ctest --test-dir "$consumer" --output-on-failure
```

Both configurations passed 29 CTests and 15 installed consumer tests,
including installed_migration. Build ddm-conformance/tools/adapter against
each prefix and run tools/run_vectors.py --verify-providers with --cli
pointing to ddm-inspect, --adapter to ddm-conformance-adapter and
--implementation-revision set to the core revision above. Add --openssl
--deflate --zstd for ON. Each report recorded 397 passes, zero failures,
zero errors and zero untested cases. Separate tools/blob_cases.py --large
runs passed 35 cases with one and four workers per configuration.
These checks cover format regressions. The native migration tests
exercise the new operations directly.
