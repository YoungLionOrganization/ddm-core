# Current goal

## DDM-41 · Reusable capacity, overflow and chunk policies (5.1.8)

Start at c74559d after DDM-40. DDM-38 describes fixed inline slots.
Add reusable placement, validation, bounded access and relocation for
variable-length byte values. Preserve small values in place within
their slots and avoid allocating external storage for them.

### Scope and authority

Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only references.
Respect existing SchemaDDM capacity semantics and distinguish local
chunk placement from the file grammar. WD-013 stays open. No wire
assignments, document reader or writer changes, implicit external
resolution, releases or new dependencies. Keep presence, validity
and logical types outside this raw byte contract.

### Required behavior

1. Expose installed allocation-free noexcept C++20 helpers for exact
   planning, packing, full validation, bounded reads and relocation.
   Accept a uniform positive capacity and explicit fixed-only, whole
   overflow or chunked overflow policy. Require positive chunk size
   exactly in chunked mode. Reject unsupported policy values.
2. Use a native marker, actual length and tail-relative offset for
   each slot. Empty and exact-capacity entries stay inline. Zero every
   unused inline byte. Reject values too large for fixed-only mode.
   For overflow store the complete value outside the slot, zero the
   inline area and assign contiguous targets in ordinal order.
3. In chunked mode allocate a whole number of equal-size chunks per
   external value, zero the final padding and return only actual bytes.
   Support a short last chunk, exact multiples and chunk sizes larger
   than a value. Provide checked access to a selected chunk without
   materializing the whole value. Document the cost of validation.
4. Check all size calculations including native metadata, capacity
   products, cumulative lengths, rounded extents, target ends and
   aggregate storage. Enforce caller entry, logical and storage limits.
   Validate exact spans, markers, offsets, zero fill and target bounds.
   Reject gaps, overlap, trailing or truncated data and forged lengths.
   Validate the full table before exposing a borrowed view.
5. Relocate a validated table into disjoint caller buffers with a new
   capacity or policy, recomputing every marker and reference. Exercise
   movement in both directions between inline and external storage.
   Support measuring the target first. Protect source metadata and bytes.
   Packing and relocation must reject unsafe aliases, inadequate buffers,
   invalid source or late failure before modifying any destination.
   Preserve suffixes. Document ownership and limits.

### Acceptance and handoff

6. Begin with a failing client. Add exact layout and malformed controls,
   empty and binary inputs, capacity boundaries, multi-chunk references,
   relocation, sentinel checks, arithmetic extremes and short budgets.
   Compare a capacity-two ABC case with the independent schema example.
7. Check at least 100 tables against independent Python placement and
   padding calculations using both installed libraries. Compare records,
   payloads and values and detect an intentionally wrong expectation.
   Keep in-memory evidence separate from unchanged file conformance.
8. Run strict Make and Clang checks, ASan and UBSan, provider-enabled
   and disabled Release CTest and installed consumers, independent corpus,
   lazy, mapped, buffered and large Blob checks. Record pins, commands,
   observed results and limitations outside this file.
9. Commit tested increments on a development branch. Update evidence,
   implementation status, architecture and the proven roadmap item.
   Verify reference sync, readiness, integrated diff, assignment CI
   and unchanged remote criteria before fast-forward delivery to main.
10. Verify delivery CI on the exact revision before the isolated
    RULES.md reset. Verify remote parent, idle bytes and reset CI.
    Complete the native goal and stop this run.
