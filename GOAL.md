# DDM-14 · Nested StandardDDM trees from EOF-delimited leaves

Start from the verified DDM-13 reset a6cdd7c. The owner requests
autonomous roadmap progression and normal fast-forward delivery to main.
Follow AGENTS.md and RULES.md. Work on the remaining unknown-length
nested staging requirement of 6.1.8.3 under 6.1.8. Reuse 6.1.8.3.2,
6.1.8.2.4 and 6.1.8.3.4. Consult ddm-spec 104b8e5 and ddm-conformance
8821845 read-only. Preserve the current StandardDDM 1.1 wire contract.

## Outcome

Build new field roots when scalar input lengths become known only at
EOF, including leaves inside RECORD, LIST, TUPLE and UNION and concrete
values under DYNAMIC declarations. Expose forward-only output and
verified create-only publication. Keep explicit widths and the current
preorder representation. Avoid requiring callers to serialize nested
subtrees, seek input streams or hold complete values in memory.

## A. Independent evidence and compatibility

1. Check remote main, previous delivery and reset, open work, CI, rules,
   roadmap, architecture, status, field grammar, source and fixtures.
2. Reproduce the missing behavior before implementation. Pin the exact
   nested-values.md LIST/TUPLE and RECORD/UNION bytes, including the
   nested-only declaration. Add a hand-calculated dynamic example.
   Derive no expected bytes from the production writer.
3. Preserve known-length shared-source writes, direct EOF operations,
   selective path reads and full validation. Do not reinterpret zero
   lengths in any existing API.

## B. Planning, capture and forward output

1. Provide explicit C++20 entry points taking borrowed preorder nodes.
   Each supplied leaf stream ends at EOF. Reject contradictory declared
   lengths, source reuse and malformed topology before capture. Define
   empty input, missing source, NULL, nonempty integers and BOOL rules.
2. Check registry agreement, duplicate IDs, types, counts, depth, node
   limits, widths and minimum encoded size before consuming input.
   Reuse the DDM-13 planner. Reject a missing scratch location safely.
3. Capture all values in traversal order into a single private spool.
   Bound temporary extent and charge metadata, transfer scratch, input
   and work to the same context. Support non-seekable input, clean EOF
   with exception masks, a partial last read and exact chunk boundaries.
   Reject failed I/O and respect cancellation and exhausted budgets.
4. Replay with actual lengths using the ordinary tree writer. Check
   enclosing length growth again. Reject width and final output limit
   failures before emitting a prefix. Preserve TYPE, ID and LEN rules
   and exact bytes, including embedded NUL and split UTF-8. Verify
   scalar rejection and sink errors. Document partial external output.

## C. Verified fresh files and scale

1. Place the spool and encoded stage in the controlled destination
   parent. Account for simultaneous usage. Finish and reopen the
   document and verify every supported value before fresh publication.
   Never replace a destination. Reserve final encoded output once.
2. Test exact temporary and output limits, one below each, malformed
   last leaves, failed reads, cancellation during verification and
   retry with fresh streams. Inspect scratch contents and live leases
   after failures. Check exact independent bytes after collision.
3. Generate a multi-megabyte unknown-size nested value incrementally.
   Verify every byte via bounded path extraction. Report encoded size,
   largest transfer, temporary and live allocation peaks under a small
   fixed cap. Distinguish operation accounting from process RSS.

## D. Verification and completion

1. Exercise CMake, strict Make, installed headers and a disposable
   one-byte expected-output mutation. Run Release builds with OpenSSL,
   Zstd, Deflate and mapping enabled and disabled. Run all CTests and
   installed consumers, 397 independent cases per build, lazy, mapped
   and large Blob regressions. Preserve every preceding check.
2. Record public usage, limitations, exact revisions, commands and
   observed results. Update implementation status, architecture and
   roadmap with a narrow tested child. Keep broader open work visible.
3. Use incremental English Conventional Commits on a development branch.
   Check roadmap references before each commit. Review licensing,
   readiness, final diff, remote ownership and every delivery job.
4. Push by normal fast-forward. Verify remote main and delivery CI.
   Compare the accepted assignment byte for byte before applying
   RULES.md once. Reset only GOAL.md with delivery evidence in the
   commit body. Verify remote reset, parent, clean status and reset CI.
   Complete DDM-14 in Codex and stop until the next invocation.

Exclude MAP and SET, automatic width selection, mixed length conventions,
new wire decisions, companion edits, releases, tags and force pushes.
