# DDM-20 · Registry-aware StandardDDM field streams

Start from verified DDM-19 reset f78f4c2. The owner requests autonomous
roadmap selection and fast-forward delivery to main. Follow AGENTS.md
and RULES.md. Address required type registry support in the reader and
import portions of 6.1.8.2 and 6.1.8.3. Use ddm-spec 104b8e5 and
ddm-conformance 8821845 as read-only inputs.

## Outcome

Allow bounded validation, selective extraction and verified import of
StandardDDM 1.1 field roots using required registry descriptor version 1.
Validate payloads according to the declared base. Return the original
local type of the selected scalar and its exact bytes. Never replace
its identity with the base or a display name. Preserve the entire
document including its registry when importing to a fresh destination.

## 1. Establish the gap

1. Check ownership, main, prior reset and CI, roadmap, architecture,
   implementation notes, grammar, ordinary validator and registry parser.
2. Reproduce rejection using the independent type-registry.md vector.
   Pin all three literal documents independently of production encoding.
   Verify local IDs 300 and 400, padded and unpadded magnitudes, the
   alternate namespace and ordinary reader agreement.
3. Keep the existing public result and lookup APIs. Do not introduce
   registry inheritance, cross-document comparison, extension execution,
   custom writers, new types, wire rules or dependency changes.

## 2. Bounded traversal

1. Resolve static declarations, dynamic discriminators and nested type
   tags against the current document only. Check full-width numbers
   before narrowing. Reject unregistered IDs and optional-only metadata.
   Preserve legacy, built-in, OPAQUE, reference and strict BYTES behavior.
2. Support direct scalar reads and validation plus path reads and full
   traversal. Check indexed and unindexed memory, files and forward-only
   inputs, one-byte chunks, exact sentinel boundaries and absent values.
   Validate UTF-8, booleans and numeric framing by base type. Preserve
   the selected local ID including through dynamic and nested paths.
3. Walk registered composite bases with existing framing, depth, work
   and node bounds. Exercise sequences, registered RECORD lookups,
   UNION and MAP values. Keep custom MAP keys and SET members invalid.
   No redundant discriminator for static fields. Check malformed
   descendants, root IDs and absolute failure offsets.
4. Cover cancellation, output limits and malformed sibling skipping
   versus full verification. Avoid payload-sized allocation and ensure
   operation leases return to zero on success and failure.

## 3. Import and scale

1. Verify byte-exact imports of independent documents. Reject a malformed
   registered value before publication, clean private scratch, retry
   with fresh input and protect occupied destinations.
2. Generate a multi-megabyte registered payload incrementally. Verify
   file and forward projection, full validation and byte-exact import
   under a 128 KiB live limit with 4096-byte transfers. Record encoded
   size, materialization, peak live and temporary charges separately
   from RSS. Retain previous streaming regressions.

## 4. Delivery and completion

1. Run strict Make, Release CMake with OpenSSL, Zstd, Deflate and mapping
   enabled and disabled, all CTests and installed consumers. Alter one
   expected custom result in a disposable installed consumer and show
   detection. Run 397 independent cases per build, lazy, mapped and
   buffered checks and large Blob regressions.
2. Work on a development branch with incremental tested English
   Conventional Commits. Record revisions, usage, limits, reproduction
   and observations. Update status and narrow verified roadmap leaves.
   Synchronize architecture references before every commit.
3. Review licensing, readiness, diff and remote ownership. Push normally
   by fast-forward and verify all jobs at the delivered SHA. Compare
   remote goal bytes before applying RULES.md once. Push the GOAL.md-only
   reset with evidence in the body. Verify parent, exact idle bytes,
   clean tree and reset CI. Mark DDM-20 complete and stop.
   No companion edits, tags, releases, force pushes or further goals.
