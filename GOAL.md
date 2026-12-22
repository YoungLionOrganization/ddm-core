# DDM-01 · Finish bounded lazy access across DDM

**Status** — Active

This is the only coordinating Codex goal for DDM-01. Read the three linked supporting goals before implementation. Pin compatible revisions across repositories and record each result separately. Never infer a new wire decision from a working implementation.

## Required outcomes

1. **Establish expected behavior.** Use [ddm-spec](https://github.com/YoungLionOrganization/ddm-spec/blob/main/GOAL.md) DDM-01-S and [ddm-conformance](https://github.com/YoungLionOrganization/ddm-conformance/blob/main/GOAL.md) DDM-01-C to define observable outcomes and independent fixtures before relying on core output. Keep approved semantics separate from proposals.
2. **Resolve only on demand (10.3.3.1).** Implement explicit-context section and reference resolution without materializing the nested tree. Cover missing references, cycles, invalid extents, cancellation and budget exhaustion. Show that an unrelated malformed later value does not silently turn a successful lookup into a full validation claim.
3. **Implement bounded views (10.3.3.2).** Cover nested records, record sequences, collections and blobs. Trace touched ranges and decoded bytes. Verify boundaries, empty views, out-of-range access, source lifetime and equality with eager results on valid fixtures.
4. **Complete cache behavior (10.3.3.3).** Account for registry/schema metadata, section descriptors and resolved values under shared budgets. Exercise eviction with retained views, context changes and invalidation. Compare cold and warm read counts and retained/peak bytes. Rerun existing chunk, iterator, cancellation and checkpoint regressions.
5. **Verify integrations.** Run the independent cases on the exact delivered core revision. Complete [ddm-runtime](https://github.com/YoungLionOrganization/ddm-runtime/blob/main/GOAL.md) DDM-01-R separation checks. Record the compatible revision set, commands, results and any still-open specification decisions. Do not start ddm-db or unrelated profiles.

## Completion

Deliver all four scoped results on their respective main branches. Recheck the compatible set before resetting DDM-01-S, DDM-01-C and DDM-01-R individually, then reset DDM-01 last. On resume use each matching reset commit to recover evidence. A missing repository or unverified dependency keeps the coordinator open.

Follow [RULES.md](RULES.md) for evidence, interruption and reset. Only the listed outcomes are in scope. [ROADMAP.md](ROADMAP.md) supplies the detailed contracts.
