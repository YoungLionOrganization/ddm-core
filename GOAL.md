# Current goal

## DDM-29 · Encode PackedDDM UINT lists from a reader

Start from 462fd31 after DDM-28. Address the remaining input copy in
the optimizer under 8.1.8, new leaf 8.1.8.6. Preview planning consumes
one value at a time but writing a destination still reserves eight
bytes per logical entry, even for a tiny run-length source. Enable
library callers and the CLI to emit an exact planned document without
that array. Keep the allocation of the final encoded document explicit.

### Governing contracts and scope

Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only references.
Keep the existing 1.1 grammar, supported feature-free Standard and Packed
sources, machine-width UINT conversion, layout policy and tie handling.
No new wire decisions, layouts, versions, dependencies, release, streaming
sink or change to publication guarantees. Keep broader workload ranking
and latency requirements open.

### Library criteria

1. Add a public encode_packed_uint_list returning EncodedPackedUInt or
   DocumentError from an existing DocumentReader, with the reader plan's
   default byte limit and optional forced layout. Document the stable
   input requirement, extra traversal and memory bounds.
2. Share reader eligibility, validation, narrowing, run grouping and
   measurement with plan_packed_uint_list. Share output framing and
   layout emission with the span encoder. Preserve existing signatures
   and span feature handling. Do not collect logical entries or retain
   references to temporary FieldValue payloads.
3. Plan first. Reject short caps before allocating output. Emit through
   a second logical traversal with constant additional run state and one
   selected output buffer. Bound all writes including bit positions and
   check final counts and extents. Propagate traversal failures, honor
   cancellation and work limits, account output against the reader's
   operation context and release live charges on all returns.
4. Test automatic and forced modes 1, 2, 7 and 8 against span emission
   and independent packed-choice bytes. Cover empty input, width and
   count boundaries, a 64-bit outlier, padding, split equal runs and
   dictionary sources. Check malformed unused entries, unsupported
   inputs, short limits, work exhaustion, cancellation and output
   accounting. Verify a large compact run under a live budget too small
   for the old integer array. Include a deliberately incorrect installed
   client expectation.

### Optimizer criteria

5. Replace the collection path in ddm-inspect optimize. Keep both
   previews on planning alone. Only publish after successful encoding.
   Compare file bytes and reports, check source preservation and refuse
   malformed input and existing destinations without overwriting data.
6. Reproduce the old allocation and measure the same operation after
   the change using the 99,999-item RLE fixture. Record actual counts,
   byte parity and limits of the measurement. Avoid claims about total
   process memory or speed.

### Verification and completion

7. Use tested incremental English commits. Run focused tests, strict
   Make, Release provider-on and provider-off CTest and installed
   consumers, independent corpus, lazy, mapped and buffered adapters
   and large Blob checks. Pin revisions, procedures and observations
   outside GOAL.md. Update implementation status and synchronize only
   the demonstrated architecture and roadmap leaf. Check readiness.
8. Verify assignment CI, unchanged remote criteria and integrated diff.
   Deliver with a normal fast-forward to main. Verify all delivery jobs
   on that exact revision before the RULES.md reset. Confirm the isolated
   reset, remote parent, idle bytes and reset CI before completing the
   native Codex goal and stopping this run.
