# Current goal

## DDM-28 · Plan PackedDDM UINT layouts directly from a reader

Start from ddm-core be7c621 after DDM-27. Extend the open optimizer
requirement 8.1.8 through a new leaf 8.1.8.5. DDM-26 provided compressed
list traversal and DDM-27 separated cost queries from output allocation.
Both CLI previews still reserve eight bytes per logical element. A small
RLE document can therefore cause a much larger temporary allocation.
Remove that copy from planning and expose the same capability to library
clients. Keep real output compatible with DDM-27.

### Boundaries and dependencies

Use the existing StandardDDM and PackedDDM list reader and the DDM 1.1
rules in ddm-spec 104b8e5, with ddm-conformance 8821845 as independent
evidence. Preserve logical UINT semantics and the existing narrowing
contract. Introduce no wire ID, feature, version or persisted statistic.
Do not change workload ranking, enable new source profiles, add a new
encoder or alter publication guarantees. Do not publish a release.

### Library acceptance

1. Provide a documented public plan_packed_uint_list for DocumentReader.
   Return the existing PackedUIntPlan or DocumentError, support a maximum
   selected extent and optional explicit candidate. Retain the span API
   and current encoder behavior. Keep selection, checked arithmetic and
   complete cost calculation shared by all three paths.
2. Consume logical values through visit_list. Count adjacent equal values
   as one run regardless of source representation. Retain constant planning
   state beyond ordinary reader storage and per-value scratch. Do not
   materialize a logical list, reserve a count-sized vector or build output.
   Use the reader operation context for cancellation and work. Planning
   must succeed with no output allowance when reader budgets suffice.
3. Match existing optimizer eligibility for standalone Standard and Packed
   lists, including typed empty input. Reject unsupported roots, features,
   non-UINT values and integers that fail machine narrowing. Preserve full
   Packed validation including unused dictionary entries. Propagate reader
   errors and resource failures without returning partial estimates.
4. Compare every candidate, selection and selected size with span planning
   and real emission. Exercise automatic and forced choices, exact and
   one-short limits, unsupported modes, runs, bit packing, dictionaries,
   variable and fixed sources, a wide outlier and metadata transitions.
   Include independent packed-choice values and a wrong-cost negative
   control against installed libraries.

### CLI and resource evidence

5. Use the reader API directly for optimize --dry-run and --explain.
   Maintain DDM-27 labels and output length. Inspect the real destination
   path for compatibility. Compare file-backed previews and real output,
   preserve source bytes and reject malformed inputs in both previews.
6. Demonstrate the removed allocation on a reproducible large compact
   RLE case with a before/after measurement or allocation probe. Include
   a bounded reader test, work exhaustion and cancellation. Describe the
   remaining reader, validation and real-output costs. Do not infer a
   process-wide memory guarantee or a latency improvement.

### Delivery

7. Commit coherent tested increments in English on a development branch.
   Run focused regressions and strict Make. Verify Release builds with
   providers enabled and disabled, installed consumers, independent corpus,
   lazy, mapped, buffered and large Blob checks. Record revisions, commands,
   observed results and limitations in durable documentation. Synchronize
   architecture, roadmap and implementation status for the verified leaf
   only. Check readiness and review the integrated diff.
8. Verify assignment CI and unchanged remote criteria. Deliver by ordinary
   fast-forward to main. Verify all delivery jobs on that revision before
   applying the isolated RULES.md reset. Verify its parent, exact remote
   file and all reset jobs before completing the native goal and stopping.
