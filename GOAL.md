# DDM-06 · Dependency-aware ContainerDDM extraction

Active priority for ddm-core. The owner requests delivery to main.
Start at the DDM-05 reset 2641b0f. Follow AGENTS.md and RULES.md.
Use ddm-spec 104b8e5 and ddm-conformance 8821845 read-only.
Work on ROADMAP 4.3.5, 4.3.6.1 and 4.3.6.3 within the existing
immediate-container section-root grammar (4.3.1–2 and 9.1).
Keep the assignment available in Git history when closing it.

## Outcome for applications

A caller needs to export part of a container without silently breaking
references. Given immutable container bytes and a set of section IDs,
explain which sections the export needs, how they depend on one another,
which sections move and how large the resulting file will be. Let callers
choose between including transitive dependencies and requiring their
selection to be complete. Return a verified, self-contained ContainerDDM
or publish it through the existing fresh-snapshot API. A dry run must
leave storage untouched. A failed request must never overwrite data.

Preserve stable section IDs even when their byte offsets change. Keep
local declarations, widths, logical types, raw presence and defaults,
nested scopes and opaque optional bytes together with their owners.
No new wire rules, object IDs, alias rules or automatic external access.

## A. Baseline and independent expectations

1. Check the remote baseline, current goal, reviews, prior delivery,
   roadmap, architecture, versioned decisions, implementation notes,
   parser, directory writer, publication APIs and applicable fixtures.
2. Demonstrate the missing operation with a focused failing test. Start
   from the independent Standard field example and hand-computed directory
   and reference bytes. Pin both a source and an expected smaller file.
   Derive offsets, lengths and edges independently of the writer.
3. Show why copying a single raw section cannot provide the requested
   result. Prove that the valid parent resolves the dependency and that
   an omitted target fails. Change one expected byte in a disposable
   test copy and require the oracle to catch it.
4. Keep the reviewed external corpus unchanged. Distinguish independent
   byte checks, locally constructed stress cases and platform CI.

## B. Reference discovery and validation (4.3.5)

1. Use the existing reader and its actual REFERENCE decoder. Do not
   search for byte patterns or implement a second value grammar.
   Check the complete source, including unselected known sections,
   before returning a successful plan. Preserve normal validation.
2. Expose deterministic directed edges between immediate section IDs.
   A repeated reference must produce one dependency for the pair.
   Keep self-edges. Handle forward and backward edges, chains, shared
   targets, disconnected sections and cycles without following references
   recursively. Never substitute a physical offset for a section ID.
3. Exercise direct and nested values and a multi-byte REF_WIDTH. Include
   an inner container reusing an outer numeric ID. Its references must
   stay inside the nested scope. Carry the nested container unchanged.
4. Reject malformed extents, duplicate directory IDs, missing targets
   and references to unknown profiles. Retain useful diagnostics such
   as the section chain where the decoder supplies it. Distinguish these
   errors from invalid caller selections and incomplete strict requests.
5. Define an explicit policy for opaque optional sections. They can be
   selected for byte-preserving export. Never infer outgoing edges from
   their bytes. Refuse unknown required sections and unsupported encrypted
   relocation. No implicit key discovery or external resolution.

## C. Bounded selection and relocation (4.3.6.1 and 4.3.6.3)

1. Provide a public C++20 planning interface, options, documented ownership
   and a deterministic report. Include source and result sizes, dependency
   information and source/target extents for retained sections. Distinguish
   caller-selected roots from automatically included dependencies.
2. Validate the selection. Reject empty requests, duplicate IDs and absent
   IDs. An explicit strict policy refuses any omitted dependency. Default
   closure follows all reachable targets exactly once. Input root order
   must not change the export. Keep source directory order on output.
3. Make active traversal iterative. Use checked arithmetic for plan storage,
   index bounds, edge collection, staging and output. Include budgets for
   graph growth, work and cancellation. Limit repeated references as well
   as unique dependencies. Share the OperationContext across phases.
4. Keep owned report storage charged for its lifetime. Bound temporary
   storage, release leases on failure and document what the measurement
   covers. Test exact limits, one below, canceled work and cleanup.
5. Use a multi-thousand-section chain to demonstrate bounded stack use.
   Report section count, dependency count, input/output bytes, measured
   work and peak charged allocation on the tested platform.

## D. Verify and deliver the subset

1. Use the existing container writer or mutation path. Preserve retained
   entry flags, profile IDs, raw child bytes and compatible optional
   envelopes. Carry entire local registries and schema descriptions.
   Test a mixed-profile selection and verify logical reads after export.
2. Reopen and fully validate the result. Check directory order, identity,
   bounds, extents, stored contents and dependencies against the plan.
   Verify exact independent output bytes, including changed offsets.
   Never trust a caller-edited report as authority for a later export.
3. Expose preview, memory export and fresh-path publication. The caller
   supplies immutable input bytes. Recompute on every operation. Preview
   may build a full in-memory candidate and must state the cost.
4. Publish only verified data with DDM-04. Test success, duplicate
   destination, incomplete selection, corruption after preview, resource
   denial, cancellation and retry after fixing a pre-commit failure.
   Verify existing contents, directory residue and input integrity.
5. Keep authenticated relocation, merge and ID remapping, external
   references, schema inheritance and new profiles outside this goal.
   Leave WD-007 and WD-008 open. Do not claim general object relocation
   or infer dependencies hidden in unknown extensions.

## E. Integration, evidence and close

- Include the tests in CMake, strict Make and installed-header coverage.
  Run Release builds with OpenSSL, Zstd, DEFLATE and mapping enabled and
  disabled. Check all local CTests and installed consumers. Re-run the
  pinned 397-case corpus per configuration, lazy and mapped observations
  and large Blob regressions. Keep DDM-01 through DDM-05 intact.
- Record exact revisions, API usage, commands, observations, error
  semantics, limits and platform boundaries in durable documentation.
  Update implementation status, architecture and roadmap together.
  Use narrower stable child IDs where the broader contract remains open.
  Run python3 tools/sync_roadmap_refs.py --check before each commit.
- Use a development branch and incremental English Conventional Commits.
  Review the final diff, release readiness and unchanged licensing.
  Send normal fast-forward updates to main. Verify remote HEAD and
  all delivery CI jobs including GCC, Clang, sanitizers, macOS, Windows,
  providers and the independent audit. Retry confirmed runner allocation
  failures without weakening coverage. Resolve actual regressions.
- Only after delivery succeeds, recheck the accepted goal against remote
  main. Apply RULES.md exactly once. Reset only GOAL.md with the required
  commit body, delivery pin and evidence. Verify remote idle bytes, clean
  status, reset parent and successful reset CI. Complete the native Codex
  goal and stop. No release, tag, other repository edits or next goal.
