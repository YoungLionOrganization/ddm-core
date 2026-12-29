# DDM-26 · Bounded traversal of compressed PackedDDM lists

Start from verified DDM-25 reset 9957e59. The owner requests autonomous
roadmap selection and fast-forward main delivery. Apply AGENTS.md and
RULES.md. Extend one-pass sequence processing under 8.1.4 and 6.2.5
using the existing 8.1.2 layouts. Pin ddm-spec 104b8e5 and
ddm-conformance 8821845 as read-only references.

## 1. Establish the gap

- Verify remote main, clean branch, ownership, prior reset and CI.
  Review the architecture, status, list visitor, validation budgets,
  packed descriptors, UINT optimizer and independent examples.
- Reproduce visit_list rejection with a valid compressed list. Check
  packed-rle.md, packed-bits.md and packed-dictionary.md independently.
  Preserve the existing public signature and temporary value lifetime.
- No new wire decision, profile, layout, automatic selection policy,
  schema visitor or companion change. Retain ordinary list behavior.

## 2. Visit modes 7, 8 and 9

- Deliver ordinal zero through count minus one in logical order. For
  RLE decode a run payload once and reuse it across repeated callbacks.
  Do not binary search for each ordinal. Preserve stored value bytes.
- For bit packing use the existing checked decoder, including byte
  crossings, zero padding validation and minimal UINT representation.
  For dictionaries follow each stored index, including repeats and
  out-of-order references. Avoid an expanded vector or value cache.
- Stop on false before fetching another logical element. Preserve full
  validation as the authority for unreferenced dictionary entries.
  Keep descriptor validation at open. Preserve random access behavior.
- Apply cumulative validation budgets, operation cancellation and
  work checks before callbacks. Bound live scratch, retain charges
  through callback use and release on stop or failure. Report the
  failing logical ordinal on bad references, later payload errors and
  budget exhaustion. Explain repeated-run accounting explicitly.

## 3. Integrate and verify

- Use traversal in ddm-inspect optimize to collect checked native UINT
  values directly. Keep full validation for packed inputs, including
  unused dictionary entries. Preserve feature and type rejection,
  invalid input handling, dry-run and explain behavior and create-only
  publication. Retain the existing output planner.
- Check independent complete documents through memory and file readers.
  Cover malformed tails, early stop, empty lists, wide bit widths,
  repeated or padded payloads, cancellation, node and byte caps,
  cleanup and retry. Measure a large repeat count under a live cap
  below the expanded list size and verify actual run payload reads.
- Prove installed behavior with a disposable client and a wrong expected
  ordinal or byte. Run focused document and CLI tests, strict GCC Make,
  Release CMake with OpenSSL, Zstd, Deflate and mapping enabled and
  disabled, all CTests, installed consumers, 397 independent cases per
  configuration, lazy, mapped, buffered and large Blob regressions.

## 4. Deliver and close

- Use a development branch with incremental tested English Conventional
  Commits. Record revisions, commands, results and limitations. Update
  current status and narrow roadmap evidence. Synchronize generated
  architecture links and verify them before every commit.
- Check licensing, readiness, final diff and remote ownership. Deliver
  fast-forward on main. Verify all delivery jobs and compare accepted
  goal bytes before applying RULES.md exactly once. Push an isolated
  reset with evidence, verify remote parent, idle bytes, clean tree and
  reset CI before completing the native goal. Stop until the next
  invocation. Never force push, tag or publish a release.
