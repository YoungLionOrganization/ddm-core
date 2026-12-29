# DDM-13 · Stream newly constructed nested StandardDDM field roots

Start from verified DDM-12 reset 83a355f. The owner requests autonomous
roadmap progression and normal fast-forward delivery to main. Follow
AGENTS.md and RULES.md. Work on 6.1.8.2 and 6.1.8.3 under 6.1.8 using
DDM-09 scalar transfer, DDM-11 path selection and DDM-12 verification.
Consult ddm-spec 104b8e5 and ddm-conformance 8821845 read-only.
Keep the existing StandardDDM 1.1 wire grammar and explicit metadata
width contract. No new format decisions or companion repository edits.

## Outcome

Allow a C++20 application to compose a new StandardDDM field root
from field declarations, structural metadata and known-length scalar
streams. Avoid preparing serialized subtrees in memory. Support
forward-only output and verified create-only publication. Preserve
all scalar bytes, the difference between absence and explicit NULL,
empty scalar and composite values, and distinct LIST and TUPLE types.

## A. Establish independent expectations

1. Inspect remote main, active work, CI, roadmap, architecture,
   implementation status, registry encoding, transfer and staging.
   Compare ordinary nested encoding with direct scalar streaming.
2. Reproduce the missing nested streaming behavior in a focused test.
   Use exact nested-values.md examples for both LIST/TUPLE and
   RECORD/UNION. Include the nested-only registry declaration.
   Never derive expected bytes from the writer being tested.
3. Include a separately calculated dynamic example. Confirm that
   a registered static field has no extra TYPE and a dynamic value
   carries exactly one discriminator within its LEN. Check existing
   DDM-11 extraction and DDM-12 validation on the result.

## B. Checked planning before external effects

1. Expose a documented non-owning description of nested values in
   preorder. Keep root and RECORD field IDs separate from positional
   values. Resolve field types against the supplied document registry.
2. Accept RECORD, LIST, TUPLE, single-member UNION and dynamic field
   declarations with concrete values. Reuse STRING, BYTES, INT, UINT,
   BOOL and NULL semantics. Support shared binary sources in traversal
   order. Keep explicit widths for nested framing.
3. Check declaration validity, registry duplicates, field presence,
   type agreement, duplicate IDs per record, arity, missing children,
   scalar lengths, depth, node count and unsupported values. Bound
   recursion even with raised caller limits. Validate ID, TYPE, count,
   LEN and total size with checked arithmetic including outer growth.
4. Reject malformed metadata, unrepresentable widths, overflow and
   insufficient output limits before taking input or emitting a prefix.
   Charge plan storage and transfer buffers to the shared operation
   context. Bound planning by metadata size rather than payload size.
5. Write frames without seeking or backpatching. Consume exactly the
   declared input per leaf. Reuse incremental validation across chunk
   boundaries. Exercise short input, invalid final UTF-8, BOOL errors,
   output failure and cancellation. Document partial stream output.

## C. Private staging and verification

1. Use existing private staging and reserve the complete encoded
   temporary extent before reading leaves. Finish and reopen the
   stage and verify all nested fields through DDM-12 before committing
   to a fresh name. Share budgets and charge encoded output once.
2. Test exact storage and output limits and one below. Check clean
   rejection for invalid values, verification denial and cancellation,
   preserve occupied destinations and retry from fresh sources.
   Inspect scratch contents and live charges after failures.
3. Generate a multi-megabyte leaf without holding it in memory.
   Verify its complete contents via bounded path extraction. Record
   encoded size, transfer bounds, temporary and live allocation peaks
   under a small fixed cap. Distinguish library charges from RSS.

## D. Evidence and completion

1. Exercise CMake, strict Make, installed headers and a disposable
   one-byte expected-output mutation. Run Release builds with OpenSSL,
   Zstd, Deflate and mapping on and off. Run all CTests and installed
   consumers, 397 independent cases per build, lazy, mapped and large
   Blob regressions. Preserve earlier DDM behavior.
2. Document reproducible usage, constraints, exact revisions, commands
   and results. Update implementation status and synchronize architecture
   and roadmap. Check narrow verified leaves only. Keep remaining work
   on unsupported nested forms open.
3. Commit tested increments in English on a development branch. Check
   roadmap references before each commit. Review diff, licensing,
   readiness and remote assignment. Deliver by normal fast-forward.
4. Verify every required CI job against the delivered SHA. Compare
   accepted and remote GOAL.md before the RULES.md reset. Reset only
   GOAL.md once with evidence in the commit body. Verify remote parent,
   idle bytes, clean tree and reset CI. Complete DDM-13 and stop.

Exclude MAP, SET, custom types, unknown-length nested sources, automatic
width selection, in-place editing, new tags, releases and force pushes.
