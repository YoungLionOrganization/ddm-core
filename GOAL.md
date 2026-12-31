# Current goal

## DDM-70 · Automatic inline capacity for one SchemaDDM block (7.1.8.1)

The existing mode 9 grow_schema_block requires a caller-supplied width.
A caller moving overflow values back inline has to discover the maximum
payload separately and arrange safe publication. Add a bounded operation
for a selected field in one independently framed SchemaDDM 1.1 block.
This is a native policy under 7.1.8. Preserve the existing wire grammar.

### Implementation and scope

1. Expose an in-memory operation accepting a reader, field ID, maximum
   permitted inline capacity, rewrite budget and optional operation
   context. Infer the required capacity from stored payload lengths over
   all records. The ceiling is a limit, never the requested width. Grow
   exactly to the largest observed length. Do not shrink or gratuitously
   rewrite empty or already fitting blocks. Return a diagnostic instead.
2. Reuse checked capacity migration. Avoid a second per-cell read pass
   for discovery. Keep explicit growth and logical migration compatible.
   Validate the complete source and generated document. Preserve field
   order, identities, schema revision, types, permissions, metadata widths,
   supported feature bytes and row order. Rebase sibling overflow offsets
   without widening sibling fields. Reject unsafe implicit metadata growth.
3. Add a file entry point using the existing snapshot publication contract.
   Use a fresh destination and retain existing inputs and snapshots.
   Support durable publication through the established storage path.
   Check cancellation before publication. Document the existing uncertain
   durability outcome and ownership assumptions. Never publish on input,
   conversion, resource, cancellation or verification failure.
4. Bound discovery, scratch allocations and output with existing budgets.
   Use reader context inheritance and release leases on failure. Reject
   unknown IDs, incompatible layouts, malformed tails, a short capacity
   ceiling and an exhausted operation budget. No implicit catalog edit.

### Acceptance and evidence

- Start from a failing client. Compare a literal independent
  schema-capacity.md input with exact derived inline bytes. Check a
  later longest row, a multi-field block with another overflow region,
  exact and short limits, no-growth cases, invalid descriptors or offsets,
  cancellation, allocation failure and unchanged prior behavior.
- Exercise actual file publication and reopen the result. Confirm old
  readers and unrelated files remain unchanged. Check same-path and
  existing-target refusal and absence of new output after failed work.
- Run strict C++ warnings, targeted sanitizers, provider and mapping
  Release builds on and off, installed package checks and independent
  corpus regressions. Record tested revisions, commands, observed outcomes,
  design limits and the distinction between derived and independent bytes.
- Add the stable 7.1.8.1 child and synchronize architecture references.
  Leave 7.1.8 open for wider policy and migration work. Do not claim
  candidate approval for 7.1.6. WD-009 and WD-027 remain open. Exclude
  new persisted policies, mixed layout grammar and release publication.
- Verify readiness, fast-forward main, check the exact delivery CI and
  compare the remote assignment. Apply RULES.md in an isolated reset,
  verify remote history, bytes and reset CI, complete DDM-70 and stop.
