# Current goal

## DDM-100 · Declare a schema and its records from an exact catalog entry (4.1.7.2.3)

### Priority and starting point

P0 4.1.7.2 calls for atomic declaration and value APIs. DDM-98 and
DDM-99 cover local type declaration and scalar registry imports. A
SchemaDDM producer still has to reconstruct the field list, defaults,
flags, layout, metadata widths and header features from a catalog
lookup to use the general writer. A transcription mistake can produce
a valid file that diverges from the requested layout. Close that gap
with one Core operation built on exact catalog lookup and the existing
record encoder. Keep 4.1.7.2 open for remaining registry work.

Start at the verified DDM-99 reset 697b252. Use the reviewed DDM 1.1
record rules in ddm-spec FORMAT-1.1.md and SCHEMA-CATALOG-1.md.
Use ddm-conformance fixtures/schema-catalog.md and schema-writer.md
as independent witnesses. Pin revisions in the evidence.

### Public contract and failure boundaries

1. Provide an installed C++20 schema API named encode_catalog_records.
   Accept a catalog directory, SchemaCatalogKey, borrowed RecordInput
   rows in descriptor order, separate output and catalog byte limits
   and ReadLimits with a shared operation context. Return owned bytes
   or a DocumentError. Preserve the existing generic writer API.
2. Select exactly one logical ID, logical revision, layout ID and
   layout revision. Validate the catalog wrapper, metadata and empty
   SchemaDDM descriptor using the existing catalog path. Reject invalid
   keys, missing entries, corrupt or mismatched bindings. Never search
   for a substitute or silently upgrade to the newest revision.
3. Retain the descriptor bytes including version, optional feature
   envelopes, field order, defaults, optionality, nullability, overflow
   permissions and physical widths. Change only the declared count
   and append the requested frames. Zero rows reproduce the descriptor.
   Support modes 5 (fixed and variable), 6, 7, 8, 9 and 12 under their
   existing rules. Do not repeat resolved types or materialize defaults.
4. Check row arity, cell type, fixed sizes, missing and explicit NULL
   permissions, overflow and metadata representability. Reject malformed
   payloads even when framing succeeds. Validate the complete candidate
   before returning or charging its output. A late failure exposes no
   partial result. Leave the caller inputs and all catalog files intact.
5. Bound staging and output, check count and size conversions, respect
   reader ceilings and share cancellation, work and allocation accounting
   across lookup, encoding and final validation. Release temporary
   charges on success and failure. Charge successful output once.

### Acceptance and evidence

- Reproduce the missing call against the baseline. Exercise the API
  through public headers in CMake, Make and an installed consumer.
- Verify the independent catalog entry and literal expected frame bytes.
  Compare every supported layout at minimum and maximum metadata widths
  with independently derived bytes including offset and overflow tails.
  Reopen complete output and check lookups, multi-row order and absent,
  defaulted, null, empty and populated states. Preserve an opaque
  optional feature byte for byte.
- Include negative controls for exact selection, corrupted catalog,
  row shape and value errors, late failure, width overflow, exact and
  short byte caps, reader limits, operation budgets and cancellation.
  Check output accounting and live allocation cleanup and compare the
  catalog to its original bytes after use.
- Run strict compiler checks, focused sanitizer tests, normal and
  provider-disabled Release suites, installed consumers and the pinned
  independent corpus. Record commands, tested revision, observed counts,
  coverage boundaries and any residual limitations outside GOAL.md.
- Document a usable example, update implementation status and add only
  the verified child to the roadmap and architecture. Regenerate links,
  check them and run release readiness without publishing.

### Scope and delivery

No new wire encoding, persistent lookup policy, schema migration,
implicit remapping, catalog writes, external resolution, registry
lifecycle, mixed layout decision or new profile. No release or tag.
Keep a single writer, review and commit coherent tested increments.
Deliver with a normal fast-forward to main. Verify the exact remote
revision, required CI and integrated checks. Recompare this assignment
before the RULES.md reset. Verify the separate reset and CI on main
before completing the native goal and stopping.
