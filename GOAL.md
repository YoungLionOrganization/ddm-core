# Current goal

## DDM-99 · Merge local scalar type registries and import selected values (4.1.7.2.2)

### Why this is next

P0 task 4.1.7.2 requires explicit collision handling and atomic
declaration plus value. DDM-98 can declare new custom types on an
existing StandardDDM 1.1 field root. A caller combining two documents
still has to reconcile local numbers, stable identities, existing
definitions and the fields that use them. The three independent
type-registry.md examples demonstrate why numeric equality is insufficient.

Split out 4.1.7.2.2 for an explicit, in-memory scalar registry merge.
Use the existing 1.1 type descriptor and field frames. Leave the parent
open for schema declarations and broader registry operations. No
persisted remap, inheritance, retirement, aliases, new wire identifiers,
automatic revision policy, compound identity or schema decisions.
WD-005 and WD-006 remain open. Do not change sibling repositories,
release metadata or provider policy.

### Public contract

1. Add an installed C++20 writer operation taking borrowed destination
   and donor bytes, explicit registry expectations and target metadata,
   caller-selected type and field ID mappings, ReadLimits and an output
   byte ceiling. Return one complete document or a DocumentError. Do
   not modify either input. A type-only merge is valid.
2. Fully validate both inputs. Support StandardDDM 1.1 field roots
   with a required scalar type table in the donor and room for custom
   IDs in the destination. An absent destination table can be created.
   Check donor and destination registry identities and revisions against
   the caller's expectations. Keep an existing destination registry ID
   and take its output revision from the caller. Reject stale inputs,
   identity replacement, unsupported profiles, versions and widths.
3. Require one explicit mapping per donor type in increasing donor
   local ID order. Accept reordered destination numbers. Reject absent,
   duplicate, extra, built-in or conflicting assignments. Never infer
   equivalence from display names or local numbers. Reuse an occupied
   destination slot only if namespace bytes, stable type ID, type revision
   and scalar base agree. Retain its display name. A matching identity
   cannot be installed again under a different ID. Distinct identities
   can be imported at free IDs even when their old local numbers collide.
4. Allow selected present, statically declared custom scalar fields
   to be copied to fresh destination field IDs in the same operation.
   Preserve names and raw value bytes, including integer padding and
   empty values. Use the mapped type in the declaration. Do not emit
   an extra TYPE in the value frame. Explicitly reject missing fields,
   repeated selections, occupied IDs, built-in or dynamic selections
   and unsupported compound donor definitions. Reject DECIMAL payload
   transfer across different LENGTH_WIDTH contexts. Avoid implicit
   conversions and widening.
5. Preserve all destination metadata widths, old declarations, values
   and envelope order. Replace a required table in place or append one
   on creation. Reject opaque optional 0x0002 collisions, unsupported
   required features and opaque donor metadata that cannot be merged.
   Keep unrelated optional destination data byte-exact. Validate the
   complete result before committing any output charge.
6. Share the declaration writer and existing reader. Bound all mapping
   and value staging, avoid repeated full scans per field and enforce
   field, file, header, value, validation and output limits. Honor shared
   allocation, work and cancellation budgets. Release temporary charges
   on failure, return no partial bytes and charge successful output once.
   Preserve the existing declare_standard_types contract.

### Tests and evidence

- Demonstrate the missing public operation against the previous installed
  headers. Exercise CMake, focused Make and installed DDM::Core calls.
  Use all three independent type-registry.md vectors and local variants.
  Compare complete outputs to hand-built bytes. Reopen results and verify
  effective types, names and frame bytes. Cover creation, reuse without
  new definitions, interleaved new IDs, type-only and selected imports.
- Test stale metadata, incompatible bases, duplicate identity under
  another number, invalid maps, unsupported roots, opaque metadata,
  malformed unselected data, empty versus absent fields, numeric
  padding, width overflow, DECIMAL width safety and budget boundaries.
  Include a late failure in a batch and prove source immutability.
- Run strict GCC and Clang checks on changed C++ units, clean Make,
  focused ASan/UBSan, both Release provider configurations, installed
  consumers, independent corpus and readiness. Distinguish local API
  checks from general format regression results. Record tested revision,
  fixture pins, commands, outcomes and limitations in durable evidence.

### Delivery and closure

Commit verified increments on a development branch. Document usage,
update implementation status and synchronize architecture and roadmap.
Mark only the verified child. Compare the remote assignment with this
one before integrating by normal fast-forward. Rerun affected checks
after delivery and require all CI jobs on its exact revision. Follow
RULES.md with a separate GOAL.md reset. Check its sole path, contents,
parent, remote SHA and CI. Complete DDM-99 in Codex only then and stop.
