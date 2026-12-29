# DDM-24 · Independent list expansion and output budgets

Start after verified DDM-23 reset 49074f3. The owner requests autonomous
roadmap selection and fast-forward delivery to main. Apply AGENTS.md
and RULES.md. Address 6.2.7 for StandardDDM edits and conversions with
the existing PackedDDM layouts. Pin ddm-spec 104b8e5 and ddm-conformance
8821845 as read-only references.

## 1. Establish the gap and compatibility contract

- Check remote main, branch, ownership, prior CI, active work, history,
  architecture and current status. Read the sequence grammar, list
  collector, context and profile writer before editing.
- Use the independent packed-dictionary.md and packed-rle.md vectors.
  Reproduce the rejection when the expanded list needs more memory
  than the exact target size. Demonstrate the corresponding problem
  when a StandardDDM edit removes most or all values.
- Keep the original APIs and their conservative single-cap behavior
  available. Add explicit entry points with separate finite limits for
  list materialization and output. Document which data each limit covers.
  Preserve wire rules, version dispatch, source ownership and policies.
  No unbounded fallback, new format, schema editing or companion changes.

## 2. Separate the two limits

- Use the existing bounded list collector with the requested expansion
  cap. Apply the output cap independently through planning and writing.
  Preserve operation cancellation, work and output controls. Account
  for decoded list storage while constructing the output under a
  supplied context. Avoid charging the same retained allocation twice
  when transferring from collection to planning.
- Check the complete independent dictionary-to-offset result and RLE
  output. Test zero, exact and one-short bounds, a compact high-repeat
  source, malformed dictionary indices and malformed runs. Verify
  stored payloads and order, empty versus NULL, and local metadata.
- Exercise shrinking edits in modes 0 through 4. Check exact output,
  failed guards, an empty source, insufficient expansion, insufficient
  output, cancellation, context release, source stability and retry.
  Preserve the DDM-23 ordered descriptor and growth regressions.

## 3. Bound compressed sequence writer work

- Account for payload comparisons in both RLE run discovery and
  dictionary lookup, including the index emission pass. Bound long
  common prefixes with work checks before comparison. Charge dictionary
  index storage before insertion, with no per-duplicate allocation.
- Keep first-occurrence dictionary order, bytewise distinctions,
  run boundaries and empty payload support. Demonstrate the original
  work-accounting gap, then test common prefixes, repeated and distinct
  values, exact and short work caps and live memory failure with release.
  Use deterministic charges instead of elapsed-time thresholds.

## 4. Verification and delivery

- Use focused document tests, strict GCC Make, Release CMake with
  OpenSSL, Zstd, Deflate and mapping all enabled and all disabled,
  full CTest, installed consumers, 397 independent cases per build,
  lazy, buffered, mapped and large Blob checks. Compile a disposable
  installed client of the new API and show a wrong byte is detected.
- Commit tested increments separately with English Conventional
  Commits on a development branch. Record exact revisions, commands,
  evidence and limits. Update status and verified roadmap children
  without closing broader parents. Synchronize architecture references.
- Review licensing, readiness, final diff and remote ownership. Push
  fast-forward, verify every delivery job and remote goal bytes, then
  apply RULES.md once with an isolated reset and evidence. Verify
  remote parent, idle bytes, clean tree and reset CI before completing
  the native goal. Stop there. No force push, tag or release.
