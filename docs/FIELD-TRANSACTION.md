# DDM-56 · Standard field transaction (5.2.3)

## Replace one existing document

Include ddm/storage.hpp. The following call renames a declared field
and replaces its value in one transaction. The caller supplies bytes
encoded for that field in the original width context.

```cpp
#include <ddm/storage.hpp>
#include <array>

ddm::DocumentResult<ddm::WidthPlanOutcome> update(
    const std::filesystem::path& path, std::span<const std::byte> value) {
    const std::array names{ddm::FieldRename{1, "payload"}};
    const std::array changes{ddm::FieldMutation{1, value}};
    return ddm::commit_standard_fields(path, {{}, names, changes},
                                       ddm::WidthGrowthPolicy::reencode);
}
```

The batch borrows declarations, renames, names and payloads until
return. A missing replacement removes the value. A present zero-length
span stores an empty payload if the type permits it. Existing declarations
retain their order. New declarations append in batch order. The result
contains the applied width plan, including the final file length.
An unchanged action refers to metadata widths. Values can still change.

For updates derived from a previously read file, see
[conditional field transactions](CONDITIONAL-FIELDS.md) for the POSIX
cooperative writer protocol. The following constraints apply to the
original commit_standard_fields entry point.

Only existing regular StandardDDM field roots are accepted. Control
the directory and ancestors, keep the path stable and serialize writers
through the entire operation. A final symlink is rejected. There is no
lock or conflict detection. A replacement changes the directory entry.
Other hard links continue to name the prior file. See the
[publication contract](PUBLICATION.md) for filesystem assumptions.
Atomic visibility does not imply persistence after power loss.

## Failure boundaries

1. src/storage.cpp validates the path and policy and opens a bounded
   FileSource. The operation reads the complete original into memory.
   max_bytes defaults to 64 MiB and bounds each file and the existing
   editor's size checks. ReadLimits::max_file_bytes can reduce the file
   bound. These limits are separate from the aggregate working set.
2. src/width_plan.hpp opens and fully validates the original, resolves
   declarations, renames and replacements and computes widths to a fixed
   point. A rejected plan returns its reason before staging. Unknown
   optional envelopes survive compatible edits. Unsafe widening with
   opaque context stays unsupported.
3. src/writer.cpp encodes the selected plan without planning again.
   Both unchanged and widened paths transfer the allocation lease to
   the transaction. Invalid logical values or disagreement between
   actual and planned size stop before file creation. The input handle,
   original buffer and plan are released before publication.
4. The existing publish_document path creates a same-directory temporary
   file, finishes it, reopens it under the supplied limits and runs
   validate_all. It checks cancellation, output budget and temporary
   identity before replacement. Errors before the move leave the original
   in place. Temporary ownership and live charges unwind on return.

With an OperationContext, source IO, opening the source in memory and
reopening the staged file each consume input budget. Plan and encoder
allocations share the context. The output lease stays live through
staged validation. Temporary storage and output availability are checked
against the plan and enforced again by the publisher. Only the publisher
charges output. A failed move can consume a cumulative reservation.
Restrict live allocations independently of the per-file limit.

## Verification

At core `190e9eae9e10da0fd606420ec08ca7ea63a0711c3fdbcffc23640b98bc3c773e`,
tests/field_transaction.cpp edits the 42-byte vector in
ddm-conformance fixtures/standard-bytes-fields.md at
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.
The expected output changes only the five bytes starting at offset 35.
The operation used exactly 42 output and 42 peak temporary bytes.
A combined declaration, rename, removal and insertion widened LEN to
two bytes for a 256-byte payload. The empty second field survived.
A separate 255-byte edit retained one-byte LEN and an optional envelope.
The test checks rejection when widening would endanger that envelope.

An input budget of 125 bytes admits the first two 42-byte passes but
fails during staged reopen. Peak temporary storage reached 42 bytes.
The original matched byte for byte, the directory contained only the
target, and live allocations and temporary storage returned to zero.
Earlier failures include duplicate and unknown IDs, invalid UTF-8,
invalid policy, cancellation, malformed source, wrong profile and
insufficient file, input, output, live memory and temporary budgets.
This is a native transaction over existing grammar. The ddm-spec
reference revision is
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.

On Linux x86-64, CMake Release with OpenSSL, Deflate, Zstd and mmap
enabled together and disabled together passed 28 CTests and 14 installed
package tests per build, including field-transaction and
installed_field_transaction. The first disabled build exposed an
unresolved mmap wrapper when linking publication. src/window_source.hpp
now compiles out the mapping path in that configuration. The disabled
archive had no unresolved mmap symbol. The focused publication,
file-source and field-transaction tests passed before both full reruns.
The transaction client, storage and writer passed GCC 14 and Clang 19
C++20 checks with -Wall -Wextra -Wconversion -Werror. The disabled
file source also passed those checks. The example compiled. An OpenSSL
build with DDM_ENABLE_SANITIZERS passed the transaction and document
tests with ASan and UBSan.

Using the pinned corpus, tools/run_vectors.py --verify-providers
passed 397 independent cases without skips per build. Each build passed
19 lazy cases, 19 mapped and 19 buffered observations (fallback when
disabled), and 35 large Blob cases each with one and four workers.
These check existing file behavior separately from the transaction tests.
