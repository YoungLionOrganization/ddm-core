# Current goal

## DDM-86 · Inspect document-local registries from the CLI (13.3.4.4)

Baseline d0c9231 closed DDM-85. Complete the registry inspection part of
13.3.4 using the existing 4.1.1 field declarations and the reviewed 1.1
list and custom type features. Operators need to distinguish a field
declaration from a stored value and a local type number from a stable
type identity. The current analyze summary provides only counts and a
registry revision. Keep this change inside ddm-core.

### Observable contract

1. Add ddm-inspect registry FILE to help and dispatch. For StandardDDM
   field or list roots and PackedDDM lists emit one JSON object with fields
   in declaration order and type_registry (null if absent). Include fields
   without a stored root value, including nested-only list declarations.
   Keep empty registries successful. Reject other roots and profiles.
2. Include each field's numeric id, UTF-8 name, numeric type_id and logical
   type label. Use CUSTOM for a registered local type and retain its ID.
   Report the registry's 16-byte identity, revision and ordered definitions
   with local ID, stable 16-byte ID, type revision, namespace, display name
   and built-in base ID and label. Encode identities as exactly 32 lowercase
   hexadecimal digits in source order. Preserve 64-bit integers in decimal.
3. Support mutually exclusive --field ID, --name NAME and --type LOCAL_ID
   queries. Select one field by ID, every exact matching name in declaration
   order, or one custom definition with its registry identity and revision.
   Names are UTF-8 bytes without normalization or case folding. Preserve
   quotes, backslashes, control bytes including NUL and non-ASCII text in
   valid JSON. Never print field payloads.
4. Validate all arguments before I/O. Reject invalid selectors, extra
   arguments, missing operands, overflow, signs and numeric suffixes with
   usage and status 2. Successful queries return 0. An absent selector
   match returns 3 with empty streams. Input, profile or validation errors
   take precedence over absence, return 1 and leave stdout empty.
5. Use DocumentReader::open_file and validate_all before emitting results.
   Keep one inspection context for the command with 1 GiB cumulative input,
   256 MiB live allocations and 256 Mi work units. Borrow the public
   registries while the reader lives. Avoid another decoder, unbounded
   output buffering, implicit lookup in other documents and I/O side effects.
   No new wire semantics, scope rules, identity allocation, library API,
   dependencies, stored data changes or release operations.

### Evidence and completion

- Reproduce the missing command on the baseline. Exercise installed tools
  with independent standard-field, list-registry and type-registry vectors.
  Verify exact JSON for empty and populated registries, ordering, duplicate
  names, large IDs, escaping, custom identity and base type, list context,
  missing queries, invalid arguments, malformed declarations and late
  payload failures. Check input bytes and directory contents after queries.
- Run Release CLI tests, strict GCC and Clang diagnostics, ASan/UBSan CLI
  and a clean Makefile build. Test mapping, OpenSSL, Deflate and Zstd on
  and off with full CTest, installed consumers and installed CLI checks.
  Run the independent corpus with no skips in both configurations, plus
  one- and four-worker large Blob regression checks. Check release readiness.
- Record commands, source/test paths, pinned core, spec and conformance
  revisions and observed results outside GOAL.md. Update getting started,
  implementation status and synchronized roadmap and architecture. Mark
  only the verified leaf complete. Leave WD-005 and WD-006 decisions open.
- Commit meaningful increments on a working branch, verify assignment
  and remote state, deliver by fast-forward and check all main CI jobs.
  Recheck the exact assignment before the RULES.md reset. Verify its
  contents and CI on remote main, complete DDM-86 in Codex and stop.
