# Current goal

## DDM-71 · Hybrid block capacity fitting (7.1.8.2)

DDM-70 introduced automatic inline growth for a single mode 9 column.
SchemaDDM 1.1 mode 12 already supports capacity slots and overflow but
also encodes presence, validity, defaults and dynamic fields. Extend
fit_schema_block and fit_schema_block_file to handle this existing layout
without changing the wire grammar. Limit changes to ddm-core.

### Required contract

1. Accept one independently framed hybrid block. Validate the entire
   source. Fit one selected field to the largest stored present payload
   over all rows, counting an embedded dynamic discriminator at the
   document's TYPE width. Exclude missing cells, bitmap NULLs and
   descriptor defaults from the maximum. Never shrink. Reject a ceiling
   below the required size, unknown field, empty or already fitting
   column and unsupported layouts with a diagnostic.
2. Preserve schema ID and revision, mode, descriptor order, metadata
   widths, optional, nullable, default and overflow flags, supported
   features, physical presence and validity, and logical values. Default
   lookup must still work after conversion. Reconstruct dynamic defaults
   at their original width. Do not turn a stored missing cell into a
   resolved value. Preserve empty values and distinguish a tagged NULL
   from an explicit validity-bit NULL wherever admitted by the reader.
3. Share the checked descriptor and migration machinery. Keep mode 9,
   explicit growth and logical migration compatible. Rebase row-local
   overflow offsets without changing sibling capacities. Only publish
   a fully validated candidate to a fresh destination. Retain the old
   reader and preserve prior files on failure. Keep the existing durable
   publication contract and its uncertain outcome.
4. Bound scratch and candidate sizes, dynamic default storage, work and
   cancellation through the existing limits. Reject unsafe metadata
   widening. Do not add persisted policies, layout IDs, implicit catalog
   operations or new decisions for WD-009, WD-026 or WD-027.

### Acceptance and evidence

- First reproduce the unsupported mode with a failing client. Use the
  independent schema-revisions.md hybrid input. Check exact locally
  derived output bytes including bitmaps, zero padding, dynamic type and
  missing/default behavior. Distinguish independent inputs from generated
  tests. Exercise multi-byte metadata and dynamic defaults, absent and
  null states, empty and populated payloads and a sibling overflow.
- Cover malformed descriptor or bitmap, short ceiling, no growth, resource
  failure, cancellation, file reopen and overwrite refusal. Check source
  immutability and live charge cleanup. Retain mode 9 regression coverage.
- Run strict C++ compiler checks, targeted ASan and UBSan, Release builds
  with mapping and providers enabled and disabled, installed consumers
  and independent conformance regressions. Record commands, revisions,
  outcomes, examples and limitations. Synchronize the new 7.1.8.2 leaf
  and architecture links. Keep the broader 7.1.8 and unrelated work open.
- Run readiness without publishing. Deliver by ordinary fast-forward to
  main and verify the exact revision and all CI jobs. Compare the active
  remote assignment with this text. Complete the RULES.md isolated reset,
  verify its bytes, history and CI, then close DDM-71 in Codex and stop.
