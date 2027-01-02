# Current goal

## DDM-95 · Context-sensitive declaration lookup (4.1.5.4)

### Why this is next

The P0 registry layer has document-local declaration tables, a list
registry, custom type descriptors and schema layouts. DDM-94 can read
values but a missing value cannot explain which declaration applies.
A caller inspecting a nested-only field or a schema column currently
has to open sections, handle duplicate names and join separate tables.
Equal local numbers in different sections can designate different
types. Provide one public operation to obtain the correct declaration
and its type context before inspecting values.

### Required behavior

1. Add a reader-header API for field binding in an explicit scope.
   Start from a DocumentReader and follow zero or more ordered section
   IDs. Use the existing logical section reader, including mixed roots,
   provider checks and authentication. Never infer a child from its
   position, search neighboring scopes, follow a reference, inherit a
   parent declaration or load an external resource.
2. Resolve field-root and list registry declarations by local ID or
   exact unique name. Cover declarations used solely in RECORDs and
   declarations with no stored instance. An unknown ID, name or absent
   section returns absence. Duplicate names fail. Support schema record
   columns by ID using the local descriptor and expose schema identity,
   revision, field shape and default metadata without substituting a
   default. Reject name lookup on unnamed schema columns. Reject a
   non-field selector and wrong scope explicitly.
3. Preserve the field ID and declared type. For registered types expose
   local ID, registry identity and revision, namespace, stable type ID,
   type revision and resolved storage base. Preserve DYNAMIC as a
   declaration with no guessed concrete payload type. Never present a
   registry revision or a local numeric ID as a global field identity.
4. Provide a conservative same-declaration check scoped to the same
   originating reader (or its copies), ordered section chain and field
   ID. Keep metadata and the chain valid after reader destruction.
   Do not retain caller-owned selector buffers or depend on their lifetime.
   Keep the API additive and avoid body decoding for direct metadata
   lookup. Document lifetime, validation coverage and memory costs.
5. Bound section traversal, allocation, name scans and descriptor work
   through existing limits and operation context. Honor cancellation.
   Preserve failures from invalid or unavailable child sections. Do not
   mistake opaque section contents for an empty registry. Ensure error
   paths release local resources and never return a partial binding.

### Verification

- First reproduce the missing API using the previous installed reader
  header. Add a standalone consumer to CMake, Make and package checks.
  Test 1.0 and 1.1 declarations using independently specified bytes.
- Exercise nested-only fields, required list registry, duplicate names,
  schema metadata, a dynamic declaration, custom identity and a mixed
  profile container. Check same and different origin, repeated IDs in
  distinct sections, missing fields and sections, opaque and malformed
  children, invalid selectors, exact name matching and lifetime after
  source destruction. Prove direct lookup does not require a valid body.
- Test depth, work, memory and cancellation boundaries, including failed
  resolution cleanup. Recheck DDM-94 typed paths and relevant reader
  regressions. Run strict GCC and Clang checks, focused Make, ASan/UBSan,
  Release with providers on and off, both installed consumer suites,
  pinned independent corpus regression and release readiness.
- Preserve evidence with tested revisions, fixture provenance, observed
  results, commands and limitations outside this file. Distinguish local
  binding assertions from independent format conformance.

### Boundaries and completion

Use only existing scopes and descriptors. Leave WD-005 and WD-006,
persistent inheritance, aliases, overrides, retirement, new identifiers
and cross-document field equivalence open. No wire change or release.
Update only the verified 4.1.5.4 leaf, usage and implementation status.
Commit tested increments on the development branch. Compare the remote
assignment before fast-forward delivery. Verify integrated checks and
all required CI jobs, follow RULES.md for the separate reset, verify the
remote contents and CI and complete the matching Codex goal. Stop there.
