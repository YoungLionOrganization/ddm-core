# Current goal

## DDM-79 · Retained physical pages for mixed SchemaDDM batches (7.1.9.6)

DDM-78 maps a global row interval to per-file ranges. A caller still
has to arrange reads, coordinate lifetimes and discard partial work
if a later file fails. Add a read-only C++ operation that obtains the
encoded records directly from the verified batch and returns a bounded
page of retained views. Keep existing batch APIs compatible.

### Public contract and implementation

1. Accept a zero-based start, count, segment cap and aggregate encoded
   byte cap. Reuse the range planner and its diagnostics. Reject invalid
   intervals and short caps before materializing record payloads. Never
   accept an externally edited plan as permission to read arbitrary
   file offsets. Empty intervals through the end yield an empty page.
2. Return one ordered segment for every nonempty intersection. Each
   segment contains the full original range metadata and a ByteView
   of exactly the complete records in that range. Preserve original
   ordinals, keys, global and local positions and absolute offsets.
   Never combine repeated paths or include unrelated rows or headers.
3. Read through the batch's existing readers. Do not reopen files,
   scan catalogs, concatenate buffers, re-encode values or perform
   one read per row. Use the reader byte-view contract including its
   per-view limit and retained, materialized and allocation accounting.
   Keep page metadata charged while owned. Preserve the plan's storage
   charge during page construction. Use checked arithmetic and one
   operation context. Bound additional storage by actual segments.
4. Page contents remain usable after batch destruction. A copied view
   keeps its own backing alive after the page is gone. Document borrowed
   span lifetimes. Check cancellation and work during construction.
   On failure release partial views and temporary storage. Return one
   diagnostic and no partial page. Preserve cumulative usage counters.

### Acceptance and delivery

- Start with a failing native client on the independent catalog and
  derived UINT block. Verify the literal byte and identity. Extend
  separate same-core controls to every interval of the mixed six-block
  fixture with checkpoints on and off. Verify byte equality for fixed
  rows, bitmaps, unequal length frames and overflow tails, including
  partial selections, repeated paths and empty boundaries.
- Check short and exact limits, extreme indices, cancellation, late
  resource failure after at least one successful read, retained view
  lifetime and cleanup. Demonstrate one payload transfer per selected
  file intersection under file I/O and no payload copies on cap failure.
- Exercise strict GCC and Clang checks, targeted sanitizers, Makefile
  tests, Release builds, installed consumers and independent regressions
  with mapping and providers on and off. Record commands, revisions,
  outcomes, usage and limitations. Update implementation status and
  synchronize architecture and roadmap. Leave 7.1.9 and WD-027 open.
- Check readiness and deliver by normal fast-forward to main. Verify
  exact CI and accepted assignment before the isolated RULES.md reset.
  Verify remote ancestry, reset bytes and CI before completing DDM-79
  in Codex. No new wire grammar, release or follow-on goal here.
