# Current goal

## DDM-84 · Discover verified SchemaDDM catalog keys in ddm-inspect (13.3.4.2)

The migration command requires an exact four-part key. Expose the
existing catalog query APIs in the installed CLI so users can discover
and inspect the available descriptors, distinguish aliases and choose
a target without trusting filenames. Keep migration selection explicit.
Scope this assignment to read-only Schema Catalog 1 inspection.

### Commands and results

1. Add schema-catalog DIR list SCHEMA REVISION. Return every validated
   canonical entry for that logical revision in numeric layout ID and
   physical revision order. Include both logical and physical identity,
   mode and field count. Never emit an incomplete inventory on failure.
2. Add schema-catalog DIR match FILE. Validate the SchemaDDM 1.1 input,
   derive its logical identity and report all exact physical matches
   using the same summary shape and order. Include aliases, exclude
   nonmatching descriptors and keep payloads, paths and defaults private.
   Zero results from either collection query are successful empty lists.
3. Add schema-catalog DIR show SCHEMA REVISION LAYOUT PHYSICAL_REVISION
   and allow latest in the last position. Select the exact entry or
   highest canonical numeric revision for that layout. Include the
   resolved key, physical mode, metadata widths and descriptor-ordered
   fields with exact type IDs, width, flags and default presence. Reuse
   the schema command's field presentation. Missing selection exits 3
   with no JSON. An invalid latest entry cannot fall back to older data.
4. Output one JSON document per success with exit 0. Use the existing
   stderr diagnostics and exit 1 for validation, I/O and limit failures.
   Malformed arguments exit 2 before file access. Parse unsigned 64-bit
   components, require positive physical numbers and reject extra flags,
   unknown actions, negative, overflowing and partially parsed arguments.

### Bounds and implementation

- Call list_schema_layouts, match_schema_layouts, open_schema_layout and
  open_latest_schema_layout as applicable. Do not duplicate directory
  traversal, descriptor comparison or container decoding. Validate
  before printing. Never write files or silently select a migration.
- Bound directory entries, candidate count, individual catalog bytes
  and aggregate work, input and live allocation. Share one operation
  context across source and catalog. Permit a trailing --max-entries N
  to tighten the scan limit for list, match and latest. Charge unrelated
  filenames too. Document the exact lookup and validation scope.

### Acceptance and delivery

- Start with a failing CLI test against the independent catalog fixture.
  Check complete JSON, exact and latest lookup and reverse lookup of
  the populated UINT block. Exercise numeric 2 versus 10 ordering,
  multiple aliases, a different descriptor, unrelated names, missing
  selection, no matches, exact and short scan bounds, invalid arguments,
  corrupted history and head, and invalid source rows. Compare bytes
  and directory contents before and after success and failure.
- Run strict GCC and Clang checks, sanitizer CLI tests, Makefile CLI,
  Release and installed CLI and consumer tests in both configurations,
  independent cases and large Blob checks. Record commands, pinned
  revisions, limitations and outcomes. Update help, getting started,
  implementation status, architecture and roadmap. Keep 13.3.4 and
  WD-027 open. No wire changes or release.
- Verify readiness, deliver by normal fast-forward to main and confirm
  exact delivery CI. Compare the accepted goal before the isolated
  RULES.md reset. Verify remote ancestry, reset bytes and CI before
  completing DDM-84 in Codex. Stop before choosing another goal.
