# DDM-17 · Stream MAP and SET trees and publish verified files

Start from verified DDM-16 reset adcc88b. The owner requests autonomous
roadmap progression and fast-forward delivery to main. Follow AGENTS.md
and RULES.md. Work on StandardDDM 1.1 requirements 6.1.8.2 and 6.1.8.3.
Use ddm-spec 104b8e5 and ddm-conformance 8821845 read-only.

## Outcome and boundaries

Close the construction gap left after DDM-15 full validation and DDM-16
projection. Allow applications to produce MAP and SET inside streamed
field trees without buffering large ordinary values. Cover measured and
EOF-delimited leaves, sequential output and verified create-only paths.
Keep the existing preorder descriptor and explicit widths. Do not add
wire rules, type codes, ordering requirements, lookup APIs or profiles.
No changes to companion repositories, releases, tags or forced pushes.

## A. Establish the baseline

1. Confirm clean ownership, remote main, prior closure, CI, applicable
   roadmap leaves, architecture, implementation notes and grammar.
2. Reproduce the construction failure with the 45-byte independent
   map-set.md document as the target. Use literal expected bytes.
   Include the STD-VISIT-MAP-PAIR extension and widened duplicate.
3. Review the nested tree planner, scalar transfer, EOF spool,
   publication cleanup and the reader's typed identity rules.

## B. Planning and streaming

1. Treat children as immediate nodes. Require an even number for MAP,
   alternating scalar keys and supported values. Emit pair count for
   MAP and member count for SET. Preserve order and widths. Keep ID
   and dynamic tag rules, checked lengths and existing depth, count,
   node, file and output bounds. Reject invalid shapes before output.
2. Support empty collections, nested values and independent scopes.
   Reject composite identities. Support NULL, BOOL, STRING, BYTES,
   UINT, INT, TIMESTAMP and DURATION as identities. Reuse the reader's
   comparison rules. Never collapse distinct logical types or change
   stored integer widths. Check signed and unsigned extension including
   arbitrary widths. Reject duplicates separately per collection.
3. Budget identity retention before allocation. Enforce configured
   reader allocation and operation limits. Validate UTF-8 and booleans
   in chunks. Preserve cancellation and input errors. Document possible
   partial output to nontransactional sinks and the memory cost.
4. Exercise one-byte transfers, shared measured sources, independent
   EOF inputs, malformed counts, invalid identity lengths, duplicate
   keys and members, resource limits and lease release.

## C. Publication and scale

1. Test both publication entry points. Compare files with the independent
   bytes. Reject duplicate identities without publishing. Verify scratch
   cleanup, fresh retry and occupied destination protection.
2. Generate a multi-megabyte MAP value incrementally. Publish with
   measured and EOF leaves under a 128 KiB live cap and 4096-byte
   transfers. Verify every value byte by projection. Report encoded
   size, temporary usage and library charges separately from RSS.
3. Preserve existing nested stream, full validation, projection and
   noncollection rejection coverage. Keep unrelated writer gaps open.

## D. Verification and closure

1. Run strict Make and Release CMake with OpenSSL, Zstd, Deflate and
   mapping enabled and disabled. Run all CTests, installed consumers,
   397 independent cases per build, lazy, mapped/buffered and large
   Blob checks. Demonstrate a failing altered expectation in a disposable
   installed consumer. Record exact source revisions and procedures.
2. Work on a development branch. Review and commit tested increments
   with English Conventional Commits. Update public guidance, status,
   architecture and narrow verified roadmap children. Check generated
   references before every commit. Review licensing, readiness and diff.
3. Recheck ownership and push by fast-forward. Verify main and every
   delivery job. Compare the accepted GOAL.md with remote bytes before
   closing once under RULES.md. Push only the reset with delivery and
   evidence references in its commit body. Verify parent, remote idle
   bytes, clean tree and all reset CI jobs. Complete DDM-17 and stop.
