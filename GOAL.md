# DDM-10 · Unknown-length StandardDDM scalar sources

The owner requests autonomous roadmap progression and fast-forward
delivery to main. Start from verified DDM-09 reset c7eaa72. Follow
AGENTS.md and RULES.md. Work on 6.1.8.3 under 6.1.8, using the bounded
transfer and verified publication paths of 6.1.8.2.1 and 6.1.8.3.1.
Keep companion repositories read-only. Consult ddm-spec 104b8e5 and
ddm-conformance 8821845 for the existing grammar and independent bytes.

## Outcome

Allow an application to produce a StandardDDM 1.1 field root from
several independent binary streams whose lengths become known only
at EOF. Support both a forward-only output and create-only verified
publication. Bound live memory, limit scratch storage, and preserve
the same registry and payload bytes as the declared-length writer.
Retain existing APIs, including their ability to share an input and
leave following data unread. No new format decision is required.

## A. Pin behavior before implementation

1. Inspect branch, remote main, delivery, CI, open work, priorities,
   architecture, status, format, fixtures, writer, checked stream I/O,
   operation budgets and private file lifecycle. Verify idle ownership.
2. Reproduce the inability to supply unknown lengths with a focused
   failing case. Reuse the independently calculated 42-byte streamed
   BYTES example and the DDM-09 mixed 68-byte expectation. Keep the
   expected bytes independent of production output.
3. Cover a forward source and sink with no seek support, a final short
   read, an empty field, exact chunk boundary and an EOF exception mask.
   Exercise embedded zero and multibyte UTF-8 crossing a chunk boundary.

## B. Bounded capture and replay

1. Expose C++20 declarations for EOF-delimited sources in registry
   order. Specify stream ownership, binary mode, validity requirements,
   consumption after errors and the caller-controlled scratch location.
2. Reject duplicate IDs, bad names, unsupported types and excessive
   counts before reading any source. Reject invalid destination paths.
   Preserve the distinction between clean EOF and failed I/O.
3. Use one private payload spool for all fields. Avoid per-field file
   descriptors and payload-sized allocations. Record actual lengths
   with checked arithmetic. Enforce an explicit finite output ceiling
   and shared operation limits, including allocation, work, input and
   temporary storage. Bound reads when a budget is exhausted.
4. Validate STRING, BYTES, BOOL, INT, UINT and NULL with the existing
   scalar rules. Preserve wide integers and false. Reject invalid
   lengths and malformed UTF-8, including a truncated last character.
   Supply field identity on capture failures where available.
5. Replay through the existing width planner and encoder. Emit no new
   trailer or repeated TYPE. Verify length-width growth and field ID
   growth. Never seek the source or external output. Direct callers
   must discard partial output after a late transfer error.

## C. Verified file publication

1. Place scratch data beside the destination. Share the supplied
   context with the existing private document stage and full scalar
   verification. Account for simultaneous payload and document files.
   Charge final encoded output once. Keep the original path intact
   on collision and clean temporary names on success and failure.
2. Check exact temporary and output limits and one byte below each.
   Reject a throwing input, invalid last field, output failure and
   cancellation. Check scratch contents and live leases on failure.
   Reuse the destination successfully with fresh sources on retry.
3. Generate a multi-megabyte payload without holding its contents in
   memory. Verify extracted bytes incrementally, record encoded size,
   peak live library charges, scratch peak and maximum read size. Run
   under a small fixed live budget and distinguish charges from RSS.

## D. Integration and evidence

1. Exercise the new API through CMake, strict Make and installed headers.
   In a disposable installed test change one expected byte and demonstrate
   detection. Keep DDM-09 declared-length regression coverage intact.
2. Run Release builds with OpenSSL, Zstd, Deflate and mapping enabled
   and disabled, all CTests and installed consumers, 397 independent
   cases per build, lazy, mapped and large Blob regressions. Record
   revisions, environment, reproduction commands and results.
3. Document a compilable example, error and budget semantics and scope.
   Update implementation status and synchronize architecture and roadmap
   with a narrow tested child. Leave broader nested work open.
4. Commit tested increments in English on a development branch. Check
   roadmap references before each commit. Review changes, licensing,
   readiness, remote ownership and CI. Deliver by normal fast-forward.
5. Verify every delivery job on the correct main revision. Compare
   remote GOAL.md to the accepted assignment. Apply RULES.md once,
   reset only GOAL.md, include evidence in the commit body and push.
   Verify remote reset bytes, parent, clean status and every reset job.
   Complete DDM-10 in Codex and stop until the next invocation.

Exclude nested values, dynamic dispatch, arbitrary stream delimiters,
schema changes, release publication, new tags and force pushes.
