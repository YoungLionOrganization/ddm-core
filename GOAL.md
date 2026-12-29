# Current goal

## DDM-31 · Preserve missing, NULL and zero in packed UINT buffers

Start from a06cab8 after DDM-30. Implement roadmap 5.1.5.3 under
reusable encodings. DDM-30 supplied allocation-free arbitrary-width
UINT packing. A numeric slot alone cannot represent the difference
between a missing value, explicit NULL and a present zero. Give
callers an in-memory way to validate and retain all three states.

### Authority and boundaries

Work in ddm-core with ddm-spec 104b8e5 and ddm-conformance 8821845
as read-only evidence. Follow the existing presence and validity
semantics and zero filler controls used by SchemaDDM, and the raw
least-significant-bit-first convention of DDM-30. Keep the two masks
and numeric payload as separate caller-owned spans. Assign no combined
wire framing, IDs, metadata widths, features or new logical type.
Do not extend DDM 1.1 mode 8, select a signed transform, implement
default resolution, release or change another repository.

### API acceptance

1. Document an allocation-free, noexcept public interface in the
   installed binary header. Accept count and positive bit width with
   exact dense slots of ceil(width / 8) bytes. Reuse checked arithmetic
   and the existing unsigned pack and extraction implementation.
2. Support separate, exact presence and validity masks of ceil(count / 8)
   bytes each with low-bit-first ordinals. Reject dirty tail bits and
   any valid bit outside presence. Missing clears both bits. Explicit
   NULL sets presence alone. Numeric payloads set both, including zero.
3. Require canonical zero filler in missing and NULL slots in both raw
   and packed input. Preserve ordinals without compacting gaps. Preflight
   the entire source before packing. Check byte extents, overflow, width,
   overlap with written bytes and excess magnitude bits. Leave all output
   untouched on failure and preserve unused destination suffixes.
4. Provide a reusable validated view over stable masks and packed data.
   Check all padding and filler at open, including late invalid slots.
   A failed open must preserve a previously usable view. Return an
   explicit state or error on indexed access. Copy only numeric slots
   and leave the caller buffer unchanged for missing, NULL and errors.
   Avoid rescanning other slots during access. Explain lifetime, costs
   and the difference between validation and lookup.

### Regression and independent evidence

5. Start with a failing client. Permanently check [0,NULL,0,1] and a
   sequence with missing, NULL, zero and nonzero values across a mask
   boundary. Compare exact masks and payload, including a cross-byte
   partial slot. Exercise reverse indexing, empty input, maximal sizes,
   malformed masks and filler, short buffers and overlapping output.
6. Use an independent scalar oracle with non-native widths including
   65, 129 and 257 bits. Exercise installed libraries with independently
   generated expected bytes and a deliberately wrong expectation.
   Distinguish local raw controls from existing file conformance cases.
7. Run strict Make and sanitizers, Release CTest and installed consumers
   with providers enabled and disabled, independent corpus, lazy, mapped,
   buffered and large Blob checks. Record tested revision, pins, commands,
   results and limitations outside GOAL.md.

### Delivery

8. Commit tested increments on a branch. Update implementation status,
   architecture evidence and the exact verified roadmap item. Leave
   5.1.5 and signed work open. Check links, readiness and integrated diff.
   Confirm successful assignment CI and unchanged remote criteria.
9. Fast-forward main normally. Verify every job on the delivery revision
   before applying the isolated RULES.md reset. Verify the reset's remote
   parent, exact idle file and CI before completing the native goal and
   stopping this run.
