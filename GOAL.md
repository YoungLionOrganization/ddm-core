# Current goal

## DDM-68 · Bounded nested StandardDDM list access (6.2.6)

Standard lists already support materialized ordinal access and registered
records. A caller extracting a small scalar through a large record must
currently load the entire item before descending. Build on the verified
field traversal from DDM-67 and the existing list frame locators. Provide
a read-only operation for supported standalone Standard list modes 0–4.

### Observable contract

1. Add a public DocumentReader API taking a logical list ordinal, nested
   path and borrowed binary output. Return scalar type and byte length,
   absence or DocumentError. Distinguish absent positions, NULL and empty
   values. Report the failing ordinal. Reject incompatible root kinds and
   unsupported layouts before interpreting their bytes as list frames.
2. Resolve heterogeneous tags and homogeneous descriptors in context.
   Reuse checkpointed variable frames, checked strides, adaptive blocks
   and nullable offset tables. Preserve current at(), visit and writer
   behavior. Keep metadata widths independent. Never repeat a static
   RECORD field type. Use only the owning document's registry.
3. Traverse nested RECORD, LIST, TUPLE, MAP, SET and UNION values under
   the current streaming subset. Resolve DYNAMIC in declared fields,
   including a UNION branch. Reject unknown or repeated tags and child
   extents outside their parent. Verify all supported siblings inside
   the selected item, even on a missing nested path. Do not claim full
   validation of unrelated ordinals. Output is provisional until success.
4. Enforce depth, work, validation bytes and nodes, identity retention,
   output, allocation and cancellation limits. Stream payload chunks
   without materializing a complete large item. Reuse the existing
   scalar and typed collection rules. Keep offsets and ownership explicit.

### Acceptance and evidence

- Start with a failing client. Use the independent list-registry.md
  fixture and exact writer comparison. Exercise all five layouts, static
  and dynamic nested declarations, mixed path components, empty and
  missing positions, validity NULL, a later malformed sibling, bad
  extents, unsupported roots and a failed sink.
- Verify a multi-megabyte item with a small chunk limit and bounded
  operation charges. Check exact and short limits and retained resource
  cleanup. Exercise checkpoint and non-checkpoint readers. Distinguish
  same-core writer tests from independent fixture evidence.
- Run strict compiler checks, targeted sanitizers, Release provider and
  mapping builds on and off, installed consumers and independent format
  regressions. Pin source revisions, commands and outcomes. Document
  usage, selective validation and limits.
- Verify 6.2.6 before closing it. Leave 6.2.7 and the parent open. Mode 5
  schema rows, mixed roots, PackedDDM, new wire decisions and release
  publication are outside this assignment. Preserve WD-026.
- Synchronize architecture links, run readiness, fast-forward main and
  verify exact CI. Compare the remote assignment before the isolated
  RULES.md reset. Verify reset bytes, history and CI. Complete DDM-68
  in Codex and stop.
