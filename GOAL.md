# Current goal

## DDM-65 · Conditional Standard field transactions (5.2.7)

The storage layer already publishes immutable snapshots and offers
conditional MappedEdit commits. The Standard field editor in 5.2.3
still requires external serialization. A caller can read a snapshot,
derive a change and accidentally overwrite a newer value. Provide an
explicit cooperating transaction path for this read-modify-write case.
Keep the existing externally serialized entry points usable by owners
who already hold locks. Reuse the existing storage and validation code.

### Required behavior

1. Expose a conditional field commit taking the complete expected file
   bytes, the existing edit descriptor, width policy, size bound and
   read limits. Define ownership and exact comparison semantics. Empty
   expected bytes must never act as an unconditional request.
2. On POSIX use the same nonblocking exclusive directory lock as
   MappedEdit. Hold it before opening the current snapshot, across
   comparison, planning, validation, staging and atomic publication.
   Refactor the existing lock into one private implementation. Refuse
   contention and stale content with conflict. Avoid lock files and
   busy waiting. Release the lock on every failure and on success.
3. Fail closed where conditional publication is unsupported, including
   Windows. Preserve existing cross-platform publication and editing.
   Require stable trusted parent directories, local lock and rename
   semantics and cooperating writers. Describe same-byte replacement,
   direct writes and durability limits. Never infer a wire revision.
4. Compare within the operation context. Respect cancellation, input,
   work, allocation, staging and output limits. Preserve the destination
   on comparison failure or invalid edits. Successful commits use the
   current width planner and full staged validation. Existing readers
   must retain the prior complete file across replacement.

### Verification

- Start with a failing public client based on the independent Standard
  BYTES fixture. Prove success, same-length stale content, different
  length, empty expectation, invalid edits and budget rejection. Check
  unchanged bytes, cleanup, subsequent progress and retained reads.
- Race two independent conditional writers from the same baseline with
  distinct values. Require exactly one complete result and one conflict.
  Exercise explicit directory contention and mapped editor interaction
  where supported. Test the unsupported path on Windows in CI. Keep
  existing process publication and failure tests intact.
- Run focused tests, repeated contention trials, strict compiler checks,
  sanitizers, Release with providers and mapping enabled and disabled,
  installed consumers and independent vectors. Record source revisions,
  platforms, commands and results. Separate native concurrency evidence
  from format regressions and note limits of the evidence.

### Delivery

Document the API and participating writer rules. Verify 5.2.7 before
checking it and synchronizing architecture references. Leave 5.2.8
and the parent open. No new format, persistent locks, database work,
release or speculative platform emulation. Check release readiness,
fast-forward main and verify exact CI. Compare the remote assignment
before an isolated RULES.md reset. Verify the remote reset, its parent
and CI before completing the native goal. Stop after DDM-65.
