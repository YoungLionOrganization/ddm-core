# Current goal

## DDM-36 · Restartable prefix and front coding for byte dictionaries

Start at 52b111a after DDM-35. Complete 5.1.7.3 in the installed
binary interface. Repeated beginnings in ordered byte sequences can
be shared either with a stable block anchor or the preceding entry.
Make both choices explicit and independently checkable. For [cat,
car, cart] at interval three, the last entry shares two bytes with
the anchor but three with its predecessor.

### Boundaries

Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only references.
WD-013 remains open. Keep all records and parameters in caller memory.
No persisted IDs, mode 9 changes, automatic sorting, string normalization,
new wire decisions, profile claims, dependencies or release. Do not close
the encoding registry, composition or parent requirements.

### Implementation criteria

1. Provide allocation-free noexcept C++20 planning and packing for
   ordered spans of arbitrary bytes. Preserve order, duplicates, empty
   values, embedded zeros and bytes above 127. Include an empty table.
   Support a positive interval and explicit anchor and previous modes.
   Retain count, maximum entry size, total logical bytes, suffix extent
   and algorithm revision. Reject invalid modes and intervals.
2. Store a complete entry at every restart. For all other entries use
   the longest common byte prefix with the selected context. Expose
   checked offsets, prefix and suffix lengths and a contiguous suffix
   buffer. Check arithmetic and all written extents and overlaps before
   modifying output. Protect the input span table and its byte ranges.
   Leave spare capacity untouched.
3. Provide whole-table validation and bounded indexed lookup. Require
   exact record and byte extents. Validate revision and parameters,
   restart prefixes, context bounds, maximal prefixes, suffix continuity,
   reconstructed lengths and totals in full validation. Never follow
   an unchecked offset. Reject truncated, excess and impossible data.
4. Lookup starts at the selected block without decoding earlier blocks.
   Check the selected path, including its restart and each dependency.
   Bound replay by interval and a caller limit. Distinguish local checks
   from whole-table guarantees. Enforce explicit work budgets for full
   validation. Use caller scratch with documented bounds. Return the
   exact decoded length, including zero. Preserve final output and spare
   bytes on failure and reject unsafe aliases.
5. Document error categories, ownership, complexity, context selection
   and what structural validation can and cannot detect. Keep binary
   consumers and existing file compatibility intact.

### Acceptance and delivery

6. Start with a failing client. Test exact records and bytes for both
   contexts, interval one, oversized intervals, short last blocks,
   empty entries, duplicates and binary data. Compare every ordinal.
   Exercise invalid contexts, malformed extents, nonmaximal prefixes,
   overflow, insufficient buffers, aliases, budgets and independent
   lookup after damage in a preceding block.
7. Use independent Python byte comparisons against installed C++ clients
   for at least 100 tables in both modes combined. Verify every record,
   suffix stream and reconstructed entry. Detect a deliberately changed
   expectation. Distinguish these tests from file conformance evidence.
8. Run strict GCC Make tests, strict Clang compilation, binary ASan and
   UBSan, Release CTest and installed consumers with providers on and
   off. Run independent corpus, lazy, mapped, buffered and large Blob
   checks in both configurations. Record pins, reproduction and counts.
9. Commit tested increments on a development branch. Update status,
   evidence, architecture and the verified roadmap leaf. Check reference
   sync, release readiness, integrated diff, assignment CI and unchanged
   remote criteria. Deliver by ordinary fast-forward to main.
10. Verify all delivery jobs at the exact revision before the isolated
    RULES.md reset. Verify remote parent, idle bytes and reset CI before
    completing the native goal. Stop after DDM-36.
