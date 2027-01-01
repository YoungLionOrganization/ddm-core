# Current goal

## DDM-76 · Reverse catalog lookup for SchemaDDM blocks (7.1.9.3)

The verified inventory tells a caller which physical layouts exist.
Given a record-bearing document, mode and field count alone cannot
establish which catalog descriptors describe that block. Add a bounded
read-only query for all matching physical keys. Use the existing
catalog and descriptor representations without assigning wire IDs.

### Contract

1. Provide a public C++ operation accepting a stable catalog directory,
   an existing SchemaDDM 1.1 reader, explicit directory and candidate
   limits, a per-file byte limit and ReadLimits. Validate the source
   including its records before reporting any match. Reject unsupported
   sources. Accept a valid zero-row descriptor as a query as well.
2. Select the exact logical schema ID and revision from the reader.
   Compare physical mode, all five metadata widths, ordered field IDs,
   types, widths, flags and default presence, types and payload bytes.
   Require equal ordered feature envelopes including IDs, required bits
   and opaque payloads for this conservative query. Ignore row count
   and row values after validation. Document this as a local comparison
   rule, with no claim of stored physical identity or migration safety.
3. Return owned summaries in numeric layout ID and revision order.
   Preserve every alias, including multiple matching revisions. Never
   infer a preferred key. No matches means a successful empty vector.
   Validate every canonical candidate in the logical scope even when
   another result already matched. A corrupt candidate must fail the
   entire query. Keep exact, latest and inventory APIs compatible.
4. Reuse the bounded inventory traversal, sorting and exact reader.
   Do not reopen candidates for comparison or materialize a second
   inventory. Count nonmatches against the candidate limit. Check
   cancellation, work including variable payload comparisons, memory
   leases and per-file limits. Inherit the reader context when no
   explicit query context is supplied. Make no filesystem changes.

### Acceptance and delivery

- Start with a failing native client using the literal independent
  catalog and its derived one-row document. Exercise aliases, empty
  results, a descriptor-only query, different metadata widths, mode,
  field order, flags, types, payload widths, defaults and optional
  envelopes. Use same-core controls separately from independent input.
- Prove invalid rows, wrong profiles, damaged later candidates, short
  scan and candidate limits, file caps, cancellation and exhausted
  work or allocation cannot yield partial results. Check cleanup and
  retained summaries. Include reproducible examples and evidence.
- Run strict GCC and Clang checks, targeted sanitizers, Makefile tests,
  Release builds with providers and mapping enabled and disabled,
  installed consumers and independent regressions. Record commands,
  results, tested revisions, costs and limitations. Update status,
  architecture and roadmap. Leave 7.1.9 and WD-027 open.
- Check readiness, deliver by normal fast-forward to main, and verify
  exact CI and assignment before the isolated RULES.md reset. Check
  remote ancestry, reset bytes and CI before completing DDM-76 in
  Codex. No release, format changes or second assignment in this run.
