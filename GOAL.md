# DDM-11 · Bounded scalar extraction through nested StandardDDM paths

The owner requests autonomous roadmap progression and fast-forward
delivery to main. Start from verified DDM-10 reset b825649. Follow
AGENTS.md and RULES.md. Scope this assignment to the reader side of
6.1.8.2 under 6.1.8. Build on direct scalar transfers (6.1.8.2.1),
the ordinary nested lookup rules and the checked frame scanner.
Consult ddm-spec 104b8e5 and ddm-conformance 8821845 read-only.

## Application outcome

Let C++20 applications stream one direct scalar leaf inside StandardDDM
1.1 field-root composites. Accept a root field ID and a sequence of
unsigned path components. Use a field ID in RECORD and zero-based
positions in LIST, TUPLE and UNION. Resolve a DYNAMIC declaration
transparently where the grammar permits. Preserve the declared root ID
for diagnostics and report the selected scalar type and actual byte
length, distinguishing absence, explicit NULL, false and empty values.
Support backed readers with or without a root index and a single pass
over a non-seekable source of known total size.

## A. Pin the gap

1. Check remote main, recent goals, CI, open work, architecture,
   implementation status and current writer and reader capabilities.
   Compare scalar streams with existing field paths and nested views.
2. Reproduce the missing streaming behavior with a focused failing test.
   Use the independent nested-values.md LIST/TUPLE and RECORD/UNION
   examples and dynamic-field.md. Preserve the exact bytes, offsets
   and logical expectations. Include a one-byte negative control in
   a disposable installed consumer.
3. Keep the old direct scalar and BYTES contracts. Do not activate
   new types or infer a new on-disk representation.

## B. Traverse checked extents

1. Check each count, ID, TYPE, LEN and child extent against its own
   enclosing boundary before reading it. Resolve RECORD declarations
   from the document registry. Detect undeclared and duplicate IDs
   within each traversed record, including after a match.
2. Visit all direct frames at every selected composite level, verifying
   exact consumption. Do not descend into skipped subtrees or validate
   their payload semantics. Distinguish absence from applying a path to
   a scalar. Reject unsupported final composites and invalid dynamic
   discriminators. Keep dynamic TYPE bytes out of the extracted value.
3. Apply DDM-09 incremental rules to STRING, BYTES, INT, UINT, BOOL and
   NULL without narrowing or assembling a value. Preserve useful root
   identity and absolute errors on malformed framing and invalid values.
4. A forward call must consume one entire document on success even on
   a miss. Check trailing root frames. Leave any following bytes unread.
   Check output errors and document when callers must discard a prefix.
   Backed reads must skip untouched payload extents without copying them.

## C. Safety and evidence

1. Enforce configured depth, field count, traversal work, shared
   operation budgets and cancellation. Bound traversal depth even
   when a caller raises limits. Account for duplicate detection and
   transfer buffers and release temporary charges on failure.
2. Test missing root and child, one-byte transfers, late malformed
   siblings, nested truncation with bytes remaining outside the parent,
   unsupported paths, cancellation, exact and one-below budgets and
   sink failure. Verify forward and indexed agreement.
3. Generate a multi-megabyte file incrementally with a large skipped
   sibling and selected leaf. Use a small fixed live allocation cap.
   Verify every extracted byte without materializing the output.
   Measure encoded size, backed reads, transfer bounds and peak library
   charges. Separate library accounting from process memory.

## D. Integration and closure

1. Exercise CMake, strict Make and installed consumers. Run Release
   builds with OpenSSL, Zstd, Deflate and mapping enabled and disabled.
   Verify all tests, 397 independent cases per configuration, lazy,
   mapped and large Blob regressions. Preserve earlier DDM coverage.
2. Document compilable usage, limits, errors, exact revisions, commands,
   results and remaining scope. Add a tested child to architecture and
   roadmap, keep broader parent work open and update implementation status.
3. Use incremental English Conventional Commits on a development branch.
   Check roadmap references before each commit. Review licensing, release
   readiness, changes and remote ownership. Deliver by fast-forward.
4. Verify all main CI jobs at the exact delivered revision. Recheck the
   remote assignment against the accepted bytes before applying RULES.md.
   Reset only GOAL.md once with evidence in the commit body. Verify
   remote reset, parent, clean tree and all reset CI. Complete DDM-11
   in Codex and stop until the next invocation.

Nested writing, MAP and SET traversal, custom type dispatch, cross-profile
navigation, companion changes, release publication and force pushes are
outside this assignment.
