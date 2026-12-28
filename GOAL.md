# DDM-05 · Transactional migration to a versioned SchemaDDM catalog layout

**Active priority · ddm-core · P0 schema foundation**
Accepted baseline 17627c2 on main. The owner requests delivery to main.
Use the existing AGENTS.md and RULES.md throughout implementation and
closure. This assignment covers ROADMAP.md 4.2.7.1–4 and the compatible
and incompatible cases in 4.2.8 that the existing grammar permits.
Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only references.
Keep the implementation, independent checks and evidence in ddm-core.

## What the caller must be able to do

Given an immutable SchemaDDM 1.1 data file and a catalog key, identify the
target descriptor, explain changes by stable field ID and preview a full
rewrite under explicit limits. The caller can require logical constraints
and choose whether to evaluate them on raw or default-resolved fields.
Commit only a verified result at a fresh path. Failure must preserve the
source, the catalog and any prior destination. Give callers enough
information to identify the rejected field and row where applicable.

Use the existing catalog format 1 and record layouts. Keep the old
in-memory migration and preview entry points available. Reuse the current
reader, conversion engine, constraints, OperationContext and DDM-04
publication code. Do not implement a second wire parser or persistence
protocol. Deliver tested public C++ APIs with installed-header examples.

## A. Establish the baseline and define independent expectations

1. Inspect latest remote main, history, CI, roadmap, linked architecture,
   current implementation notes, versioned grammar, open decisions and
   fixtures. Identify the boundary between the current in-memory estimator,
   catalog lookup and atomic publication. Reproduce at least one missing
   behavior with a focused test before adding the new execution path.
2. Pin independent input and expected output bytes before testing the new
   API. Use the schema 7 nullable source, the revision 2 target and the
   catalog examples. Prove the reordered descriptor, integer widening,
   added optional field and raw missing, null, empty and zero states.
   Never generate expected bytes by calling the implementation under test.
3. Keep the existing candidate corpus and spec pins intact. Verify that
   a deliberate one-byte expectation mismatch fails in a disposable copy.

## B. Explain logical identity and physical changes (4.2.7.1–2)

1. Add a bounded descriptor comparison with deterministic output and clear
   ownership. Expose old and new schema identity, row count, physical mode,
   metadata widths and per-field source and target positions. Identify
   additions, removals, reordering, declared type changes, width changes,
   optional and nullable flags, defaults and overflow policy.
2. Match only stable field IDs. Report removals even when application must
   refuse them. A changed numeric ID cannot silently act as a rename.
   Describe why names, aliases and identity remapping cannot be inferred
   from a version 1 catalog. A descriptor comparison must not promise that
   actual row values fit. Reject invalid profiles and non-descriptor targets.
3. Separate logical compatibility from placement. Exercise widening and
   rejected narrowing, physical layout changes, optional additions,
   required additions, nullability and defaults. Test zero-row sources.
   Use the existing contextual value re-encoder for supported nested
   framing and defaults. Verify width changes on representative nested
   values and document reference and registry limits. Fail closed on
   unsupported metadata or required reinterpretation.
4. Respect current compatibility decisions. Do not assign new feature IDs,
   activate custom types, invent rename metadata or close WD-006, WD-009
   or WD-027. Do not mark all of 4.2.8 complete while unassigned cases remain.

## C. Preview and verify a catalog-driven rewrite (4.2.7.2–3)

1. Resolve a complete key through open_schema_layout. Validate logical
   identity and revision, physical identity and revision, zero records,
   field order, widths, flags and defaults. Distinguish absent or malformed
   entries from a valid empty descriptor. Never rely on the filename alone.
2. Provide a file-based dry run that creates no output and takes no write
   action on the catalog or source. Return exact encoded size, row and field
   counts, missing cells, defaults and explicit nulls using the existing
   report semantics. Document that preview may perform a full in-memory
   conversion and that it confers no right to publish stale data.
3. Make preview and execution share conversion and verification. Require the
   same schema ID and a newer revision. Preserve typed values, including
   empty versus missing, explicit NULL and numeric zero. Preserve compatible
   optional feature bytes or refuse unsafe conversion. Reopen and validate
   the candidate, compare the requested descriptor and converted records,
   and verify default resolution separately from raw storage.
4. Enforce caller-provided field constraints and cross-field relations on
   the verified target. Test a failure on a later record. Report structured
   errors including row ordinal and field when known. Avoid silently
   accepting rules for undeclared fields on an empty source.
5. Share the supplied operation budget and cancellation across lookup,
   conversion, verification and publication. Account for retained scratch
   and candidate bytes. Check arithmetic before allocating. Exercise a
   bounded output, staging denial, cancellation and resource cleanup.
   Explain cumulative accounting and the limits of the memory model.

## D. Publish a verified snapshot (4.2.7.4)

1. Execute against the current inputs on each invocation. Never treat a
   previous preview as authorization to skip checks. Reject corruption
   introduced after preview. Keep borrowed descriptors alive until all
   conversion and comparison steps finish.
2. Use the existing validated create-only snapshot path. Preserve the
   source and any existing destination, including attempts to target the
   source itself. Support explicit directory durability with the existing
   POSIX uncertainty and Windows unsupported behavior. Do not overwrite,
   delete or automatically retry a visible commit.
3. Verify the fresh output independently by reopening it and comparing
   exact bytes and logical observations. Check duplicate publication,
   invalid keys, incompatible revision, truncated source, failed constraints,
   canceled work and tight budgets. Inspect destination visibility and
   staging residue on failures. Demonstrate a successful retry after a
   corrected pre-publication failure.

## E. Integration and delivery

- Include portable deterministic tests in CMake and exercise the installed
  library. Run the local provider-enabled and disabled configurations,
  an indexed multi-row migration with measured rows and output size,
  the independent 397-case corpus, lazy, mapped and BlobDDM regressions.
  Preserve DDM-01 through DDM-04 and LGPL-3.0-only distribution files.
- Record commands, exact revisions, observed results, platform limits and
  API usage in durable documentation. Keep the architecture, implementation
  status and roadmap synchronized. Only tick demonstrated requirements.
  Use small English Conventional Commits on a development branch. Run
  python3 tools/sync_roadmap_refs.py --check before each commit.
- Push by normal fast-forward to main. Verify the remote delivery and all
  GitHub Actions jobs including GCC, Clang, sanitizers, Windows, macOS,
  provider coverage and corpus audit. Resolve regressions. Retry confirmed
  runner allocation failures without dropping checks. Do not equate a
  queued, failed or cancelled job with success.
- Follow RULES.md for closure. Keep the original assignment available by
  commit. Recheck remote ownership before clearing GOAL.md. Reset only that
  file with the required commit message, evidence and delivery revision.
  Verify remote idle bytes, reset CI and a clean working tree. Mark the
  native Codex goal complete only after verification, then stop.

No database, runtime or other repository edits. No new wire behavior,
release, tag, automatic next goal or claim of full schema profile approval.
