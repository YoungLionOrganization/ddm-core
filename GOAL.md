# Current goal

## DDM-96 · Preserve opaque metadata during registry edits (4.1.7.3)

### Dependency and scope

The P0 registry layer can bind a field declaration in context (DDM-95).
Standard field roots permit declaration and rename batches. A StandardDDM
or PackedDDM list may also carry a required document-local field registry
used by nested RECORD values. Callers need to change those declarations
without decoding and re-encoding the list into a chosen physical layout
or losing optional envelopes.

Implement the missing list registry edit operation using existing 1.1
grammar. Exercise preservation and rejection controls on the existing
field-root operation as well. Keep the unimplemented scope lifecycle,
type/schema merge and inheritance work separate.

### Required behavior

1. Expose an installed C++20 writer operation accepting source bytes,
   new FieldDefinition entries, FieldRename requests, an output ceiling
   and ReadLimits. Return one complete document or a DocumentError.
   Support StandardDDM and PackedDDM 1.1 list roots under the current
   field registry feature. Reject other profiles, roots, record layouts
   and unsupported versions. Never upgrade an input implicitly.
2. Open and validate the entire source before applying changes. Retain
   the original version, profile, widths, root, list mode, count, body
   bytes, declaration order and IDs. Rename only existing declarations,
   append new entries in request order and permit nested-only and unused
   fields. Reuse the existing UTF-8 and local type rules. A duplicate ID,
   repeated rename, missing target, invalid name or unregistered custom
   type fails the whole batch. No caller buffer may be mutated.
3. Replace only required feature 0x0001 in its original position. If
   absent, allow explicit declarations to create the required descriptor
   after existing envelopes. Never reinterpret optional feature 0x0001
   or discard it to make room. Preserve all unrelated envelope IDs,
   flags, order and bytes including optional 0x0002, unknown data and
   required custom type descriptors. Reject an unsafe rewrite. A valid
   empty batch returns identical bytes without creating a descriptor.
4. Reuse checked header serialization and the logical reader. Check
   source and result under the requested limits. Enforce metadata widths,
   versioned header capacity, field count, cancellation, operation work,
   live allocation and output limits. Prevent an invalid required
   descriptor or a malformed late value from becoming valid through an
   edit. Make successful output observable only after validation.

### Acceptance and evidence

- Demonstrate the missing public operation with the preceding installed
  package. Add a focused native test, a Make target and an installed
  consumer. Compare complete expected bytes prepared without the writer
  from pinned ddm-conformance data and clearly identified local variations.
- Test a required list registry between opaque envelopes, a packed list,
  a newly declared registry, a required custom type, name growth and
  shrinkage, no-op identity, and subsequent scoped lookup of declarations.
  Verify unchanged list data and field-root compatibility. Include an
  optional reserved ID collision, invalid required features, bad registry
  versions, malformed input, conflicting requests and width overflow.
- Exercise exact and insufficient output and header budgets, field and
  context limits, cancellation and resource cleanup. Run focused strict
  GCC and Clang checks, clean Make and ASan/UBSan, Release builds with
  providers enabled and disabled, both installed consumer suites, pinned
  independent format regressions and local release readiness.
- Record tested revisions, commands, observed results and limitations in
  durable documentation. Distinguish local edit checks from independent
  format evidence. Update usage, status and only the verified roadmap
  leaf. Keep 4.1.7, WD-005 and WD-006 open.

### Delivery

Use a development branch and commit tested increments. Verify that the
remote assignment is unchanged before normal fast-forward delivery.
Recheck affected tests after integration. Confirm all required CI jobs
on the delivered revision before the separate RULES.md reset. Verify
its exact contents, parent, remote tip and CI before completing DDM-96
in Codex. No format allocation, publication or force push. Stop there.
