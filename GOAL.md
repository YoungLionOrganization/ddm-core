# Current goal

## DDM-61 · Bounded overflow allocation, reads and replacement

Deliver roadmap 5.2.5.1 on top of 3f0a884. A mode 9 or 12 physical
extent can change after an edit. Callers that stage overflow bytes
need an identity independent of physical placement and a way to reject
stale generations, including replacements of exactly the same size.
Provide one reusable native in-memory store in the storage API.

### Identity and ownership

1. Require explicit limits for entry count and aggregate current payload
   bytes. Validate table arithmetic before allocation. Make the store own
   the bytes and its metadata. Store no borrowed payload spans. An empty
   value consumes an ID and remains distinct from an absent entry.
2. Allocate distinct nonzero IDs that remain stable during replacement.
   Each successful replacement returns a new generation. Never wrap or
   recycle generations. Validate store identity, ID and generation before
   access. Reject stale and foreign handles even if their numbers match.
   A handle may outlive the store without retaining payloads or becoming
   valid in a later store. Expose no addresses or mutable borrowed views.
3. Support exact reads into caller memory at a checked relative offset.
   Use subtraction-based bounds for zero-length, end, oversized and
   maximum-offset requests. Failed reads leave the destination untouched.

### Failure and resource behavior

4. Replace a value with a smaller, equal or larger payload. Check the
   new aggregate after subtracting the old size. Charge the transient
   overlap while staging a copy. Publish the new generation only after
   all fallible steps. Preserve other entries, old handles and bytes
   on failure. A failed allocation must not consume an ID.
5. Share OperationContext accounting across the lifetime of the store.
   Bound metadata, active payloads, copy work and cancellation. Release
   reservations on failed staging, successful replacement and destruction.
   Document peak versus current storage, ownership and synchronization.
6. Keep WD-009 open. Add no serialized handle, wire allocation table,
   inferred page format, external lookup, release or compaction API.
   Leave relocation, live-target tracking and fragmentation to the
   remaining 5.2.5 children. Do not change existing document behavior.

### Acceptance and delivery

- Begin with a failing public client. Exercise exact boundaries, source
  mutation, partial reads, empty values, stale and wrong-store handles,
  stable IDs, byte and slot exhaustion, cancellation and staging failures.
  Include a deterministic mixed-operation comparison with an independent
  byte model. Register source, Make and installed-package coverage.
- Verify strict GCC and Clang compilation, focused ASan/UBSan, provider
  and mmap enabled and disabled Release suites and installed clients.
  Run the pinned independent wire corpus and lazy, mapped, buffered and
  large Blob regressions separately from native store tests.
- Record implementation paths, companion pins, tested revision, procedures
  and observed results. Check only 5.2.5.1 after verification. Synchronize
  architecture links and verify release readiness without publishing.
- Deliver by fast-forward main, verify required CI at the exact revision
  and compare the remote goal to this assignment. Reset only GOAL.md
  following RULES.md. Verify remote bytes, history and reset CI before
  native completion. Stop after DDM-61.
