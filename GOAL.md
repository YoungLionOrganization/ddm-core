# Current goal

## DDM-56 · Plan, stage, validate and publish mutations (5.2.3)

### Priority and baseline

Build on the shared storage contracts completed in 5.2.2. StandardDDM
field roots already have a fixed-point width planner, batch editor and
validated atomic publisher. Callers currently have to join these pieces
and can plan twice or charge output twice. Deliver one observable file
transaction for this existing mutation family. Use existing semantics
for both width policies and preserve unrelated publication APIs.

### Required behavior

1. Provide a synchronous public C++20 operation on a caller-controlled
   existing regular file. Accept a batch of declarations, renames and
   field changes plus an explicit width policy. Report the applied
   width outcome only after successful replacement. Document borrowed
   data, bounded materialization and exclusive writer assumptions.
2. Reject invalid destinations, missing files, invalid policies, bad
   documents and unsupported roots. Bound the source before allocating.
   Validate the original and resolve the batch together with the
   existing planner. Check logical constraints, width growth and byte
   limits before creating any temporary file. Never apply a rejected
   plan or silently widen when the caller requests rejection.
3. Encode the same plan once, check its actual extent and retain
   allocation charges while staging. Use one OperationContext across
   the work. Respect cancellation and remaining output, input, live
   memory and temporary storage budgets. Account for the committed
   output once and release live leases on all exits.
4. Stage in the destination directory. Finish, reopen and validate the
   complete replacement under the caller limits before the atomic move.
   Any error before commit must preserve the original bytes and remove
   owned temporary files. Keep all fallible checks before replacement.
   Preserve field order, version, optional features and untouched data.

### Acceptance and evidence

- Begin with a failing public client. Test through source and installed
  packages. Use independent StandardDDM fixture bytes and compare exact
  output for a known edit. Cover combined batch edits, deletion versus
  empty values, reject and widen at the one-byte boundary and reopen
  through the public reader. Check the applied plan against file size.
- Demonstrate unchanged source and staging cleanup after invalid edits,
  malformed input, unsupported profiles, cancellation and insufficient
  budgets, including a validation failure after staging. Verify exact
  output accounting and lease release. Exercise existing publication
  and mutation regressions on enabled and disabled builds.
- Run strict GCC and Clang checks, focused ASan and UBSan, Release
  CTests, installed clients and independent provider, lazy, mapped and
  large Blob regressions. Pin tested revisions and record real results.
- Update implementation status, architecture and roadmap for 5.2.3.
  Verify generated references and release readiness. Check assignment
  and delivery CI on main, apply the isolated RULES.md reset and verify
  remote contents and CI before marking the goal complete.

### Boundaries

No new growth policy, wire decision, cross-profile mutation promise,
locking protocol, power-loss durability claim, release or companion
change. Preserve this assignment on failure. Stop after verified closure.
