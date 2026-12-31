# Current goal

## DDM-59 · Guard overflow references and relocation in capacity records

Deliver roadmap 5.2.4.3 on top of f09293c. Editing an early capacity
slot can move a later overflow payload without changing its field ID or
length. Give callers a checked way to find that payload again and to
reject writes based on stale physical locations. Use the existing mode
9 and mode 12 grammar and the shared record reader and writer.

### Reference contract

1. Expose a native reference for a present SchemaDDM 1.1 capacity value.
   Identify it by logical schema ID and revision, record ordinal and
   field ID. Include inline versus overflow placement and an absolute
   byte extent. Keep the reference independent of reader lifetime. Never
   persist a native pointer or accept a supplied offset as authority.
2. Resolve through validated descriptors and slot framing. Check the
   marker, overflow permission, capacity, record boundary, contiguous
   relative offset, zero padding and exact tail consumption. Preserve
   empty present payloads and reject missing and explicit null slots.
   Do not materialize defaults. Reject unrelated profiles and modes.
3. Define the stability boundary. The key survives existing-row edits
   with stable order. A physical extent belongs to one snapshot. Neither
   the key nor an extent authenticates bytes or detects same-size edits.

### Checked mutation

4. Require a reference and explicit policy. OVERFLOW_REF must produce a
   permitted overflow payload. RELOCATE must start with a validated
   overflow reference and may resize the tail or return a value inline.
   Enforce the declared type and distinguish equal capacity from spill.
   Reject unknown policies and stale identity, placement or extent.
5. Re-resolve before writing. Reuse the bounded single-row rewrite and
   full validation. Return owned bytes only on success. Preserve field
   order, other rows, sibling values, metadata widths and compatible
   features. Rebase subsequent tail offsets. Leave input untouched on
   success and failure. Retain the original unguarded replacement API.
6. Honor file, output, value, work, memory and cancellation limits through
   existing operation controls. Never allocate or slice from a forged
   reference. No filesystem writes, external lookup or implicit fallback.

### Tests and delivery

- Start with a failing public client. Use independent schema-capacity.md
  bytes. Check exact compaction and spill, relocation of a sibling,
  rejection of its old reference and success after resolving again.
  Include mode 12 presence cases, invalid marker, offset, padding, extent,
  permission and policy, wrong revision and resource failures.
- Exercise the installed client and source build. Run GCC and Clang strict
  checks, focused ASan/UBSan, both provider and mmap configurations,
  independent vectors, lazy, mapped, buffered and large Blob regressions.
  Record pinned revisions, commands, results and limits outside GOAL.md.
- Leave WD-009 open for persisted policies. No new wire identifier, stable
  object store, arbitrary allocation, segment manager or release. Check
  only 5.2.4.3 after evidence. Keep parent and remaining sibling open.
- Verify roadmap links and readiness, deliver by normal fast-forward to
  main and verify exact CI. Compare the remote assignment before the
  RULES.md reset. Verify remote bytes and all reset jobs before closing
  the native goal and stopping.
