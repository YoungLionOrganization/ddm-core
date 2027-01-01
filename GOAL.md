# Current goal

## DDM-90 · Bounded multi-range streaming DeltaDDM generation (10.2.8.2)

### Objective

The mode 11 streaming writer currently copies every revised byte between
the first and last difference. Two distant replacements can therefore
produce a patch almost as large as the entire input. Close roadmap
10.2.8.2 for the existing 1.1 physical format by comparing blocks, finding
matching regions again after local shifts and selecting a cheaper set of
ordered edits. Preserve the established prefix/suffix path as a fallback.

Use create_delta_file_streaming in src/storage.cpp and its existing
ddm-inspect delta-create --stream caller. Keep the public signature,
eight-byte length and offset widths, SHA-256 binding, complete input
validation, staged verification and create-only publication. Keep
apply_delta_file, buffered generation, semantic deltas (WD-012), catalogs
(WD-028) and unrelated formats outside scope. Do not add a wire decision.

### Engineering contract

1. Trim common ends and retain a simple replacement candidate even when
   that candidate alone would exceed the byte budget. Read bounded blocks
   of the changed interval. Do not allocate either whole input or buffer
   a potentially file-sized insertion in the planner.
2. Track base and revised positions independently. Find long unchanged
   runs, including runs crossing a comparison block boundary. Support
   bounded forward resynchronization for local insertions and deletions.
   Verify matches with actual bytes. Specify the search, memory and
   candidate limits and how exhaustion affects the chosen patch.
3. Coalesce nearby edits when separating them cannot pay for another
   entry. Compare complete encoded costs including split insertions,
   entry metadata and the fixed header. Prefer the original plan on ties.
   Use checked arithmetic and respect max_fields, max_value_bytes,
   max_file_bytes and operation cancellation, work and I/O budgets.
4. Stream each chosen range from the revised input in bounded pieces with
   ordered non-overlapping offsets in original base coordinates. Remove
   bytes once per range. Preserve valid zero-edit and deletion behavior.
   Never publish a partial file after a planning, I/O or validation error.

### Observable acceptance

- First demonstrate excess patch size on the prior streaming implementation.
  Add C++ tests for two one-byte differences separated by more than 64 KiB.
  Expect two entries, 163 file bytes and exact target reconstruction.
  Verify short gaps collapse to one range and a long gap remains separate.
- Exercise local insertion and deletion with a shifted retained region,
  including edits near a block boundary. Check offsets, insertion bytes,
  result size, base and target identity. Cover identical and dense inputs,
  split payloads, bounded fallback and limits with no abandoned files.
- Test the installed CLI with an independent mode 11 byte-level check.
  Derive expected digests outside Core, parse or compare the actual edit
  directory and verify exact reconstruction. Keep the pinned independent
  single-edit streaming fixture unchanged. Confirm failure without SHA-256,
  rejected wrong bases and fresh-path publication.
- Run targeted regressions and sanitizer checks, strict compiler checks,
  both Release provider configurations, installed consumers, independent
  corpus and local readiness. Record tested revisions, commands, concrete
  byte savings, provider differences and limitations outside this file.

### Delivery and close

Document the observable behavior and tradeoffs, update implementation
status and verify the exact roadmap leaf. Keep adjacent open work visible.
Commit each reviewed increment on a development branch. Compare remote
main and the original assignment before normal fast-forward delivery.
Verify delivery CI. Follow RULES.md for a separate reset, verify the
exact remote file, parent and CI, then complete this Codex goal and stop.
