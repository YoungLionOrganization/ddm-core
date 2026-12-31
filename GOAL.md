# Current goal

## DDM-62 · Protect live overflow targets during relocation and release

Deliver roadmap 5.2.5.2 on top of 40cb3cd. DDM-61 owns a bounded table
of extents and identifies a value by store, ID and generation. Callers
need to distinguish an observation that can go stale from a live reference
that prevents loss of the target. Reclaim capacity without reviving old
handles. Stay within the existing caller-serialized in-memory store.

### Identity and lifetime

1. Add an explicit scoped pin for a validated handle. Keep ordinary
   handle copies non-owning. Support independent pins and copies. Block
   release and logical replacement until the last live pin is dropped.
   No user callback, raw payload pointer or borrowed view may escape.
   A pin surviving destruction must not keep payloads or the store alive.
2. Recheck owner, slot, logical ID and generation on all operations.
   Reject stale, released, foreign and expired references, including
   stores with matching numeric IDs. Preserve the existing public read,
   allocate and replace contracts. Never wrap an ID or generation.
3. Explicit release must reclaim committed bytes and entry capacity.
   Reject double release. Reuse vacant slots before reporting exhaustion,
   assigning fresh nonzero logical IDs. A failed attempt must not consume
   an ID or lose a vacant slot. Preserve unrelated entries and zero-length
   values. Bound lookup and free-slot management by the fixed table.

### Physical relocation and resource safety

4. Relocate an existing extent to private replacement storage in the same
   store. Copy bytes exactly and preserve the logical ID, generation and
   all live pins. No new entry is needed, even when the table is full.
   Include empty extents. Keep logical replacement as a distinct operation.
5. Honor the store context. Charge copy work and overlapping allocations
   during relocation. Respect cancellation and reference limits. Stage
   all fallible work before commit. A denied operation must leave the
   prior bytes, handle validity, pins and reusable capacity intact.
   Return payload reservations on release and destruction. Document
   retained pin metadata, cumulative counters and synchronization limits.

### Evidence and delivery

- Start with a failing public API client. Test two independent pins,
  copies, stale generations, foreign owners, owner expiry, release and
  reuse under byte and slot pressure, and exact bytes after relocation.
  Exercise cancellation, exhausted budgets and failure rollback. Include
  deterministic repeated reuse with an independent model of live entries.
- Run Make, GCC and Clang strict checks, focused ASan/UBSan, provider
  and mmap enabled and disabled Release suites and installed consumers.
  Check independent vectors, lazy, mapped, buffered and large Blob cases
  separately. Record tested revisions, procedures and observed results.
- Keep WD-009 open. Add no persisted identity, wire format, reference
  graph, external lookup, compaction or fragmentation report. Check
  only 5.2.5.2 after verification. Keep 5.2.5 and 5.2.5.3 open.
- Verify architecture links and release readiness without publishing.
  Deliver via fast-forward main. Check exact CI and the remote assignment
  before an isolated RULES.md reset. Verify reset history, bytes and CI
  before completing the native goal. Stop after DDM-62.
