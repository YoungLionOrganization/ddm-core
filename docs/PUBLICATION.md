# DDM-04 · Publishing a complete file and recovering after interruption

This is a local filesystem contract for Core 12.2, dated 2026-12-27.
The [assignment](https://github.com/YoungLionOrganization/ddm-core/blob/07676ed/GOAL.md)
uses the existing [immutable storage rules](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5/IMMUTABLE-STORAGE.md).
It adds no wire feature or recovery record. All changes are in Core.

See [DDM-66 storage recovery](STORAGE-RECOVERY.md) for conditional field
faults and the additional failed writer race after this baseline.

## Choose a publication policy

| Entry point | Destination and validation |
| --- | --- |
| publish_document and publish_durable_document | Replace a name after opening the staged document and running full validation. Concurrent explicit replacements can supersede each other. |
| publish_snapshot and publish_durable_snapshot | Require a fresh name. Concurrent creators can have only one winner while the winning entry remains present. |
| publish_streamed_container and replace_streamed_section | Write the directory then copy bounded payload pieces. Validate the complete container before replacement. Input streams can advance on failure. |
| [publish_field_transaction](FIELD-TRANSACTION-ROLLBACK.md) | Validate ordered root and RECORD edits privately, then publish the final snapshot to a fresh name. |
| create_delta_file_streaming and apply_delta_file | Publish a fresh delta or reconstruction. The latter checks size, digest and document validity before commit. |
| splice_blob_file and splice_blob_chunks_file | Publish a fresh verified snapshot. A retained source continues to describe its original file. |
| restore_block_snapshot | Check the block sequence and final document before fresh publication. Individually stored content blocks are opaque to document validation. |
| [commit_standard_fields_if_unchanged](CONDITIONAL-FIELDS.md) | Compare the complete original under the same POSIX directory lock as MappedEdit. A competing conditional writer or stale baseline returns conflict. |
| MappedEdit::commit | Create-only uses the snapshot path. POSIX explicit and conditional replacements take a cooperative directory lock. Conditional commits compare the captured identity and content under that lock. On conflict the edit remains active. All participating conditional writers must follow the protocol. An unrelated direct replacement can bypass the lock. |

## What the caller controls

Use a stable directory with trusted ancestors, local filesystem semantics
and controlled write permissions. Keep the working directory stable for
relative paths. Resolve application-level root restrictions before passing
a path to Core. Absolute paths and parent symlinks are not confined to an
application root. Core rejects empty and dot basenames, embedded NUL and
any parent traversal component with io_error before staging. Existing
callers using parent traversal must supply an unambiguous path instead.
On Windows, avoid device names and special namespaces. Colons in relative
components and trailing spaces or dots in ordinary names are rejected.

POSIX creates a private same-directory stage with mkostemp on Linux and
mkstemp elsewhere. Group and other access are disabled. Linux sets
close-on-exec at creation. Other POSIX builds set it immediately afterwards,
so coordinate concurrent process creation there. Replacement installs the
new file's permissions. Use link for fresh names and rename for replacement.
An existing final symlink occupies the fresh name. Replacement changes
that entry and leaves the referent intact.

Windows uses CREATE_NEW with a noninheritable handle and the directory's
inherited ACL. Use a private directory. MoveFileExW requests write-through
and permits replacement only for the explicit replacement path. File sharing
can prevent the move. Conditional updates and explicit directory durability
return unsupported_feature. No Windows directory sync guarantee is claimed.

## Stage, validate, commit

In [storage.cpp](../src/storage.cpp) TemporaryFile owns the exclusive
output handle and a second reference to the same file. All writes,
including streamed append and copy operations, use the first handle.
The adapter writes at most 1 MiB per native call without buffering the
whole output. It retries short writes and interrupted POSIX calls.
Flush and close precede validation. The second reference keeps the
identity alive during validation and cleanup. POSIX compares device and
inode using lstat. Windows compares volume and file index while refusing
a substituted reparse point. Check the name again before the move and
before removal of a staging entry. A changed name is left alone.

These checks detect substitutions present at the checks. They cannot
make a pathname check and a later system call indivisible or prevent an
untrusted party from editing file contents. The directory requirement
remains essential. Caller cancellation is cooperative. Temporary storage
leases end with the operation. Cumulative output charges can remain after
a failed commit attempt.

| Observation | Meaning and recovery |
| --- | --- |
| Creation, write, flush, close, validation, budget, cancellation or move failure before visibility | No file installed by this attempt. Correct the cause and retry with valid inputs and a usable context. A partial ordinary write reports progress. A failed streamed transfer reports its operation's offset. |
| Fresh target already occupied | destination_exists. Preserve the existing entry and choose a fresh name if needed. |
| Link succeeded, first stage unlink failed | New snapshot visible. The guard retries removal only for the original identity. Continued cleanup failure can leave an extra name. |
| Durable POSIX directory sync failed after the move | durability_uncertain. The candidate was visible and a mapped edit is consumed. Inspect the live revision before deciding what to do next. Never assume rollback. |
| Publisher died | Reopen the destination and check exact identity and validity. Abandoned .ddm- files are not completion signals. Coordinate quiescence and verify ownership before manual removal. Core does not scan or reclaim unrelated files. |

## Evidence and reproduction

Starting main 9294c36 passed [CI](https://github.com/YoungLionOrganization/ddm-core/actions/runs/51822881640).
The NUL and during-validation substitution probes failed against 07676ed.
The post-link cleanup probe also failed against 7eb37d3. The final tested
code is 5e51fa2eab2444e166f5e5478268b0e96382870c14285075bb74042c7743d226.
The closing commit records the exact delivery and CI revisions.

- [tests/revisions.cpp](../tests/revisions.cpp) checks rejected paths before
  any staging charge, unchanged sentinel bytes, POSIX symlinks, budgets,
  publication collisions, block restore, deltas and BlobDDM splices.
- [tests/document.cpp](../tests/document.cpp) covers public replacement,
  durable result codes and preservation of prior documents.
- [tests/publication.cpp](../tests/publication.cpp) uses Linux linker
  wrappers confined to the test binary. The observed injections include
  creation collision, cancellation, ENOSPC after one byte and after a
  container prefix, short transfers, allocation failure, interrupted write
  and sync, failed flush, close, link, rename, staging unlink, identity
  substitution, mapping fallback and post-commit directory failure.
  The tests check exact bytes, error codes, retry and resource lifetimes.
- [tests/publication_process.cpp](../tests/publication_process.cpp) uses
  process barriers and per-test timeouts. Each writer and reader finishes
  its round before the next starts. The two readers independently compare
  file length and all bytes against the original candidates, then validate
  the document. A retained handle is checked after replacement. A separate
  stale conditional writer must conflict after its peer commits.

Run on Linux from ddm-core with a fresh scratch directory and CMake:

```bash
set -eu
d=$(mktemp -d)
for mode in enabled disabled; do
  flags=(-DDDM_ENABLE_MMAP=OFF)
  if [ "$mode" = enabled ]; then
    flags=(-DDDM_WITH_OPENSSL=ON -DDDM_WITH_ZSTD=ON -DDDM_WITH_DEFLATE=ON)
  fi
  cmake -S . -B "$d/$mode" -DCMAKE_BUILD_TYPE=Release "${flags[@]}"
  cmake --build "$d/$mode" -j4
  ctest --test-dir "$d/$mode" --output-on-failure
  cmake --install "$d/$mode" --prefix "$d/$mode/pkg"
done
"$d/enabled/ddm-test-publication-process" "$d/race" 1000
python3 tools/sync_roadmap_refs.py --check
```

Linux 6.18.64 x86-64, overlayfs, GCC 14.2 Release. Both builds passed
14/14 CTests. The normal process test uses eight rounds. The extended
enabled run printed the following result with no failures.

```text
rounds=1000 replacements=2000 reader_checks=6000 crashes=7 conflicts=2 bytes=262182
```

The two conflicts are the losing creator and a stale conditional writer.
A child stopped immediately after creation, after one byte, before file
sync, after file sync or before rename left the old bytes intact. Stopping
after rename or after successful parent sync exposed the new bytes. The
coordinator checked while stopped, sent SIGKILL, reopened and retried.
It verified the expected private leftover before removing only its own
dead child's stage. SIGKILL and simulated ENOSPC do not test physical
power loss, media caches, network filesystems or controller persistence.

Installed Core was exercised with [ddm-conformance 8821845](https://github.com/YoungLionOrganization/ddm-conformance/tree/8821845).
Use the adapter commands in its docs/DDM-02.md and docs/DDM-03.md with
DDM_LAZY_CASES, DDM_MAPPED_CASES and DDM_BLOB_CASES enabled. Both local
configurations passed 397 cases without skips, 19 lazy observations, 19
mapped observations per requested mode and 35 BlobDDM cases per worker
setting including the sparse run. Core CI retains its audited corpus pin
and adds LZ4 in the enabled provider job. This is implementation evidence,
with no change to profile approval, release readiness or WD-028.
