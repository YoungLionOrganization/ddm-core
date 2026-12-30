# Current goal

## DDM-37 · Checked encoding descriptors and operation matrix

Start at cd00012 after the DDM-36 reset. Complete 5.1.7.1. Before
ordering transforms, callers need a single way to inspect the existing
binary helpers, distinguish payload bytes from required context and
check whether a requested operation exists. Provide executable checks
that agree with those helpers, including malformed and oversized plans.

### Authority and boundaries

Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only references.
Keep all identifiers and parameters in process. WD-013 is open. Preserve
existing public plan layouts, operation contracts, file modes and bytes.
No persisted registry, transform execution pipeline, new codec, implicit
provider activation, release, dependency or companion change. Keep 5.1.7,
5.1.7.4 and 5.1.7.5 open.

### Required behavior

1. Expose installed allocation-free C++20 descriptor construction from
   typed parameters for packed UINT, integer frame, first and second
   differences, unsigned VARINT, signed ZigZag VARINT, block anchor and
   previous-entry front coding. Reuse existing plans and arithmetic.
   Keep the order, physical width, restart policy and other relevant
   parameters available. Distinguish all eight algorithm identities.
2. Report revision, element count, logical bytes, primary payload bytes,
   context type and separate context extents, total stored bytes and
   peak caller scratch required by the supported readers. Include the
   native prefix record array in stored bytes but exclude plan objects,
   spare capacity and scratch. Document exactly what each size measures.
3. Check shape consistency without allocating or reading payloads.
   Check positive widths, enum values, revisions, restart intervals,
   packed products, frame dimensions, delta extents, VARINT length
   bounds and prefix totals. Reject unrepresentable products and sums,
   including aggregate storage overflow. Preserve legitimate empty
   sequences for helpers that accept them and wide slot dimensions.
4. Define an explicit supported-operation matrix for estimate, encode,
   whole decode, full validation, indexed get and iteration. Reflect
   actual standalone operations only. Unknown operations and unknown
   identities must fail closed. Never advertise whole validation based
   solely on a single indexed read. Document every supported mapping.
5. Provide a checked preflight for caller-supplied descriptors. Recompute
   metadata from typed parameters, reject inconsistent identity, revision,
   sizes and context, reject unsupported operations and apply independent
   limits for count, logical bytes, stored bytes and operation scratch.
   Accept exact limits. Distinguish invalid metadata, overflow and budget
   errors. State why this check cannot authenticate or validate contents.

### Acceptance and handoff

6. Begin with a failing client. Compare descriptors against actual
   plans, packed outputs and read operations. Exercise all 48 matrix
   cells and unknown values. Cover empty inputs, wide values, partial
   blocks, boundary dimensions, forged metadata, wrong versions, bad
   orders, context mismatches and exact and one-short budgets.
7. Against installed libraries, compare at least 100 shapes across
   the eight identities with independently computed Python dimensions.
   Require a deliberately incorrect expected result to fail. Separate
   arithmetic evidence from unchanged file format conformance.
8. Run strict Make, strict Clang compilation, binary ASan and UBSan,
   Release CTest and installed consumers in both provider configurations,
   independent corpus, lazy, mapped, buffered and large Blob suites.
   Record pins, commands, observed results and limitations.
9. Commit tested increments on a development branch. Update status,
   evidence, architecture and the proven leaf. Verify roadmap sync,
   readiness, assignment CI, integrated diff and remote criteria before
   fast-forward delivery to main.
10. Require all delivery jobs on the exact revision before the isolated
    RULES.md reset. Verify remote parent, idle bytes and reset CI before
    completing the native goal and stopping this run.
