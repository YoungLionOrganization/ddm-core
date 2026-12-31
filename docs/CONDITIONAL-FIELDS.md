# DDM-65 · Conditional Standard field transactions (5.2.7)

Use this entry point when a field update depends on a previously read
StandardDDM file. Capture the **entire encoded document** from one stable
reader and derive the change from those bytes. A value read from one
field alone cannot guard other fields, the registry or metadata widths.

```cpp
#include <ddm/storage.hpp>
#include <array>

ddm::DocumentResult<ddm::WidthPlanOutcome> update_data(
    const std::filesystem::path& file, std::span<const std::byte> snapshot,
    std::span<const std::byte> data) {
    const std::array changes{ddm::FieldMutation{1, data}};
    return ddm::commit_standard_fields_if_unchanged(
        file, snapshot, {{}, {}, changes}, ddm::WidthGrowthPolicy::reject);
}
```

Keep the snapshot and edit buffers alive and unchanged through return.
On conflict, reopen the current file and recompute the edit. Bound
retries at the application level. Passing a fresh baseline with a value
calculated from the old one can still lose an update.

## Transaction boundaries

- Use a local filesystem with reliable directory flock and same-directory
  atomic rename. Control the directory and its ancestors. Keep paths and
  the working directory stable. Do not modify published files in place.
  Windows returns unsupported_feature for this conditional operation.
- On POSIX, src/directory_lock.hpp takes a nonblocking exclusive lock
  on the parent directory. The lock covers the current file check,
  bounded read, comparison, width plan, private staging, validation and
  rename in src/storage.cpp. Stack unwinding closes the descriptor.
  No lock file remains. Unrelated names in the same directory can
  contend. A busy lock returns conflict without reading the target.
- All writers deriving updates from prior snapshots must participate.
  MappedEdit conditional commits share the lock and compare both file
  identity and content. Field commits compare length and every byte.
  Replacing a file with identical bytes or changing it back between
  observations satisfies the field comparison. Empty expectations
  still require an exact match. Missing targets and final symlinks
  return io_error. Limits can prevent comparison.
- Use [commit_standard_fields](FIELD-TRANSACTION.md) or
  replace_standard_fields under external serialization. Those APIs and
  direct publication bypass this lock. Explicit mapped replacement takes
  the lock but intentionally supersedes prior content. Keep such writers
  outside the conditional protocol or coordinate them separately.
- A successful rename publishes the whole replacement. Existing open
  handles retain the old snapshot. Reopening by name can select a
  different version. Readers must use one handle for a consistent view.
  This operation makes no power-loss durability promise. See
  [publication](PUBLICATION.md) for filesystem and recovery assumptions.

## Costs and errors

The caller retains the expected bytes. The operation uses the existing
field transaction's bounded original buffer for comparison. It allocates
no second baseline. A length mismatch returns conflict before reading
the payload. Equal lengths charge the operation context one work unit per
original byte before comparison, even on early mismatch. Existing input,
live allocation, output and temporary storage limits still apply. A
failed comparison skips planning and staging. An invalid edit, exhausted
budget or failed validation leaves the current file intact.

## Verification

Core `46a195e000f92c15eddd65824dbb4f8613a2e9fd0e9e2bfb411bd680a0f1f455`
uses the field grammar in ddm-spec BOOTSTRAP-DRAFT.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
tests/field_transaction.cpp starts with the 42-byte independent vector
in ddm-conformance fixtures/standard-bytes-fields.md block 1 at
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.
It checks complete replacement, retained reads, stale content of equal
and different lengths, an empty expectation, an unknown field, cancellation
and input, work, live allocation, staging and output limits. It verifies
progress after errors. Windows checks unsupported_feature and the
unchanged original instead of exercising POSIX locking.

On Linux x86-64 tests/publication_process.cpp uses a socket barrier
in the test executable's rename wrapper. The child pauses with a staged
262182-byte document. The parent sees the complete old file. Its competing
field change and conditional mapped commit both return conflict before
the child proceeds. After rename the mapped edit remains stale and the
parent verifies the complete winning bytes. The original publication
races and seven interruption points run alongside these checks.
`ctest -R publication_process --repeat until-fail:50 --output-on-failure`
passed all 50 trials with mapping enabled. These observations cover
cooperating local processes. They do not establish network filesystem
semantics or protection against external writers.

The focused Make command was `make test-field-transaction`. GCC 14
checked syntax and Clang 19 compiled objects for src/storage.cpp,
src/mapped_edit.cpp and both test clients with C++20, -Wall -Wextra
-Wconversion -Werror. GCC checked the example. With OpenSSL and
DDM_ENABLE_SANITIZERS, field-transaction and publication_process
passed under ASan and UBSan.

CMake Release with OpenSSL, Zstd, Deflate and mmap enabled together
and disabled together passed all 29 tests per build via
`ctest --output-on-failure`. After `cmake --install`, tests/consumer
passed 15 tests per prefix, including installed_field_transaction.
For format regression coverage the pinned corpus passed 397 cases per
configuration with no skips via tools/run_vectors.py --verify-providers.
Each configuration also passed 19 lazy cases and 35 large Blob cases
each with one and four workers. The mapped and buffered runs recorded
19 observations each, with buffered fallback when mapping was disabled.
