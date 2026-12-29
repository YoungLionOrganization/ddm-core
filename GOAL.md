# DDM-21 · Construct and publish registered StandardDDM field trees

Start from verified DDM-20 reset 85be3e9. The owner requests autonomous
roadmap selection and fast-forward delivery on main. Apply AGENTS.md
and RULES.md. Work on the construction portions of 6.1.8.2 and 6.1.8.3.
Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only inputs.

## Outcome

Complete the writer counterpart of DDM-20 for a StandardDDM 1.1 field
root. Accept a required document-local type registry with an explicit
width tree and use its base definitions when planning and transferring
values. Preserve declared identities, stored bytes, child order and
dynamic tags. Support measured and independent EOF sources, sequential
sinks and verified create-only publication.

## A. Reproduce and constrain the gap

1. Confirm remote main, clean ownership, history, previous CI and reset.
   Review applicable roadmap and architecture, current status, 1.1
   grammar, registry parser, prefix writer, planner and spool paths.
2. Reproduce rejection of a custom field by the old tree writer. Pin
   the three independent type-registry.md files already used by DDM-20.
   Construct the registry using the existing descriptor encoder and
   compare complete outputs with those literal bytes.
3. Keep existing three-argument aggregate initializers working. Use an
   optional borrowed required feature 0x0002. Reject unrelated envelopes
   and optional-only metadata. No inheritance, external handlers, new
   format rules, custom identity comparisons or general feature editing.

## B. Plan and emit

1. Resolve custom nodes against the validated local catalog. Reject
   unregistered IDs, invalid definitions, width mismatch and inconsistent
   static declarations before consuming inputs or emitting prefixes.
2. Keep the local ID for positional TYPE and DYNAMIC discriminators.
   Static fields have no body tag. Use the base for scalar widths,
   UTF-8 and numeric validation, composite framing, field lookups,
   counts and depth. Reject custom MAP keys and SET members.
3. Exercise static and dynamic scalars, nested custom values, composite
   bases, MAP values, registered RECORD and UNION framing. Verify invalid
   scalar contents and malformed shapes. Preserve built-in checks.
4. Respect header, field, node, depth, input, live allocation, scratch
   and output limits. Check cancellation, release and bounds. Use the
   resolved base for EOF minimum lengths before spooling. Preserve
   caller ownership and document external sink failure behavior.

## C. Storage and scaling

1. Verify measured and EOF publication against independent bytes. Check
   invalid input leaves no destination or scratch, fresh retry succeeds
   and an occupied destination stays unchanged. Reopen and project
   values to verify identity and payload.
2. Generate a multi-megabyte custom STRING incrementally. Publish both
   ways and verify every byte with a 128 KiB live limit and 4096-byte
   transfers. Record encoded size, measured live charges and temporary
   usage separately from RSS. Preserve earlier stream regressions.

## D. Verification and delivery

1. Run strict Make and Release CMake with OpenSSL, Zstd, Deflate and
   mapping enabled and disabled. Run all CTests and installed consumers.
   Alter an expected result in a disposable consumer and show detection.
   Run the 397 independent cases per build, lazy, mapped and buffered
   checks and large Blob regressions.
2. Use a development branch with incremental tested English Conventional
   Commits. Document API usage, limitations, exact revisions, commands
   and measurements. Update status and narrow verified roadmap children.
   Synchronize architecture references before every commit.
3. Check licensing, readiness, final diff and remote ownership. Deliver
   via normal fast-forward and verify all jobs on that revision. Compare
   accepted goal bytes before closing once per RULES.md. Push the reset
   alone with evidence in its body. Check parent, idle bytes, clean tree
   and reset CI before marking DDM-21 complete. Stop there.
   No companion changes, tags, releases or force pushes.
