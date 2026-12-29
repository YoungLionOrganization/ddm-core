# DDM-12 · Full bounded validation and fresh import of nested fields

Start from verified DDM-11 reset 98e990f. The owner requests autonomous
roadmap progression and fast-forward delivery to main. Follow AGENTS.md
and RULES.md. Address 6.1.8.2 and 6.1.8.3 under 6.1.8. Build on the
DDM-11 selected-path cursor, DDM-09 scalar validation and DDM-04 private
publication. Consult ddm-spec 104b8e5 and ddm-conformance 8821845
read-only. No revision of the existing grammar is authorized.

## Outcome

A C++20 application receiving an already encoded StandardDDM field
root must be able to check every supported nested value under bounded
memory and import exactly one known-size document at a fresh path.
Support backed readers, including indexed lookup configurations, and
forward-only input. Keep the file byte-identical, including metadata,
discriminators and empty values. Never treat success of a selective
lookup as proof that the rest of the document is valid.

## A. Establish independent expectations

1. Check remote main, previous reset, CI, active workers, roadmap,
   architecture, implementation notes, field grammar and independent
   examples. Read existing scan, stream, validation and staging paths.
2. Demonstrate a missing bounded full-validation behavior with a
   focused failing check. Preserve DDM-11 selective lookup of a valid
   leaf next to an invalid sibling. Full validation must reject it.
3. Use nested-values.md LIST/TUPLE and RECORD/UNION bytes and the
   STD-FIELD-001 legacy example. Check dynamic resolution, empty
   composites and explicit NULL, false, empty bytes and empty strings.
   Never derive expected wire bytes from production encoding.

## B. One bounded traversal

1. Provide whole-root validation on an opened reader and on one
   known-size non-seekable stream. Reuse existing frame boundaries,
   registry, dynamic resolution, incremental UTF-8 and scalar checks.
   Traverse LIST, TUPLE, RECORD and UNION and all six supported direct
   scalar types. Reject unsupported stored values explicitly.
2. Validate every sibling and every root frame. Reject duplicate or
   undeclared IDs, malformed lengths, trailing data, missing children,
   invalid BOOL, malformed UTF-8 and invalid dynamic tags. Preserve
   absolute offsets and root field identity. Successful forward reads
   must leave the first byte of the following document untouched.
3. Apply one validation budget across the root. Bound depth, fields,
   work, nodes, bytes, duplicate tracking and transfer allocations.
   Count each root payload extent once for the validation byte limit.
   Test exact and one-below limits, cancellation and lease release.
   Avoid assembly of composite or scalar payloads in memory.
4. Preserve existing direct-only and selective APIs. Document the
   difference between traversal, projection and general validation.

## C. Create-only verified import

1. Stage exactly the declared encoded bytes in the destination parent
   using the existing private lifecycle. Check path, input, output,
   file size and temporary budgets before consuming payloads. Bound
   copy chunks and use one shared context for staging and verification.
2. Close the stage and reopen it for full bounded validation. Only
   then publish at an unused name. Charge encoded output once. Retain
   existing fresh-file durability and collision semantics.
3. Verify exact independent bytes, short input, a malformed unselected
   sibling, invalid destination, cancellation during reopening, exact
   and insufficient storage, collision and retry using fresh input.
   Inspect directory contents and live charges after failures.
4. Exercise a generated multi-megabyte nested document in both input
   modes and through fresh import. Measure actual encoded bytes,
   bounded transfers, live and temporary peaks. Verify the resulting
   file incrementally. Keep library charges separate from process RSS.

## D. Evidence, integration and delivery

1. Run CMake, strict Make and installed consumers. In a disposable
   installed test change one expected result and prove detection.
   Test Release with OpenSSL, Zstd, Deflate and mapping on and off.
   Run 397 independent cases per build and lazy, mapped and large Blob
   regressions. Do not weaken prior checks or provider coverage.
2. Record usage, limits, exact revisions, commands and observed results.
   Synchronize architecture, implementation status and roadmap. Add
   narrow checked children and keep remaining writing work open.
3. Develop incrementally on a branch with English Conventional Commits.
   Check roadmap references before each commit. Review the final diff,
   licensing, readiness, remote ownership and every delivery CI job.
4. Push by normal fast-forward. Verify exact remote main and successful
   CI. Compare the accepted assignment before applying RULES.md once.
   Reset only GOAL.md with delivery evidence in the commit body. Push,
   verify remote idle bytes, parent, clean status and all reset CI.
   Complete DDM-12 in Codex and stop until the next invocation.

Exclude constructing new nested trees, MAP/SET semantics, custom type
dispatch, rewriting existing destinations, companion changes, new wire
decisions, releases, tags and force pushes.
