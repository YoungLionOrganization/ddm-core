# Current goal

## DDM-78 · Bounded physical range planning for mixed batches (7.1.9.5)

DDM-77 can locate a single global row in a verified batch of separate
SchemaDDM files. Reading a page or exporting a subset still requires
callers to identify block transitions, skip empty files and compute
physical boundaries. Add a read-only C++ plan for a contiguous global
row interval. Keep the existing file format and exact catalog binding.

### Observable contract

1. Add a named SchemaBatch operation accepting a zero-based global
   start, row count, maximum output segments and maximum aggregate
   physical record bytes. Return owned metadata or a diagnostic.
   Use half-open intervals. A zero count is valid anywhere through
   the batch end, including an all-empty batch. Reject past-end starts,
   nonempty requests at the end and counts beyond the remaining rows.
   Check bounds before addition, including UINT64_MAX inputs.
2. Emit one segment per intersected nonempty block in original order.
   Include the original block ordinal, complete physical key, global
   first row, local first row, row count, absolute file offset and byte
   length. Do not coalesce repeated files or keys. The ordered segments
   cover the requested rows exactly once. Do not include header bytes
   or unrelated rows. Include length prefixes, bitmaps and overflow
   tails belonging to the selected records.
3. Reuse the cumulative row index, binary search and the existing
   record_boundary implementation. Avoid a lookup per row, payload
   decoding, file reopening, catalog rescans or a staging file.
   Support both fixed stride and length-delimited blocks with and
   without checkpoints. Leave locate and field access compatible.
4. Bound output storage by the actual number of segments and the
   caller limit. Account for allocation and traversal work, including
   skipped empty blocks, with the batch context. Honor cancellation.
   Reject short segment or aggregate byte budgets without exposing
   a partial result. Accept equality. Release temporary charges on
   every exit. Document file stability, cost and metadata lifetime.

### Verification and delivery

- Start with a failing client on the independent catalog and derived
  UINT block. Check exact absolute offset, length, identity and selected
  bytes. Use separate same-core controls for all valid intervals of a
  mixed batch, comparing each range to literal or independently derived
  bytes. Include leading, middle and trailing empty blocks, repeated
  bindings, unequal frames, an overflow, partial selections, exact and
  short budgets, invalid ranges, cancellation and context exhaustion.
- Run strict GCC and Clang checks, targeted ASan and UBSan, Makefile
  integration, Release CTests, installed consumers and independent
  regressions with mapping and providers on and off. Record pinned
  revisions, commands, outcomes and limitations. Synchronize architecture,
  implementation status and roadmap. Keep 7.1.9 and WD-027 open.
- Check readiness. Deliver by normal fast-forward to main. Verify
  exact CI and accepted assignment before the isolated RULES.md reset.
  Check remote reset history, bytes and CI before completing DDM-78
  in Codex. No release, new grammar or further assignment in this run.
