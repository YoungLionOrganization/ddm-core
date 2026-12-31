# DDM-57 · Field growth (5.2.4.1)

For an existing StandardDDM field root, choose how much each payload
may grow and whether to widen metadata. Both decisions are explicit.
This example allows a larger payload only within the current widths.

```cpp
#include <ddm/storage.hpp>
#include <array>

ddm::DocumentResult<ddm::WidthPlanOutcome> update_data(
    const std::filesystem::path& path, std::span<const std::byte> data) {
    const std::array changes{ddm::FieldMutation{1, data}};
    return ddm::replace_standard_fields(path, changes,
                                        ddm::ValueGrowthPolicy::value_grow,
                                        ddm::WidthGrowthPolicy::reject);
}
```

Pass at least one unique, present root STRING or BYTES field. Keep the
batch and payloads stable until return. Empty spans write present empty
values. Missing replacements, duplicate or absent IDs and unknown
policies yield invalid_structure. Other target types yield
unsupported_feature. Use [commit_standard_fields](FIELD-TRANSACTION.md)
for insertion, removal and registry changes.

| Value policy | Metadata policy | Result for a valid five-byte BYTES field with one-byte LEN |
| --- | --- | --- |
| strict | either | Up to five bytes. Six or more fail with constraint_violation. |
| value_grow | reject | Up to 255 bytes if other metadata still fits. 256 fails with invalid_width. |
| value_grow | reencode | 256 bytes requires a two-byte LEN. Incompatible opaque features can prevent widening. |

The table assumes sufficient resources. Strict checks encoded byte counts
in source order after request validation. Its error identifies the field
and the offset of its ID. A shorter value has a new exact LEN and no
padding. A later strict edit uses that shorter limit. STRING still requires
valid UTF-8. A successful unchanged action describes metadata widths.
Read total_bytes for the final file size.

## Boundaries

include/ddm/writer.hpp defines the native choice. include/ddm/storage.hpp
and src/storage.cpp expose the operation and reuse the existing bounded
file transaction. src/width_plan.hpp compares replacements while reading
original frames and rejects remaining targets before insertion. The
writer applies the selected plan once. Staging and full reopen precede
atomic replacement. Control the directory and its ancestors, keep the
path stable and serialize writers. Budget the original, output and
temporary storage as described in the [transaction](FIELD-TRANSACTION.md).
Failures before replacement leave the original visible. After replacement,
durability_uncertain indicates that persistence could not be confirmed.

[WD-009](WIRE-DECISIONS-OPEN.md) remains open. The choices are local to
the call. No policy bytes are stored. The existing BOOTSTRAP-DRAFT.md
field grammar and FORMAT-1.1.md version rules apply at ddm-spec
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
Block and schema growth, relocation and segment policies remain separate.

## Evidence

Core `d869313277b16e6dd4d882410cc7116262a84815e484ea152ad8edda48271a51`
uses the 42-byte input from fixtures/standard-bytes-fields.md at
ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.
The independent input establishes the frame boundaries. Policy checks
in tests/field_transaction.cpp are local public API tests.

Shrinking ID 1 from five bytes to one while growing ID 2 from zero to
four kept the file at 42 bytes. Strict rejected ID 2 at offset 40.
VALUE_GROW matched the expected bytes exactly. The next strict edit
produced 38 bytes. When both values grew in reverse request order,
strict reported ID 1 at offset 33. The client also checked 255 and 256
bytes, a two-byte UTF-8 character replacing one byte, invalid UTF-8,
a declared but absent ID, a 41-byte staging budget and cancellation.
Every rejected growth test compared the file and checked for leftovers.

Linux x86-64 verification at the core revision above passed with OpenSSL,
Deflate, Zstd and mmap enabled together and disabled together. CMake
Release and ctest --output-on-failure passed 28 tests per build. After
cmake --install, building tests/consumer against each prefix passed all
14 tests including installed_field_transaction. The same client remains
registered as test-field-transaction in Make. GCC 14 and Clang 19 checked
the client, storage and writer under C++20 with -Wall -Wextra -Wconversion
-Werror. GCC compiled the example. OpenSSL with DDM_ENABLE_SANITIZERS
passed field-transaction and document under ASan and UBSan.

For each configuration, ddm-conformance tools/run_vectors.py with
--verify-providers passed 397 cases with zero skips. lazy_cases.py passed
19 cases. mapped_cases.py checked 19 mapped and 19 buffered observations
with buffered fallback when mmap was disabled. Large Blob tests passed
35 cases at each of one and four workers. These are format regressions.
