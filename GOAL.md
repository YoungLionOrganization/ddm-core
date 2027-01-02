# Current goal

## DDM-94 · Typed field and collection lookup for nested edits (10.2.6.1)

### Objective and dependencies

DDM-93 uses NestedPathSegment to edit numbers in StandardDDM. The reader
can look up individual fields or ordinal children and stream scalar
paths. Callers still have to translate an editor path into separate
lookups to inspect a prospective target, including composite values.
Provide a single public read operation accepting the same typed segments
and returning a retained view. Use existing registry identity, scalar
key rules, nested readers and ownership facilities. Preserve the distinct
presence states of 3.1.6 and the existing scalar streaming API.

### Required behavior

1. Expose the selectors and lookup through the installed C++ reader
   header. Keep the writer source-compatible. Operate on StandardDDM
   field roots in both supported versions. Return a typed FieldValueView,
   absence or a DocumentError. Never write to the document. Validate the
   complete field root before returning a hit or absence, including
   unselected data and the tail. Reject other roots and unsupported
   selectors explicitly. Do not resolve references or external resources.
2. Select root fields and nested RECORD members by document-local ID or
   exact, unambiguous registry name. Never infer identity across documents.
   Preserve the original logical type, local custom type IDs and payload
   bytes including padding. Distinguish a missing field or ordinal from
   explicit NULL, empty values, zero and false. Reject descent through a
   scalar or a container of the wrong kind. Diagnose selector errors with
   a zero-based segment index without overwriting validation diagnostics.
3. Resolve zero-based LIST and TUPLE indices and read-only SET ordinals.
   Reuse the current typed MAP key selector to return its associated value
   without changing stored order. Match exact logical key type and current
   scalar identity, including padded integers. Validate supplied keys even
   for an empty map. Check UNION branch and DYNAMIC field selectors with
   their existing type expectations. Return conflict on stale expectations.
4. Bound traversal depth, registry and key work, materialization and input
   through ReadLimits and the reader's operation context. Check cancellation.
   Avoid copying every ancestor. Keep returned scalar and composite views
   valid after the reader and caller's original buffer are gone. Explain the
   lifetime, retained extent, validation cost and limits, including the
   distinction from streaming and the extra read-only SET capability.

### Verification and acceptance

- Establish the missing operation with a failing public consumer against
  the preceding installation. Test standalone reader-header usage and
  reuse of a path in an actual nested edit followed by lookup.
- Use independently specified 1.0 and 1.1 fixture bytes. Exercise nested
  RECORD and LIST/TUPLE, MAP/SET, UNION, dynamic and custom values. Check
  exact type and bytes, late invalid input, ambiguous names, missing and
  wrong-kind paths, stale branches, invalid keys and unknown selectors.
  Include a retained result after source destruction and shared-storage
  identity where supported. Verify resource rejection, depth and cancellation.
- Run strict GCC and Clang checks, focused Make and ASan/UBSan tests,
  both Release builds, installed package consumers, pinned independent
  conformance and local readiness. Keep local path assertions separate
  from the independent format regression results. Document the tested
  source revision, dependencies, controls, commands, results and limits.

### Boundaries and delivery

Implement only the typed lookup leaf 10.2.6.1. Keep 10.2.6 and the
broader object, section and schema paths of 10.2.6.2 open. No persistent
path grammar, wire change, new registry identity policy, hash guard,
mutation opcode or release. WD-012 remains open.

Review and commit tested increments on a development branch. Update
usage, evidence, status and the verified roadmap leaf. Check that the
assignment on main is unchanged before ordinary fast-forward delivery.
Recheck integrated tests and all required CI jobs. Follow RULES.md
with a separate goal reset. Verify its exact contents, parent, remote
tip and CI before completing DDM-94 in Codex. Stop at that point.
