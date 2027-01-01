# Current goal

## DDM-81 · Preview automatic SchemaDDM block growth (7.1.8.5)

DDM-73 discovers and rewrites all overflowing fields under a gross
slot budget. Let a caller inspect that choice before allocating output.
Provide an allocation-bounded C++ read-only preview for one SchemaDDM
1.1 mode 9 or mode 12 block. Preserve existing writers and file APIs.

### Public contract

1. Accept a DocumentReader, SchemaGrowthBudget and explicit upper
   bound on report storage. Return a diagnostic or an owned report.
   Supply one entry per field in source descriptor order, including
   unchanged fields. Include field ID, current and proposed capacity,
   overflow count and tail bytes. The result survives reader destruction.
2. Report row count, gross added slot bytes, removed tail bytes and
   projected file bytes at unchanged metadata widths. Compare the
   projection with actual output for representable rewrites. Distinguish
   a geometric estimate from validation of a writable target. Do not
   promise that encoding, allocation or publication will succeed.
3. Use stored payload lengths including dynamic tags. Missing, null
   and absent defaults consume no tails. Count all rows for slot growth.
   Never shrink a column. Enforce both existing growth policy limits
   in descriptor order, including field diagnostics, no-growth rejection
   and the exemption for unchanged fields above the capacity ceiling.

### Engineering constraints

- Use the source operation context and one validated record visit.
  Do not collect records, call the encoder, synthesize output or write
  files. Bound extra storage by descriptor count. Track report storage
  with an allocation lease for its owned lifetime. Expose read-only
  field access and explain borrowed lifetimes.
- Share growth policy arithmetic with the existing fit path. Check
  products, sums, narrowing and subtractions before use. Honor work,
  memory and cancellation limits. Return malformed input diagnostics
  without partial estimates. Release temporary and report storage on
  all failure paths. Keep output counters unchanged.

### Acceptance and delivery

- Begin with a failing client using the independent two-tail mode 9
  vector. Verify both field entries, six gross added bytes, fourteen
  removed bytes and the exact 58-byte projection against literal output.
- Compare a mode 12 preview with actual growth including optional,
  null, default, tagged payload and unchanged oversized sibling cases.
  Cover exact and short caps, no growth, unsupported input, malformed
  tails, cancelled and exhausted operations, ownership and cleanup.
  Preserve the distinction between independent and same-core evidence.
- Run strict GCC and Clang checks, targeted sanitizer and Makefile tests,
  Release and installed consumers in both provider configurations,
  independent conformance and large Blob checks. Record revisions,
  commands, observed outcomes and limitations. Update implementation
  status, architecture and roadmap. Leave the broader 7.1.8 open.
- Verify readiness and deliver by normal fast-forward to main. Verify
  exact delivery CI and accepted goal text before the isolated RULES.md
  reset. Verify remote parent, bytes and CI before Codex completion.
  No new wire decisions, release or next assignment in this run.
