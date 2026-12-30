# Current goal

## DDM-33 · First-order integer differences with bounded restart lookup

Start from 187b542 after DDM-32. Implement 5.1.6.2 and 5.1.6.4 under
reusable encodings. The frame helpers already compute exact differences
from a minimum. Add an in-memory option for sequences that move locally
in either direction. Keep every Nth value as an independent starting
point so random reads have an explicit upper bound.

### Contracts and limits

Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only references.
Reuse DDM-32 byte order, signed and unsigned comparisons and arbitrary
width subtraction. Use the existing unsigned packing convention for
magnitudes. Keep restart values, negative flags and magnitudes in separate
caller-owned spans. Assign no persisted representation, profile, header,
version, mode, signed bit grammar or feature. Preserve the mode 8 limit.
Exclude delta-of-delta, time-series policy, automatic layout selection,
external dependencies, releases and changes in other repositories.

### Planning and emission

1. Add documented noexcept helpers in the installed binary API. Accept
   a nonempty sequence of equal-width little-endian slots, explicit
   FrameOrder and positive restart interval. Expose exact dimensions
   for checkpoint storage, signs and bit-packed absolute differences.
   Reject malformed extents and checked arithmetic overflow.
2. Preserve checkpoint slots byte for byte. Exclude cross-block jumps
   from the difference stream and width calculation. Use a single
   minimal positive magnitude width, even for constant input. Omit
   all differences for interval one. Allow a short final block and
   intervals exceeding the count. Keep zero differences nonnegative.
3. Use allocation-free byte arithmetic for both directions, including
   the full signed range and differences exceeding 64 bits. Preflight
   all output capacities and overlap before writing. Clear tail bits,
   preserve destination suffixes and leave outputs unchanged on error.

### Indexed access and validation

4. Resolve an ordinal directly to its checkpoint and compact difference
   range. Require at most ordinal modulo interval reconstruction steps.
   Accept a caller step budget, reject one-short budgets and allow zero
   for checkpoints. Do not scan preceding blocks. Bound temporary
   storage by one caller-provided slot and constant state.
5. Validate dimensions, exact input spans, tail padding, ordinal, output
   and scratch capacity and aliasing. Reject negative zero and arithmetic
   overflow or underflow at every replayed step. Commit output only
   after success. Document scratch semantics, stable inputs, costs and
   validation scope. Illustrate independent access across a bad block.

### Tests, delivery and closure

6. Start with a failing client. Include exact [100,102,105,109] controls,
   falling and repeated values, signed crossings, wide extrema, carry
   chains, unaligned payloads, restart boundaries and malformed data.
   Compare each ordinal against an independent sequential oracle. Test
   installed clients against Python big-integer vectors and deliberately
   wrong bytes. Separate in-memory controls from file conformance.
7. Run strict Make and sanitizers, Release CTest and installed consumers
   with providers enabled and disabled, independent corpus, lazy, mapped,
   buffered and large Blob checks. Preserve tested revision, pins,
   procedures, observations and limitations outside this file.
8. Commit tested increments on a branch. Synchronize evidence, status,
   architecture and only verified roadmap items. Leave 5.1.6 and 5.1.6.3
   open. Review readiness, integrated diff, assignment CI and unchanged
   remote criteria. Deliver by ordinary fast-forward to main.
9. Verify delivery jobs on the exact revision before the isolated
   RULES.md reset. Confirm remote parent, idle file and successful
   reset CI before completing the native Codex goal and stopping.
