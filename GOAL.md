# DDM-16 · Bounded scalar projection through MAP and SET

Start at the verified DDM-15 reset abb3fbc. The owner explicitly
requests autonomous roadmap selection and fast-forward delivery on
main. Follow AGENTS.md and RULES.md. Work on the selective reader
portion of StandardDDM 1.1 requirement 6.1.8.2 under 6.1.8.
Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only inputs.

## Problem and observable outcome

DDM-15 validates complete field roots with MAP and SET but the DDM-11
path APIs still fail at these containers. Allow a caller to project a
single scalar from a large collection on disk, in memory or in one
forward pass. Preserve physical bytes and type. A projection verifies
the selected route and framing. Complete uniqueness verification
continues to require full validation. This distinction must be visible
in API comments, examples and regression tests.

## 1. Evidence and interface

1. Check branch ownership, remote main, prior delivery and closing CI.
   Review the roadmap, affected architecture, current status, 1.1
   grammar, independent fixtures and existing path and validation code.
2. Reproduce rejection with literal map-set.md bytes. Retain coverage
   for the two-pair STD-VISIT-MAP-PAIR extension and widened duplicate.
3. Keep the existing numeric path API. Use zero-based stored SET
   positions and one scalar path component per MAP child. For pair i
   use slot 2*i for the key and 2*i+1 for the value. This is a host
   cursor convention only. No wire ordering or identity changes.
4. Exercise both memory index modes and non-seekable input with
   one-byte transfers. Return type, length and exact bytes. On success
   leave a following sentinel unread. Distinguish absence from NULL
   and empty values. Cover empty collections and extreme indices.

## 2. Safe bounded traversal

1. Share framing with the full walker. Check pair expansion before
   multiplication, TYPE and LEN within the parent, exact exhaustion,
   missing values and malformed later headers even after output.
2. Validate selected keys and members as scalar identities. Cover
   temporal scalars, arbitrary integer widths and UTF-8, illegal
   composite identities and extra path segments. Do not build an
   identity index for projection. Full validation must still reject
   duplicates. Preserve all unrelated path behavior.
3. Descend through nested MAP values, SET and dynamic declarations.
   Keep the selected root ID and absolute offsets in diagnostics.
   Test limits at the boundary and below for depth, work, count and
   output. Exercise cancellation and output failure, release leases
   and tell callers to discard partial output on failure.

## 3. Scaling and verification

1. Generate cases with a multi-megabyte key and a small value and
   vice versa. Select both sides from file and forward input under
   a 128 KiB live budget, 128 materialized bytes and 4096-byte chunks.
   Verify every output byte. Check backed read ranges exclude skipped
   payloads, forward consumption, peak charges and cleanup. Report
   actual observations separately from RSS. Retain DDM-15 rejection
   of an over-budget identity during complete validation.
2. Run strict Make, Release CMake with OpenSSL, Zstd, Deflate and mmap
   enabled and disabled, all CTests and installed consumers. Mutate
   one expected projection in a disposable installed test and show
   that the check detects it. Run the independent 397-case suite,
   lazy, mapped/buffered and large Blob regressions in both builds.
3. Record commands, revisions, observed results and limits. Update
   implementation status, examples and only the verified roadmap
   child. Keep streaming construction open. Synchronize architecture
   references and check them before each English Conventional Commit.

## 4. Delivery and closure

Use an isolated development branch and incremental tested commits.
Check the diff, license scope, release readiness and remote ownership.
Push the verified changes by fast-forward. Verify all jobs for that
exact SHA, compare the accepted goal with remote main, then follow
RULES.md once. Push the GOAL.md-only reset with evidence in the body.
Verify the remote parent, exact idle bytes, clean tree and reset CI.
Mark the native goal complete and stop.

Exclude writer changes, key-based lookup, new format decisions,
companion edits, releases, tags and force pushes.
