# Current goal

## DDM-27 · Plan PackedDDM UINT output before allocating it

Work in ddm-core from caab2b7, under 8.1.8, new leaf 8.1.8.4.
DDM-26 removed intermediate fields from optimizer collection. A size
query still builds the entire document and the CLI reports a variable
winner as bit-packed. Make exact planning independently useful to callers
with constrained output memory and make both CLI previews trustworthy.

### Inputs and compatibility

Use the existing DDM 1.1 list formats and pinned ddm-spec 104b8e5 and
ddm-conformance 8821845. Review the independent packed-choice fixture.
Keep the single UINT type, current machine-width input, optional feature
framing, exact emission order and all existing validation. Preserve the
encoder signature and automatic selection policy. No format additions,
dictionary writer, release, version change or new dependency. Keep
broader workload, latency and other candidate decisions open.

### Library acceptance

1. Expose a public plan_packed_uint function and a selected byte count
   on PackedUIntPlan. Accept the same values, byte cap, features, context
   and optional forced layout as encode_packed_uint. Return structured
   errors and all four complete candidate costs on success.
2. Share measurement and selection with emission. Accumulate run counts,
   maximum width and variable and RLE costs in one traversal with constant
   auxiliary state for the values. Include header, feature and metadata
   bytes, run descriptors and rounded bit payload. Keep checked arithmetic,
   fixed empty default and existing tie precedence. Reject unknown requests.
3. Apply the cap to the selected layout, even if a smaller alternative
   would fit. Respect cancellation and work limits. Planning must neither
   allocate a document buffer nor charge output. Keep allocation and
   output accounting on actual encoding. Demonstrate this distinction
   under zero live and output allowances on a large input.
4. Check the independent four costs and selected length against emitted
   bytes for all requests. Cover empty, ties, runs, padding, a 64-bit
   outlier, 255/256 count transition, feature overhead, invalid features,
   exact and short caps, cancellation and insufficient work. Exercise the
   installed interface with a deliberately wrong control as well.

### Optimizer acceptance

5. Reproduce the variable label defect. Route dry-run and explain through
   the cost API after normal input validation. Real file output must still
   encode and publish atomically. Preserve rejection of malformed unused
   dictionary entries. Do not change supported source types.
6. Report all four byte estimates, correct selected name and exact final
   length. Compare previews with each other and with real output, including
   a variable winner whose emitted mode and extent are independently
   checked. Confirm previews preserve source data. Document remaining input
   memory use and avoid unmeasured speed or whole-process memory claims.

### Verification and handoff

7. Run focused regressions, strict Make document tests, Release CTest and
   installed consumers with providers enabled and disabled, independent
   corpus and lazy, mapped, buffered and large Blob adapter checks. Record
   commands, tested revision, fixture pins, results and limits outside this
   file. Update implementation status and only the demonstrated roadmap
   leaf with synchronized architecture references. Check readiness.
8. Commit tested increments on a branch. Verify accepted criteria and
   remote ownership before normal fast-forward delivery to main. Require
   successful assignment and delivery CI, then follow RULES.md for the
   isolated reset with evidence. Confirm remote parent, exact idle file and
   reset CI before completing the native goal and stopping this run.
