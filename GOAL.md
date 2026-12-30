# Current goal

## DDM-38 · Physical descriptors for SMALL_INLINE, sparse and tiled storage

Start at 0e9152b after DDM-37. Complete 5.1.7.4 with a concrete,
executable contract. Callers should be able to measure a physical
layout, verify its context and locate a raw byte range without having
to select a profile or assign a logical interpretation to the bytes.

### Scope and authority

Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only references.
Keep WD-013 open. These descriptors are local to memory. Preserve the
existing encoding variant, ABI of existing plans and file formats.
Do not assign wire IDs, change SchemaDDM capacity or overflow, infer
NULL, MISSING or defaults, add a pipeline or publish a release.
Leave 5.1.7, 5.1.7.5 and reusable mutation policies open.

### Contract

1. Provide installed C++20 noexcept, allocation-free typed parameters
   and a shared checked interface for all three physical arrangements.
   Reject unsupported revisions. Reuse the checked arithmetic and
   EncodingLimits introduced or used by DDM-37. Report logical slot
   count, logical bytes, payload bytes, context bytes and total storage.
   Document ownership, native metadata, scratch and validation costs.
2. SMALL_INLINE uses positive uniform capacity and a native length per
   slot. Check each length and preserve zero-length slots as stored
   entries. Return only the occupied prefix, excluding spare capacity.
   No overflow tail or assumption about unused bytes.
3. Sparse uses a logical count, positive fixed width and strictly
   increasing native ordinals for physically stored slots. Validate
   all indices, including the final one, before returning a range.
   A gap has no physical extent and conveys no logical state. Count
   dense logical size separately from actual payload and index bytes.
4. Tiled uses a rectangular grid of fixed-width cells, positive tile
   dimensions and compact row-major tiles with row-major cells. Clip
   bottom and right edges without padding. Resolve logical row-major
   ordinals even for oversized tiles, degenerate grids and partial
   corners. Avoid overflow in edge and offset arithmetic.
5. Reject unrepresentable sizes and totals, malformed contexts,
   truncated or extra payloads and absent ordinals. Enforce caller
   count and storage budgets before metadata walks, and logical byte
   limits before success. Do not read payload contents. Return explicit
   errors and distinguish an empty stored range from a sparse gap.
   Specify whether each query scans the whole context.

### Evidence and delivery

6. Start with a failing client. Test dimensions, actual byte ranges,
   empty cases, partial edge tiles, malformed metadata, duplicate and
   descending indices, count and width boundaries, arithmetic overflow,
   unknown revisions and exact and short limits. Show full coverage
   without overlaps for compact grids. Retain existing matrix tests.
7. Against both installed libraries, check at least 100 layouts with
   independent Python arithmetic across all families. Compare every
   ordinal with a reference enumeration, including clipped tiles,
   and detect an intentionally wrong expectation. Keep local arithmetic
   evidence separate from unchanged file conformance.
8. Run strict Make, strict Clang compilation, binary ASan and UBSan,
   Release CTest and installed consumers with providers on and off,
   independent corpus, lazy, mapped, buffered and large Blob checks.
   Record revisions, procedures, results and limitations.
9. Commit tested increments on a development branch. Update evidence,
   status, architecture and the verified leaf. Check reference sync,
   readiness, assignment CI, integrated diff and unchanged remote goal.
   Deliver by ordinary fast-forward to main.
10. Verify all jobs on the exact delivery before the isolated RULES.md
    reset. Verify its parent, remote idle bytes and all reset jobs.
    Complete the native goal and stop this run.
