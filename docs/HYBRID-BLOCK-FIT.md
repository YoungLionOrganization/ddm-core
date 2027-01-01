# DDM-71 · Fit a SchemaDDM mode 12 field (7.1.8.2)

Use the [block fitting APIs](SCHEMA-BLOCK-FIT.md) on an independent
SchemaDDM 1.1 hybrid document. The ceiling limits the selected field's
new inline capacity. It does not reserve that many bytes in every row.

```cpp
#include <ddm/schema.hpp>

auto fit_labels(const ddm::DocumentReader& source) {
    return ddm::fit_schema_block(source, 5, 1024);
}

auto save_labels(const std::filesystem::path& source,
                 const std::filesystem::path& destination) {
    return ddm::fit_schema_block_file(source, destination, 5, 1024);
}
```

The memory call returns owned bytes or a diagnostic. The file call
returns an empty optional on success. Supply a stable source and a
fresh destination in a trusted directory. Both calls validate the input
and completed block. The existing snapshot rules apply, including
durability_uncertain after a visible publication if directory sync fails.
Durable publication is unsupported on Windows. No catalog entry changes.

## What counts toward the maximum

| Stored cell | Contribution | Representation after fitting |
| --- | --- | --- |
| Missing | None, even when a default exists | Clear presence and validity, zero slot |
| Explicit NULL | None | Set presence, clear validity, zero slot |
| Present static value | Payload byte count, including zero for an empty value | Both bits set |
| Present dynamic value | TYPE width plus actual payload bytes | Both bits set, discriminator retained even for a tagged NULL |

The largest stored value must exceed the old capacity and fit the
ceiling. Otherwise the call returns constraint_violation. Row count,
logical identity, descriptor order, flags and sibling capacities stay
fixed. The writer rebuilds each row, so sibling overflow offsets can
move. A larger slot can make the document larger even after removing
an overflow tail. Metadata widths remain fixed.

src/schema_migration.cpp prepares descriptors for catalog migration and
hybrid fitting through the same internal helper in src/schema_migration.hpp.
Static defaults borrow the reader. Dynamic defaults get owned buffers
with their type prefix restored. src/schema.cpp deducts the descriptor
tables and those buffers from max_bytes before rewriting the block.
Logical lookup alone cannot distinguish a stored NULL discriminator
from a clear validity bit. For a row with this ambiguity, the conversion
obtains the stored extents once and retains them through the row under
the allocation and work limits. The file API enables checkpoints by
default. Supply a reader with checkpoints to bound repeated lookups
when using the memory API on a large block.

Explicit grow_schema_block remains mode 9 only. Broader 7.1.8 work
and WD-009, WD-026 and WD-027 remain open.

## Evidence

- ddm-core `8d808ebc8eb09ee749193c526f6ca25ef3c2a2411b19bfc3a971160c8897ebd3`
- ddm-spec FORMAT-1.1.md, mode 12, `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-revisions.md, hybrid schema 11 revision 3,
  `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

In tests/schema_migration.cpp, hybrid_fit failed against the assignment
revision. Its 57-byte input matches the independent worksheet. The
58-byte expected result was derived locally. At offset 24 capacity
changes from 1 to 3. The first slot stores 05 CE BB inline. Both record
lengths become 12. The second row gains two zero padding bytes. Field
9 stays missing and resolves to UINT 42. The file and memory outputs
matched the expected bytes. A ceiling of two failed. Reserved flags,
unused bitmap bits, bad offsets and cancellation produced no new file.
A second publication left the existing snapshot intact.

wide_fit is a same-core regression with two-byte TYPE and LEN and
three-byte OFFSET. It checks a five-byte maximum despite an eight-byte
default, an opaque optional feature, a sibling overflow, an absent cell,
an empty string and both NULL encodings. The first implementation lost
the tagged NULL. The corrected result matched the writer bytes and
record_extents reported a two-byte payload for that cell. Short default
storage and short capacity limits failed with no live scratch charges.

On Linux x86-64 GCC 14.2 syntax checks and Clang 19.1.7 object builds
passed for src/schema.cpp, src/schema_migration.cpp and
tests/schema_migration.cpp using -std=c++20 -Wall -Wextra -Wconversion
-Werror -Iinclude. The example compiled with GCC. The build with
DDM_ENABLE_SANITIZERS=ON passed ctest -R '^schema_migration$' under
ASan and UBSan.

Repeat the [Release and installed consumer commands](SCHEMA-BLOCK-FIT.md#evidence)
with mapping, OpenSSL, Zstd and Deflate enabled together and disabled
together. Each configuration passed 29 CTests and 15 installed tests,
including installed_migration. Using the core revision above with
ddm-conformance tools/run_vectors.py --verify-providers yielded 397
passes in each configuration with no errors, failures or skips.
tools/blob_cases.py --large passed 35 cases with one and four workers
per configuration. The corpus checks format regressions. The native
migration tests cover the new fitting behavior.
