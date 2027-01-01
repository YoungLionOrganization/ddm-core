# Current goal

## DDM-72 · Atomic multi-field capacity fitting (7.1.8.3)

DDM-70 and DDM-71 brought one selected column inline in a mode 9 or 12
block. Applying them repeatedly to a set of columns requires intermediate
documents and repeated validation and conversion. Allow one explicit
selection of field IDs and independent capacity ceilings, with one
checked conversion and one final encoding of the block.

### Public contract and implementation

1. Expose named C++ operations for an existing reader and for a file
   with a fresh destination. Accept a borrowed, nonempty span of field
   selections in arbitrary order. Reject duplicates and unknown IDs
   before publishing. Return a useful field diagnostic for a failed
   selection. Keep the existing single-field, explicit growth, catalog
   and logical migration APIs compatible.
2. Compute the maximum encoded payload for each requested column while
   visiting the rows for the existing rewrite. Every selection requires
   strict growth within its own inclusive ceiling. If one field already
   fits, is missing throughout, or exceeds its ceiling, reject the batch
   without applying a subset. Defer encoding until all checks succeed.
   Do not call the single-column encoder repeatedly or create intermediate
   snapshots. Preserve deterministic output regardless of selection order.
3. Keep mode, schema identity, revision, field order, flags, unselected
   capacities, metadata widths and supported optional features. Rebase
   sibling overflow tails. Preserve mode 12 defaults, missing, explicit
   and tagged NULLs and empty values. Count dynamic type prefixes in the
   maximum but never use an absent cell's default for sizing.
4. Bound planning memory and work. Use checked arithmetic, avoid a scan
   of every selection per cell, honor cancellation, inherit the reader
   context by default and release scratch on success and failure. Use
   existing verified fresh snapshot publication including durable mode.
   Keep the source and prior readers usable. Do not widen metadata.

### Verification and delivery

- Begin with a failing client on the independent two-overflow example
  in schema-capacity.md. Compare complete derived output bytes and both
  selection orders. Demonstrate a single output charge, exact and short
  ceilings, duplicate and absent IDs, invalid source and scope, budget
  failure, cancellation, and retained scratch cleanup.
- Exercise hybrid multi-column fitting with different maxima and an
  unselected overflow, checking physical states and logical reads.
  Exercise file success, no-overwrite and failed-batch isolation.
  Separate independent fixtures from same-core controls.
- Check strict GCC and Clang compilation, targeted ASan and UBSan,
  Release builds with providers and mapping enabled and disabled,
  installed consumers, Makefile integration and independent regressions.
  Document revisions, commands, outcomes, costs, usage and limitations.
- Add and synchronize roadmap and architecture leaf 7.1.8.3. Leave the
  wider 7.1.8 policy work open. Keep WD-009, WD-026 and WD-027 intact.
  No new grammar, multi-file commit protocol, catalog mutation or release.
- Run readiness and deliver by normal fast-forward to main. Verify exact
  CI and compare the remote assignment. Apply the isolated RULES.md
  reset and verify its history, bytes and CI before closing DDM-72 in
  Codex and stopping.
