# Current goal

## DDM-58 · Block and catalog capacity growth for SchemaDDM

Deliver roadmap 5.2.4.2 from d2b866d. A mode 9 field can repeatedly
spill into a record tail even when its logical type and schema are stable.
Allow a caller to choose the scope of a larger inline capacity. Keep
the previous data readable and expose the effect through the returned
block or the new catalog key. Use only reviewed version 1.1 grammar.

### BLOCK_GROW

1. Treat one independently framed SchemaDDM mode 9 document as a block.
   Accept an existing reader, a stable field ID and a strictly larger
   inline capacity in bytes. Return owned replacement bytes. Never write
   the source, touch adjacent documents or reinterpret snapshot chunks.
2. Preserve logical ID and revision, field order, types, overflow flags,
   all other capacities, row order, payload bytes, metadata widths and
   supported feature envelopes. Rebuild record lengths, slot padding and
   overflow offsets with the existing encoder. Keep empty descriptors valid.
3. Reuse checked conversion and validation. Preserve the newer-revision
   requirement for ordinary logical migrations. Reject absent fields,
   non-growth, unsupported modes, malformed input, unrepresentable
   widths and excessive resource use. Honor cancellation and account for
   scratch storage. Never silently change policy or widen global widths.

### SCHEMA_GROW

4. Start from an existing physical layout in a caller-controlled schema
   catalog. Derive the new descriptor from that exact entry. Change only
   the requested capacity. Retain logical identity and layout ID, advance
   the physical revision by one with checked arithmetic and return its key.
5. Use existing fresh-entry publication. Reject missing sources, revision
   overflow and destination collisions. Never overwrite either generation.
   Confirm both descriptors reopen and that old records still validate.
   No implicit record migration, directory scanning or latest-key lookup.

### Evidence and boundaries

- Begin with a failing public API test. Use the independent schema-capacity
  vector and check the exact bytes for overflow becoming inline. Include
  multiple rows or fields, unaffected values, zero rows, negative and
  resource tests, and a catalog collision with distinct requested widths.
- Run the same client from source and through the installed CMake package.
  Check GCC and Clang warnings, focused ASan/UBSan, Release suites with
  providers and mmap enabled and disabled, installed consumers and the
  pinned independent corpus. Run lazy, mapped, buffered and large Blob
  regressions. Separate local policy evidence from format conformance.
- Document public usage, costs, trust and publication boundaries, tested
  revisions and outcomes. Keep WD-009 open. Add no policy identifiers,
  new wire layouts, relocation, automatic segmentation or concurrency
  guarantees. Leave 5.2.4 and remaining siblings open.
- Update only the verified roadmap leaf and its architecture evidence,
  check generated references and release readiness. Deliver via normal
  fast-forward main. Verify exact CI and unchanged assignment before
  the isolated RULES.md reset. Verify reset bytes, remote SHA and all CI
  before native completion. Do not publish a release.
