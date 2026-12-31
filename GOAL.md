# Current goal

## DDM-63 · Overflow compaction and fragmentation accounting

Deliver 5.2.5.3 from ff644ed. The in-memory overflow store already
checks ownership, logical identity and generations. Entries currently
own separate allocations. Give the caller an explicit way to consolidate
live payloads, observe holes after later edits and bound the next copy.
Preserve the existing serialized access and pin lifetime contracts.

### Report and storage model

1. Publish a read-only snapshot of used payload bytes, allocated payload
   bytes, logical free capacity, fragmented bytes and the exact number
   of payload bytes a compaction would copy. Explain how metadata and
   external allocator overhead are excluded. Report logical capacity
   independently of physical reservations. Make costs observable before
   committing and avoid arithmetic wraparound.
2. Pack live nonempty values into one exactly sized owned allocation.
   Keep every extent in bounds and nonoverlapping. Empty values remain
   addressable. Skip redundant copies of an already compact store.
   The report for a completed pack must show zero holes and zero pending
   relocation bytes. Never claim to measure system heap fragmentation.
3. Support ordinary reads, logical replacements, individual relocation,
   release and vacant-slot reuse after packing. A detached range in a
   still-live packed allocation must count as fragmentation. Return the
   allocation when its last live range disappears. Keep all payload
   memory accounted for, including holes and transient overlap.

### Transaction and reader safety

4. Honor a caller-specified copy limit and shared operation budgets for
   work, allocation, retention and cancellation. Check limits and stage
   the complete destination before changing any source extent. An error
   must preserve bytes, handles, pin protection, capacity and the prior
   layout. Do not consume external input or output for internal moves.
5. Preserve IDs, generations and all pinned targets. Check stale handles
   remain invalid across compaction and reuse. Do not expose addresses
   or add concurrent mutation promises. Document caller responsibilities,
   peak memory and the meaning of a successful return.

### Verification and delivery

- Begin with a failing public client. Cover exact counters, empty and
  full stores, multiple sizes, repeated compaction, stale generations,
  pinned reads, release, replacement, relocation, failed staging and
  recovery. Interleave packing with the deterministic store model and
  verify each live value against independent bytes.
- Run Make, strict GCC and Clang, focused ASan/UBSan, provider and mmap
  enabled and disabled Release suites and installed consumers. Repeat
  independent vectors, lazy, mapped, buffered and large Blob regressions.
  Pin tested revisions and distinguish native results from wire evidence.
- Review all 5.2.5 children against current source and test paths. Close
  the leaf and parent only after verification. Preserve WD-009 and the
  existing grammar. No disk allocator, serialized handles, new profile,
  release publication or unrelated roadmap work.
- Synchronize architecture links, check release readiness, fast-forward
  main, verify exact CI and compare the remote assignment. Follow RULES.md
  for an isolated reset. Verify its remote bytes, history and CI before
  native completion. Stop after DDM-63.
