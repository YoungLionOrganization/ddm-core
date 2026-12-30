# Current goal

## DDM-40 · Native dictionary and run-length stages (5.1.7.6)

Start at ed6cc19 after DDM-39. Complete the remaining child of 5.1.7.
The ordered pipeline can already preserve prebuilt PackedDDM files
as opaque bytes. It now needs to generate and validate dictionary
references and runs directly from fixed-width slots. Exercise these
stages with and without the existing compression and protection steps.

### Scope and authority

Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only references.
Keep WD-013 open. The inner buffers are process-local. Do not assign
file identifiers, reinterpret PackedDDM modes or change document APIs.
Preserve existing stage meanings, numeric plans, wrapper order and
caller trust boundaries. No new providers, dependencies or release.

### Required behavior

1. Add explicit dictionary and RLE starts to the installed C++20
   pipeline. Each takes a positive width, no interval and a nonempty
   whole number of slots. Accept arbitrary bytes, including zero and
   slots wider than machine integers. Permit the same optional Zstd
   then AES-256-GCM suffix. Reject duplicate, reordered, unknown and
   incompatible stages. Neither start silently selects another codec.
2. Use deterministic first-occurrence dictionary order, exact byte
   identity and zero-based references. Store distinct slots and all
   references together in the inner buffer. Validate every reference,
   including the last, order of first use, uniqueness and complete use.
   Avoid quadratic dictionary scans. Bound temporary metadata by the
   caller element limit and document its cost.
3. Emit maximal adjacent runs with positive counts. Store one complete
   slot and one repeat count per run. Validate the exact total before
   success. Reject zero, overshoot, undershoot and adjacent equal runs.
   Document code width derivation, byte order and buffer boundaries for
   each stage, including the 255/256 transition.
4. Bind the trusted shape to the selected stage, slot width, logical
   count and dictionary or run count. Check all products, sums, extents
   and limits before materialization. Bound work and reject malformed
   shapes without exposing partial output. Preserve the existing
   authentication-before-decompression rule and cover every inner byte.
   Keep explicit provider-unavailable and resource-limit failures.

### Evidence and delivery

5. Start with a failing client. Add exact byte vectors and independent
   malformed controls for both layouts, repeated and unique data,
   wide slots, width transitions, exact and one-short budgets, bad
   metadata, short and extra buffers and invalid stage combinations.
   Test enabled and disabled providers and protected tampering. Retain
   existing frame, delta, bit packing, opaque and descriptor tests.
6. Against each installed library compare at least 100 sequences to
   independent Python dictionary and run enumeration. Check exact
   bytes and inverse results. Include deliberately wrong expectations
   and malformed streams. Distinguish this from file conformance.
7. Run strict Make and Clang checks, ASan and UBSan, enabled and disabled
   Release CTest, installed consumers, independent corpus, lazy, mapped,
   buffered and large Blob suites. Record pins, procedures, results,
   compatibility matrix and limitations in durable evidence.
8. Commit tested increments on a development branch. Update architecture,
   status and roadmap. Close the parent only after checking every child
   and the ordered pipeline contract. Verify reference sync, readiness,
   assignment CI, integrated diff and unchanged criteria. Deliver by
   normal fast-forward to main.
9. Require all delivery jobs at the exact revision before the isolated
   RULES.md reset. Verify remote parent, idle bytes and reset CI before
   completing the native goal. Stop after DDM-40.
