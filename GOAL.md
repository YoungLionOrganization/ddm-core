# DDM-15 · Bounded MAP and SET validation and verified import

Start from verified DDM-14 reset b3e938e. The owner requests autonomous
roadmap progression and fast-forward delivery to main. Follow AGENTS.md
and RULES.md. Work on the reader and import portions of 6.1.8.2 and
6.1.8.3 under 6.1.8. Reuse the ordinary scalar identity rules, DDM-12
full traversal and create-only staging. Consult ddm-spec 104b8e5 and
ddm-conformance 8821845 read-only. Keep existing wire semantics.

## Outcome

A StandardDDM 1.1 field root containing MAP or SET must be eligible
for whole-tree validation from memory, files and a forward-only stream
and for byte-preserving verified import. Validate typed identities
exactly. Allow large map values without buffering the enclosing
collection. Make the cost of retaining identity data explicit and
bounded. Retain existing behavior for selective paths and writing.

## A. Pin the gap

1. Check remote main, open work, previous CI and closure, roadmap,
   architecture, implementation notes, nested grammar and fixtures.
   Inspect existing ordinary validation, streaming and storage paths.
2. Reproduce rejection of the valid independent map-set.md bytes.
   Keep the original bytes, the widened duplicate successor and
   STD-VISIT-MAP-PAIR extension independent of production encoding.
3. Compare appropriate outcomes with validate_all. Test both indexed
   and unindexed backing, one-byte chunks and non-seekable input.
   Leave the following byte unread on successful forward validation.

## B. Full bounded traversal

1. Interpret MAP count as pairs, SET count as members. Bound expansion
   before multiplication. Validate child TYPE and LEN and exact payload
   containment. Reject trailing bytes, missing values and malformed
   identities with useful absolute offsets and root field IDs.
2. Enforce uniqueness separately in each collection. Compare logical
   types and exact bytes using the existing identity implementation.
   Preserve unsigned high-zero and signed high-extension equivalence
   including zero and minus one. Cover temporal types, arbitrary widths,
   BOOL, NULL, UTF-8 strings and opaque BYTES. Reject composite keys
   and set members. Do not invent ordering or key grammar.
3. Support nested map values including supported composites, records
   and dynamically declared collections. Check values even when the
   keys are valid. Never retain ordinary map values for duplicate
   detection. Preserve key/value ordering and original representations.
4. Enforce shared validation byte, node, field, depth and work bounds.
   Charge owned identity storage before allocation. Bound it by the
   reader and operation limits. Avoid double-counting nested extents.
   Check cancellation, exact and one-below budgets and lease release.

## C. Verified publication and scale

1. Exercise the existing import API. Verify all supported members
   privately before create-only publication. Check independent bytes,
   duplicate and malformed rejection, occupied destination protection,
   cancellation, clean temporary storage and retry with fresh input.
2. Generate a multi-megabyte map value incrementally. Verify backed
   and forward validation and byte-for-byte import under a small live
   cap. Record encoded size, transfer bounds, peak library charges and
   temporary usage. Contrast large values with an over-budget identity
   using a focused negative test. Keep counters distinct from RSS.
3. Preserve DDM-09 through DDM-14 behavior. Do not silently enable
   unsupported MAP or SET construction or positional projection.

## D. Verification and closure

1. Run CMake, strict Make and installed consumers. In a disposable
   installed test change one expected result and demonstrate detection.
   Run Release with OpenSSL, Zstd, Deflate and mapping enabled and
   disabled, all CTests and consumers, 397 independent cases per build,
   lazy and mapped checks and large Blob regressions.
2. Document public usage, limits, exact revisions, commands and observed
   results. Update implementation status, architecture and roadmap with
   narrow checked children. Keep other streaming work open.
3. Use incremental English Conventional Commits on a development branch.
   Check roadmap references before each commit. Review licensing,
   readiness, final diff, ownership and the exact remote assignment.
4. Deliver by fast-forward. Verify remote main and all CI jobs. Compare
   accepted GOAL.md bytes before applying RULES.md once. Reset only
   GOAL.md with evidence in the commit body, push and verify remote
   parent, idle bytes, clean tree and reset CI. Complete DDM-15 and stop.

Exclude new format decisions, custom dispatch, new lookup or writer
APIs, companion changes, releases, tags and force pushes.
