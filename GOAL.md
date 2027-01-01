# Current goal

## DDM-77 · Read a verified batch of distinct physical layouts (7.1.9.4)

An application can already discover candidate physical keys for one
SchemaDDM block. It still has to validate the association for every
file and translate global row positions itself. Provide a read-only
C++ batch over an explicit sequence of independently stored blocks.
This is an in-memory view of existing documents. It assigns no bytes
or new meanings to SchemaDDM records or catalog entries.

### Input and validation

1. Accept a stable trusted catalog directory and a nonempty ordered
   span of caller-supplied file paths paired with complete catalog keys.
   Reject mixed logical IDs or revisions and zero physical components.
   Permit different physical IDs, physical revisions, modes, row counts
   and field orders. Permit repeated keys and zero-row blocks.
2. Check each exact catalog key and validate every source document
   including payloads before exposing any rows. Enforce SchemaDDM 1.1,
   logical identity and the DDM-76 physical equality rules including
   all widths, fields, defaults and feature envelopes. Never substitute
   the latest layout or infer a key by scanning the directory. A missing
   or corrupt later entry must invalidate the whole open.
3. Require explicit block, aggregate source byte and row limits. Bound
   each catalog open separately. Use checked arithmetic, shared reader
   limits and context, cancellation, work and retained allocation
   accounting. Release readers and index charges on failure and when
   the view is destroyed. No writes, implicit paths from data, or
   multi-file transaction or snapshot guarantees.

### Access

4. Preserve input order. Build a bounded cumulative row index once.
   Locate a global zero-based row in logarithmic block comparisons,
   skipping empty blocks. Return original block ordinal, exact key,
   local row and access to its retained reader. Out-of-range lookup
   must be distinguishable from an absent field. Keep stored and
   default-resolved field access separate and address fields by ID.
   Do not reopen paths or concatenate or re-encode documents per read.
5. Document backing lifetime, descriptor versus logical compatibility,
   diagnostics, limits, complexity and the responsibility to keep all
   inputs stable. Leave the existing catalog APIs source compatible.

### Verification and delivery

- Start with a failing native client on the independent schema-catalog
  literal and derived one-row block. Add separate same-core controls
  for multiple modes, reordered fields, defaults, empty boundaries,
  repeated keys and physical revisions. Verify global to local mapping,
  exact and short limits, cancellation, cleanup, invalid source rows,
  wrong descriptors, logical mismatches and missing or corrupt keys.
- Exercise strict GCC and Clang checks, sanitizer and Makefile targets,
  Release builds and installed consumers with mapping and providers
  enabled and disabled and independent regression fixtures. Record
  commands, pinned revisions and observed outcomes. Update status,
  architecture and roadmap. Keep in-document mixing, 7.1.9 and WD-027
  open. No format decision, release or follow-on assignment here.
- Verify readiness and fast-forward delivery to main. Check exact CI
  and the accepted assignment before the isolated RULES.md reset.
  Verify remote history, bytes and CI before closing DDM-77 in Codex.
