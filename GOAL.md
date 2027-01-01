# Current goal

## DDM-83 · Preview and publish catalog migrations from ddm-inspect (13.3.5.1)

DDM-82 exposes physical inspection. The verified catalog migration
path still requires a C++ client. Give CLI users the same full conversion
and validation before writing a new SchemaDDM revision. Keep preview
and publication explicit and distinguish this operation from estimating
capacity changes within a single revision.

### Command contract

1. Add schema-migrate INPUT CATALOG SCHEMA REVISION LAYOUT LAYOUT_REVISION
   with exactly one of --dry-run or --output NEW_FILE. Require the
   exact four target key components. Never infer a directory, layout
   or latest revision. Accept unsigned decimal 64-bit values and require
   both physical components to be positive. Reject incomplete, duplicate,
   combined or unknown actions, missing output paths and malformed or
   overflowing numbers before opening input. Invalid syntax exits 2.
2. Support a trailing --max-bytes N to tighten the existing migration
   bound. Accept positive decimal values through the current default.
   Keep the catalog limit separate. Use one bounded operation context
   across the selected call. Document defaults and scope of the limits.
3. Call preview_schema_file for dry runs and migrate_schema_file for
   writes. Reopen and validate current inputs each time. Do not build a
   second parser, hand-encode data, reuse a cached candidate or perform
   a separate preview before publication. Require a fresh snapshot.
   Preserve existing files including the source and catalog. No fallback
   to overwrite, no implicit key retrieval and no durable-mode promise.
4. On success emit one JSON object for either action with the same
   source and target logical identities and physical modes, target
   layout key, width-change flag, row count, source and target bytes,
   retained and added fields and all three physical cell counters.
   Make publication status explicit. Do not include paths or payloads.
   On reader, conversion, budget or publication error return exit 1
   with the library diagnostic on stderr and no success JSON.

### Acceptance evidence

- Start with a failing CLI test using the independent catalog fixture
  and a derived revision 3 UINT source. Check the complete preview
  object, absence of writes and exact revision 4 output bytes. Compare
  preview and publication reports. Inspect the published record.
- Exercise a second revision transition with missing, defaulted and
  explicit NULL cells. Record which fixtures are independent and which
  are derived. Check stored states and resolved lookup after migration.
- Cover wrong or missing catalog keys, incompatible or damaged sources,
  stale preview inputs, constrained resources, invalid arguments,
  destination collisions and source aliases. Compare input and catalog
  bytes and verify that failed calls leave no new files behind.
- Run strict GCC and Clang checks, targeted ASan/UBSan, Makefile CLI,
  both Release configurations, installed CLI and consumer tests,
  independent conformance and large Blob checks. Document commands,
  limits, trusted-directory assumptions, pinned revisions and observed
  results. Update help, getting started, implementation status,
  architecture and roadmap. Leave broader 13.3.5 and WD-027 open.
- Verify readiness and deliver by normal fast-forward to main. Check
  exact delivery CI, unchanged assignment and retained evidence before
  the isolated RULES.md reset. Verify remote ancestry, reset bytes and
  CI before completing DDM-83 in Codex. No new wire decision, release
  or next assignment in this run.
