# Current goal

## DDM-35 · Canonical variable-length integers and ZigZag (5.1.7.2)

Start at edeeadc after the DDM-34 reset. Extend the installed binary
helpers with a bounded, reversible numeric transform for sequences
of equal-width little-endian slots. A caller must be able to measure,
encode, validate without decoding, and restore every original byte.
This leaf can be tested independently of the registry in 5.1.7.1.

### Scope and compatibility

Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only references.
WD-013 is open. Keep the transform in memory, with no persisted ID,
new DDM framing, metadata interpretation, profile claim or change to
existing INT or UINT readers. Keep the parent and other children open.
Do not add dependencies, publish a release or modify companion repos.

### Required behavior

1. Expose documented allocation-free noexcept C++20 operations in
   ddm/binary.hpp. Keep count, positive physical width, explicit signed
   or unsigned interpretation, algorithm revision and encoded extent
   available to the caller. Reject unsupported revisions on input.
   Support zero elements, padded fixed-width values and slots wider
   than native integers without narrowing or signed shifts.
2. For revision 1 map nonnegative signed x to 2x and negative x to
   −2x−1. Preserve unsigned values. Emit seven payload bits per byte
   from least significant to most significant. Set the continuation
   bit on every nonfinal group. Emit exactly one zero byte for zero.
   Use shortest encodings even when the source has redundant high bytes.
3. Compute exact allocation sizes with checked arithmetic. Packing
   must agree with planning, write only the required prefix and reject
   overlapping writes or insufficient space before changing output.
4. Validate exact stream length and count, termination, minimality
   and unused payload bits at the slot limit. Reject short and extra
   input, overlong zero or positive values, continuation beyond the
   allowed width, bad orders, impossible shapes and dimension overflow.
   Enforce an explicit encoded-byte budget before scanning. Distinguish
   work limits, malformed data, range errors and capacity errors.
5. Restore exact slot widths and sign extension, including signed
   extrema. Reject overlap and short output. Validate the entire stream
   before committing output, even for corruption in the final value.
   Document cost, ownership, error precedence and validation boundaries.

### Verification and delivery

6. Start with a failing client. Test exact independent bytes for common
   unsigned and ZigZag examples, seven-bit transitions, empty and padded
   sequences. Cover all one-byte values in both orders, signed extrema
   and long carry chains at 9, 17 and 33 bytes. Verify suffixes, aliases,
   forged plans, exact and short budgets and unchanged output on errors.
7. Compare installed clients with independent Python integer arithmetic
   for at least 100 sequences through 65 bytes, both orders, checking
   every encoded byte and decoded slot. Include a deliberately incorrect
   control. Keep this evidence separate from file conformance.
8. Run strict GCC Make tests, binary ASan and UBSan, Release CTest,
   installed consumers, independent corpus and lazy, mapped, buffered
   and large Blob checks with providers enabled and disabled. Document
   pinned revisions, procedures, counts, limitations and tested paths.
9. Commit tested increments on a development branch. Update status,
   architecture and only the proven roadmap leaf. Check reference sync,
   release readiness, assignment CI, unchanged criteria and integrated
   diff. Deliver by ordinary fast-forward to main.
10. Require successful CI on the delivered revision before the isolated
    RULES.md reset. Verify remote parent, exact idle file and successful
    reset CI before completing the native goal. Stop at that point.
