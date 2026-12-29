# DDM-23 · Ordered and bounded StandardDDM list edits

Start after DDM-22 reset f5e922b. The owner requests autonomous
roadmap selection and fast-forward main delivery. Apply AGENTS.md
and RULES.md. Address the mutation portion of 6.2.7 for existing
StandardDDM list modes 0 through 4. Use ddm-spec 104b8e5 and
ddm-conformance 8821845 as read-only inputs.

## 1. Establish the contract and reproduce the failures

- Verify remote main, previous delivery and reset, current branch,
  active writers, roadmap, architecture, header negotiation rules,
  list grammar and existing tests before changing behavior.
- Start with the independent list-registry.md RECORD. Place opaque
  optional metadata before and after its required 0x0001 descriptor.
  Show whether an empty batch or a real edit changes the header.
- Inspect replacement, movement, insertion and erasure costs. Check
  handling of invalid operation tags and over-limit expected values.
  Record a failing regression before each independent fix.
- Preserve existing signatures, version dispatch, wire grammar and
  public writer validation. No new identifiers, profile changes,
  schema-list editing, implicit conversion or release actions.

## 2. Preserve ordered registry metadata

- For unchanged widths, retain every original feature in order and
  preserve ID, flags and payload exactly. Avoid copying opaque payloads
  just to reconstruct the header. Keep the bootstrap registry empty.
- For permitted widening, re-encode the required list descriptor in
  its original slot, preserving declaration order, ID, type and name.
  Verify a required type catalog before the descriptor survives a
  count transition from 255 to 256. Reject widening with unknown
  optional metadata or the reject policy as applicable.
- Test actual edits and repacking across all five supported standard
  modes with the same nested RECORD, exact metadata and ordinal
  checks. Include binary and empty envelopes, malformed metadata,
  empty batches, guards, and a complete independent byte comparison.

## 3. Bound batch edits and reject invalid requests

- Reject unrecognized operation tags and expected values beyond the
  caller's per-value cap before copying those bytes. Preserve canonical
  checks for valid expectations and conflicts for stale guards.
- Charge work before moving existing entries on insert, erase and move.
  Avoid traversing an unrelated suffix twice on short moves. Bound and
  charge temporary item metadata for growing batches and size planning.
- Exercise both directions, equal positions, order-sensitive sequences,
  invalid indexes, late failure, cancellation, output limits and tight
  work and live allocation budgets. Confirm input immutability, release
  of temporary charges and successful retry with fresh budgets.
- Retain existing NULL versus empty, legacy 1.0, fixed stride,
  heterogeneous conversion and nested width-growth regression coverage.

## 4. Test, document and deliver

- Pass focused document tests, strict GCC Make, Release CMake with
  OpenSSL, Zstd, Deflate and mapping all enabled and all disabled,
  full CTest, installed consumers, 397 independent cases per build,
  lazy, buffered, mapped and large Blob checks. Change an expected
  header byte in a disposable test copy and demonstrate detection.
- Commit tested increments separately on a development branch using
  English Conventional Commits. Document commands, revisions, limits,
  results and boundaries. Update implementation status and verified
  roadmap children only. Keep generated architecture links synchronized.
- Review licensing, readiness, final diff and remote ownership. Deliver
  fast-forward to main and verify all CI jobs on that revision. Compare
  the accepted and remote goal bytes. Apply RULES.md closure exactly
  once, with a separate reset and evidence in its body. Verify remote
  parent, idle file, clean tree and reset CI before native completion.
  Stop until the next invocation. Never force push or publish a release.
