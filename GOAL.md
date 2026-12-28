# DDM-07 · Collision-safe ContainerDDM merge

Active assignment in ddm-core after DDM-06 reset f0d320d. The owner
requests autonomous roadmap progress and direct main delivery.
Follow AGENTS.md and RULES.md. Work on ROADMAP 4.3.6.2 under 4.3.1–2,
4.3.5.1 and 4.3.6.1.1. Use ddm-spec 104b8e5 and ddm-conformance
8821845 as read-only inputs. Preserve the versioned grammar and corpus.

## Application outcome

Given two immutable containers, export a single ContainerDDM that keeps
both sets of sections and their distinct identities. A child in the
incoming file must still resolve the incoming target when the base file
has a different section with the same numeric ID. No accidental aliasing,
replacement, dropped children or inference from physical addresses.

Provide public C++20 preview, in-memory output and verified fresh-path
publication. Use the current writer, contextual value re-encoder,
DDM-06 dependency graph and DDM-04 publication. Keep existing extraction
and ordinary encoding behavior. Only immediate section roots are in scope.

## A. Establish independent expectations

1. Compare remote main with local history and outstanding work. Read the
   roadmap, linked architecture, latest status, relevant open decisions,
   section-root specification and independent example bytes before editing.
2. Reproduce the missing merge capability with a focused failing check.
   Derive a two-input fixture and expected directory, IDs, offsets and
   reference bytes without calling a writer to build expected output.
   Include a decoy base target with the same ID and a different value.
3. Require exact output and resolve both values. Demonstrate a disposable
   one-byte expectation change that fails. Keep synthetic scale and
   boundary fixtures distinct from external conformance evidence.

## B. Make the namespace policy deterministic

1. Validate both complete inputs independently. A reference missing from
   one file cannot become valid by pointing into the other. Reject wrong
   roots, corrupt directories and dangling references before publication.
2. Preserve every base ID and every noncolliding incoming ID. Reserve all
   original IDs first. Assign the smallest available positive IDs to
   incoming collisions in ascending original ID order. Test zero, sparse
   IDs, the maximum ID, multiple collisions and directory permutations.
3. Offer a strict mode that refuses collisions. Never silently coalesce
   identical payloads. Keep base directory order followed by incoming
   order. Explain original side, old and new IDs, old and new extents,
   sizes, required flags and affected dependencies in an owning report.
4. Bound lookup and graph growth. Avoid scans proportional to the maximum
   numeric ID. Check arithmetic before allocating. Use shared context
   limits for cancellation, work, references, scratch, result and staging.
   Check resource cleanup on success, errors and report destruction.

## C. Rewrite only with validated scope

1. Remap incoming StandardDDM field-root references in their own context.
   Cover forward, backward, repeated, self and cyclic references, nested
   tuple or dynamic framing, and a non-reference value with identical
   bytes. Keep field declarations, typed values and local IDs intact.
2. Respect child REF_WIDTH. Exercise a collision that needs a wider
   reference, rebuild affected lengths through the existing encoder and
   reject a value that cannot fit a retained length slot. Let the existing
   directory planner choose sufficient parent widths.
3. Keep independent nested-container scopes intact. Preserve unmodified
   payloads byte-for-byte where safe. State the supported profile matrix
   and fail closed on unsupported remapping. Reject opaque or encrypted
   sections and extension metadata where safe relocation is unknown.
   Do not seek keys or external resources implicitly.
4. Keep WD-007 and WD-008 open. No new object registry, object generation,
   cross-container wire reference, authenticated relocation or new type.
   Retain broader roadmap items where those decisions are prerequisites.

## D. Verify and publish

1. Reopen and validate the complete candidate. Compare the ordered
   directory, planned identities, payloads, lengths and remapped graph
   with both input graphs. Reject any mismatch before writing.
2. Preview may materialize a full candidate. Document its memory cost.
   Keep inputs borrowed for a single call and results owned. Recompute
   on each call. A preview must not authorize stale or edited input.
3. Use create-only snapshot publication. Verify exact persisted bytes,
   preserved inputs and existing destination, no residue after rejection,
   denied staging, cancellation and successful corrected retry.
4. Exercise a many-section merge. Record actual section count, bytes,
   collision count and peak charged allocation. Distinguish internal
   accounting from total process memory and wall-clock performance.

## E. Test, deliver and close

- Include portable CMake, strict Make and installed-header checks.
  Run provider-enabled and disabled Release builds, CTests and installed
  consumers. Run the pinned 397-case corpus in each configuration and
  the lazy, mapped and large Blob regressions. Preserve prior assignments.
- Document the API, constraints, examples, exact tested revisions and
  reproducible evidence. Synchronize architecture, implementation status
  and roadmap. Check only the demonstrated immediate-scope leaf.
- Use incremental English Conventional Commits on a development branch.
  Run python3 tools/sync_roadmap_refs.py --check before each commit.
  Review the diff and readiness. Keep licensing and release pins intact.
- Push normally to main and verify the exact remote commit and all CI
  jobs including GCC, Clang, sanitizers, Windows, macOS and both provider
  configurations. Resolve regressions and retry genuine runner failures.
- Compare the accepted goal with remote main after delivery. Apply
  RULES.md once. Reset only GOAL.md, include delivery pins and evidence
  in the commit, push to main, verify remote idle bytes, parent, clean
  tree and reset CI. Mark DDM-07 complete only after all checks pass.
  Subsequent roadmap work belongs to the next autonomous run.
