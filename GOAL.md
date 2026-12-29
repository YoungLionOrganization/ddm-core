# DDM-18 · Bit-preserving numeric streams in StandardDDM 1.1

Resume from verified DDM-17 reset 0d7f224. The owner explicitly requests
autonomous roadmap selection and fast-forward delivery on main. Follow
AGENTS.md and RULES.md. Address numeric leaves in 6.1.8.2 and 6.1.8.3.
Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only inputs.

## Outcome

The independent scalar-values.md document must be readable, verifiable,
constructible and importable through bounded field-tree operations.
Support FLOAT, DECIMAL, TIMESTAMP and DURATION without host arithmetic,
conversion or loss of stored bytes. Share incremental validation across
the reader and writer. Reuse the public APIs, operation budgets, EOF
capture and verified publication paths. Preserve existing 1.0 behavior.

## A. Scope and reproducible failure

1. Review current main, prior CI and reset, ownership, history, roadmap,
   architecture, current status, 1.1 scalar grammar, ordinary validator
   and streaming call sites. Reproduce failure on the independent vector.
2. Pin the bytes and malformed successors independently of production
   encoding. Compare full and selected outcomes with ordinary validation.
3. Do not alter wire rules, change canonical arithmetic, allow FLOAT or
   DECIMAL identities, add new profiles or modify companion repositories.

## B. Numeric traversal and validation

1. Read direct fields and nested leaves in indexed and unindexed memory,
   files and forward-only streams. Check exact type and length, sentinel
   preservation, one-byte transfers and skip behavior on malformed siblings.
2. Admit exactly four and eight FLOAT bytes. Preserve signed zero,
   subnormal, infinity and NaN representations verbatim. Require nonempty
   arbitrary-width signed temporal payloads. Preserve sign extension.
3. Validate DECIMAL as exactly two nonempty signed byte strings, each
   preceded by a document LENGTH_WIDTH count. Support split 1–8 byte
   counters and split payloads. Check remaining extent before advancing.
   Reject zero, truncated and oversized parts, missing headers and extra
   bytes. Give useful absolute offsets and root IDs. Never buffer a whole
   coefficient, exponent or enclosing collection for numeric validation.
4. Cover nested and dynamic contexts, invalid widths, resource failures
   and continued rejection of invalid MAP keys and SET members. Preserve
   strict BYTES-only behavior. Keep full and selective validation distinct.

## C. Construction, storage and scale

1. Accept all four types in explicit-width streamed trees, including
   independent EOF leaves. Use known widths when checking the two inner
   DECIMAL counts. Direct auto-width writers may accept FLOAT and temporal
   sources. Keep raw DECIMAL out of auto-width writing because its inner
   counts depend on metadata width. Document the explicit alternative.
2. Verify exact output against the independent vector. Exercise measured
   and EOF paths, verified import, private staging, malformed late content,
   scratch cleanup, retry and destination collision. Document possible
   prefixes from external sinks on failure.
3. Generate a multi-megabyte DECIMAL incrementally. Validate, publish and
   project under a 128 KiB live cap with at most 4096 bytes per transfer.
   Check every payload byte. Record encoded size, peak library charges
   and scratch storage separately from RSS. Check lease release.

## D. Evidence and closure

1. Run strict Make, CMake Release with OpenSSL, Zstd, Deflate and mapping
   enabled and disabled, all CTests and installed consumers. Demonstrate
   detection of an altered expected numeric result in a disposable copy.
   Run 397 independent cases per build, lazy, mapped and buffered checks
   and large Blob regressions. Preserve the existing stream test suites.
2. Work on a development branch with incremental tested English Conventional
   Commits. Record revisions, commands, usage, measurements and limitations.
   Update implementation status and narrow verified roadmap children.
   Check generated architecture references before every commit.
3. Review licensing, readiness, final diff and remote ownership. Deliver
   by normal fast-forward and verify all jobs at that exact remote SHA.
   Compare accepted goal bytes before closing once under RULES.md. Push
   only the reset with evidence in its body. Verify parent, idle bytes,
   clean tree and all reset CI jobs. Mark DDM-18 complete and stop.
   Do not publish a release, tag or force push.
