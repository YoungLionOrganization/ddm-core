# Current goal

## DDM-92 · Conflict and rollback for ordered field snapshot publication (10.2.8.3)

### Objective

DDM-91 validates ordered registered root edits in memory. Existing RECORD
replacement updates lengths along a caller-supplied path. The two paths
lack one create-only publication boundary and evidence that a late failure
cannot publish an earlier state. Complete the remaining verification in
10.2.8.3 for these operations, including actual staged I/O failure.

Add a public C++ operation to publish an ordered transaction from a stable
StandardDDM field-root buffer to one fresh local snapshot path. Reuse
the ordered engine, strict existing RECORD replacement, digest checks and
publish_snapshot. Keep the existing APIs and their source behavior intact.
There is no persisted semantic patch, new opcode, path grammar, key policy,
in-place write or durable publication mode here. WD-012 and the general
path and collection work of 10.2.6 remain open.

### Required behavior

1. Accept a span of typed steps in caller order. Support the existing
   guarded root FieldDelta and replacement of an existing leaf through
   a registered RECORD path of at least two IDs. Interpret the replacement
   in the original width context. Later steps must see earlier changes.
   Do not silently widen length fields or create missing RECORDs.
2. Bind the optional SHA-256 base and target guards to the complete stored
   bytes. Check the base before edits and the target before file staging.
   Without a provider, requested guards fail closed. Unguarded edits work
   in both builds. Preserve unknown optional envelopes and unrelated fields.
3. Validate private states with caller limits, keep one operation context
   across processing and publication, and preserve the cumulative stage
   byte and step count bounds. Bound path depth, value size and output.
   Return the failing zero-based step index when an edit fails. Distinguish
   validation, stale guards, unavailable providers, existing names and I/O.
4. Publish at most once. Never mutate source or replace a target. Reuse
   the validated temporary-file path. Preserve each existing destination
   and leave no partial snapshot or staging files in the tested failures.
   Document the trusted-directory and stable-input assumptions, budget
   charges, limitations and performance cost.

### Verification and acceptance

- Establish the pre-feature gap with a failing public consumer. Check the
  installed API with independent StandardDDM literal controls and exact
  expected bytes calculated outside Core. Exercise mixed edits, earlier
  changes observed by a subsequent guard, empty sequences and a correct
  guarded publication. Compare input and directory contents on failures.
- Exercise wrong source and final digests, a stale guard after a successful
  prefix, invalid or missing paths, a non-RECORD parent, malformed leaf
  bytes and nested size growth right at and beyond a one-byte length.
  Check cumulative stage, output, temporary storage and cancellation limits.
- On Linux use the existing publication test linker wrappers to inject a
  partial write followed by ENOSPC and a final link failure after staging.
  Require observed fault injection, typed errors, cleanup and intact inputs.
  Retain portable success and failure checks on other platforms.
- Run strict compiler checks, focused Make and sanitizer tests, Release
  tests and installed consumers in both provider configurations, independent
  conformance and local readiness. Record exact tested revisions, controls,
  commands, results and limitations. Separate local semantic tests from
  independent format results. Recheck sibling evidence before closing 10.2.8.

### Delivery

Review each increment and commit it separately with its coupled tests.
Update usage, implementation status and verified roadmap entries. Check
remote goal ownership before fast-forward delivery. Require green CI on
the delivery and the separate RULES.md reset. Verify parent, contents and
remote main before completing DDM-92 in Codex. Stop at that point.
