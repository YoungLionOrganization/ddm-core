# Current goal

## DDM-55 · Integrate bounded sources and sinks (5.2.2.4)

### Priority and baseline

DDM-52 through DDM-54 established memory, file, mapped and stream
contracts. Close the incremental integration leaf in ROADMAP 5.2.2.4.
Use the existing WindowSource backend shared by FileSource and the
mapped reader. Preserve optimized direct spans, checked parsing,
validation and the existing iostream entry points. Measure existing
hot paths before and after the migration on the same machine.

### Required outcomes

1. Allow a DocumentReader to open a retained MemorySource section
   without copying its payload. Parse only the selected extent. Use
   document-relative diagnostics and limits. Retain backing lifetime
   through reader copies, direct views and LazyReader. Exercise nested
   bounds, invalid and valid inputs and retention budget release.
2. Connect StreamSource and StreamSink to the Blob writer. Consume a
   bounded logical input without an EOF probe into a following record.
   Reuse the existing chunk planner, checksum and framing. Preserve
   strict EOF behavior for legacy callers. Propagate short transfers,
   context limits and cancellation without charging the same IO twice.
3. Integrate stream adapters into staged Delta application and its
   digest transform. Bound base reads and staged output. Keep original
   identity checks, size checks, temporary storage accounting, validation
   and atomic publication. Preserve the public SHA-256 stream contract
   and disabled-provider behavior. No new wire semantics.
4. Keep the work incremental. Existing cached and mapped fast paths
   must remain available. Document what is shared and what still uses
   legacy IO. Do not imply every call site has been rewritten.

### Acceptance gates

- Begin with a failing public integration client. Exercise it through
  source and installed CMake builds. Compare stored Blob output to
  independent fixture bytes. Verify isolation, direct pointer identity,
  lifetime, lazy ranges, short IO, exact budgets and error propagation.
- Run Delta and transform regressions including failed publication and
  provider-disabled cases. Run strict GCC and Clang checks and focused
  sanitizer coverage. Run both Release configurations, installed tests,
  provider corpus, mapped, lazy and large Blob cases.
- Record comparable benchmark commands, build settings, iterations,
  measurements and checksum checks for lazy, mapped, Blob and snapshot
  paths. Investigate material changes. Avoid speed claims from noise.
- Pin revisions, document evidence and remaining scope, review 5.2.2
  against all four children, synchronize architecture and roadmap and
  run readiness. Verify assignment and delivery CI on main. Follow
  RULES.md for isolated reset and verify its remote contents and CI.

### Boundaries

Exclude new identifiers, profile changes, generalized mutation policy,
release publication and companion changes. Preserve the assignment if
blocked. Stop after verified closure.
