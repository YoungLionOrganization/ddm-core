# Current goal

## DDM-66 · Storage failure and recovery tests (5.2.8)

Exercise the conditional field path added for 5.2.7 against the
publication failure boundaries. The existing publication suite covers
direct replacement and mapped edits. It does not prove that a conditional
field transaction releases its lock and resources after a staged failure,
or that a competing process can recover the original baseline.

### Required outcomes

1. Use the existing Linux test-only linker wrappers. Make each injected
   event observable and fail the test if the intended call was missed.
   Exercise access denial at stage creation and rename, disk exhaustion
   after a confirmed prefix, and EINTR after a short positive write.
   Check the exact failure class and confirmed progress where applicable.
   Make the retry case detect duplicated or missing payload bytes.
2. Use a valid field-root baseline and an independently predictable
   replacement. Hold a FileSource across each attempt, verify old bytes,
   inspect the path afresh and check the directory for orphan stages.
   Verify live operation allocations and temporary storage are released.
   After each pre-publication error, retry from the original snapshot.
   Check successful publication and rejection of the now stale baseline.
3. Extend the existing Linux process test with a controlled failed
   publication. Pause the first conditional writer at rename, require
   conflict for a competing edit, deny the rename and wait for the first
   writer to unwind. Confirm the old file is intact, the stage is gone
   and the competing edit succeeds on retry. Check complete reader
   snapshots before and after. Keep synchronization deterministic and
   bounded. Preserve the successful race and process death cases.
4. Distinguish injected errors from real filesystem observations. Exercise
   a real denied staging operation in a private unprivileged directory
   where supported. Do not fill a device, alter host permissions or
   introduce fault hooks into the library. Fix production behavior only
   if a reproducible failure in this scope requires it.

### Evidence and closure

- Begin with a failing test for the missing fault. Run both publication
  targets repeatedly with mapping enabled and disabled. Check strict
  compiler diagnostics, sanitizer runs, full Release tests, installed
  consumers and independent format regressions. Pin the tested revision
  and companion revisions and record commands and actual results.
- Explain the difference between cleanup on return and orphaned stages
  after forced process death. Do not claim power-loss durability or
  coverage of noncooperating writers. Preserve the existing wire format,
  public API and platform boundaries.
- Audit 5.2.1 through 5.2.8 against current code and evidence. Update
  the leaf and parent only if all descendants are verified. Synchronize
  architecture references and run readiness without releasing anything.
- Deliver via normal fast-forward to main. Verify assignment and delivery
  CI and the exact remote revision. Follow RULES.md for the isolated
  reset. Verify remote contents, parent and reset CI before closing
  DDM-66 in Codex. Stop there.
