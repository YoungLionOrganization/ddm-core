# DDM-66 · Storage failure and recovery (5.2.8 and 5.2)

Tested ddm-core `c627226a46d05f9ec014d9484926e54973cee76d4da434dd3f4046ba0ce63b72`
on Linux x86-64. The fault controls are linker wrappers confined to
two Linux test executables. The public API and file format are unchanged.

## Failure boundaries

tests/publication.cpp runs commit_standard_fields_if_unchanged on a
one-field StandardDDM document. The expected replacement changes only
the final 32 payload bytes. Each trial requires the wrapper to fire.

| Injected condition | Observed behavior |
| --- | --- |
| mkostemp returns EACCES | io_error, no stage or target change |
| write accepts one byte then returns ENOSPC | io_error at offset one, private prefix removed |
| write accepts one byte then returns EINTR once | retry from the confirmed prefix, exact complete replacement |
| rename returns EACCES | io_error, original file intact, validated stage removed |

Each operation reserved the encoded length in temporary storage and
released live allocations, stage descriptors and temporary storage on
return. The directory contained only the target. Each failed publication
accepted a retry from the original bytes. After success a stale replay
returned conflict. A FileSource opened before the trial still read the
original bytes. The test simulates disk exhaustion without filling a disk.

## Competing processes

tests/publication_process.cpp stops a child at the rename wrapper
using a socket barrier. The parent reads the old file and gets conflict
from both conditional field and mapped edits. In the successful branch
the child publishes its complete document. In the denial branch the
wrapper returns EACCES. The child must report io_error before exit.
The parent checks the unchanged file and directory, retries its own
distinct value against the original bytes and verifies full validation
and byte equality. The retained reader sees the original in either case.
A final stale mapped commit fails. Each run now checks eight conflicts
including the original creator race and mapped stale writer.

This is the cooperating local POSIX protocol described in
[conditional fields](CONDITIONAL-FIELDS.md). An error returned after
normal unwinding differs from forced termination. The seven existing
process interruption points still check visibility and possible abandoned
private files. Only the isolated test coordinator removes a known dead
child's stage. See [publication](PUBLICATION.md) for recovery limits.
These tests do not simulate power loss or constrain unrelated writers.

## Local permission check

A separate unwrapped client ran as uid 1000. In a private directory
created with mktemp -d, copy block 1 of fixtures/standard-bytes-fields.md
from ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
as a binary file. Its SHA-256 is
`708249b93af05b47883baf802d3b3c93f04368ef9c8a231f5f082198120b97c1`.
The Standard field grammar is in BOOTSTRAP-DRAFT.md at ddm-spec
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.

1. Retain a FileSource and capture all 42 bytes. Set only this private
   directory to mode 0500. Use the conditional field API to replace
   field 1 with bytes 01 02 03 04 05 under WidthGrowthPolicy::reject.
2. Restore mode 0700. The call returned io_error. The sole entry
   contained the exact original bytes.
3. Retry with the same expected bytes. The new file differed only at
   offsets 35 through 39. The retained source still read the original.

## Storage audit

| Requirement | Current implementation and exercised paths |
| --- | --- |
| 5.2.1 | src/stream_io.hpp shared by document.cpp, blob_stream.cpp and storage.cpp. CTest document, blob_stream and revisions |
| 5.2.2.1–4 | [Storage integration](STORAGE-INTEGRATION.md), memory-source, file-source, stream-adapter and storage-integration |
| 5.2.3 | [Field transaction](FIELD-TRANSACTION.md), src/storage.cpp and field-transaction |
| 5.2.4.1–4 | [Growth policy matrix](SEGMENT-PUBLICATION.md), field-transaction and schema_migration |
| 5.2.5.1–3 | [Allocation, relocation and compaction](OVERFLOW-COMPACTION.md), src/overflow_store.cpp and overflow-store |
| 5.2.6 | [Forward transfers](FORWARD-BLOB.md), storage-integration and blob_stream |
| 5.2.7 | [Conditional commits](CONDITIONAL-FIELDS.md), field-transaction and publication_process |
| 5.2.8 | Fault matrix and races above, publication and publication_process |

## Commands and results

GCC 14 checked syntax and Clang 19 compiled both test sources with
C++20 -Wall -Wextra -Wconversion -Werror. In each CMake Release build
run the following from the build directory.

```sh
ctest -R '^publication(_process)?$' --repeat until-fail:30 --output-on-failure
ctest --output-on-failure
```

With OpenSSL, Deflate, Zstd and mmap enabled together and disabled
together, each build passed 60 repeated test executions and all 29
suite tests. After cmake --install, tests/consumer passed 15 tests
per prefix. With OpenSSL and DDM_ENABLE_SANITIZERS, both publication
tests passed under ASan and UBSan. Independent format regression runs
of tools/run_vectors.py --verify-providers passed 397 cases per build
with no skips. Large Blob runs passed 35 cases each with one and four
workers. These format checks are separate from native fault injection.
