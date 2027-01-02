# Current goal

## DDM-97 · Remove unused local field declarations (4.1.7.1.1)

### Priority and dependencies

The P0 lifecycle task 4.1.7.1 covers creation, retirement and removal.
Split out the unused-declaration operation as 4.1.7.1.1. The current
bootstrap and 1.1 registry rules suffice for this operation. Persistent
retirement, ID reuse policy and scope creation require separate work
under WD-005 and WD-006. Leave those decisions open.

DDM-95 can bind a declaration and DDM-96 can add or rename list fields.
A declaration absent at the root can still be necessary inside a RECORD.
Allow callers to request a batch of local IDs for removal only when the
unchanged body remains valid without every one of those declarations.

### Public behavior

1. Expose an installed C++20 writer API accepting source bytes, a span
   of local field IDs, an output byte ceiling and ReadLimits. Return
   one new byte vector or a DocumentError. Never modify the source.
   Support StandardDDM field roots in 1.0 and 1.1 and 1.1 StandardDDM
   and PackedDDM list registries. Reject schema layouts, containers and
   unsupported profiles or versions. No automatic conversion.
2. Require a valid input even for an empty batch. Empty requests return
   identical bytes. Reject unknown IDs and duplicates. Preserve every
   surviving declaration in order, including its exact name, local type,
   numeric ID and any padding in stored values. Never delete values,
   renumber fields or change metadata widths. Keep all list or field
   body bytes identical.
3. Detect use at the root and in nested data through the existing reader
   validation rules. A NULL field still uses its declaration. Check the
   entire candidate including later items, nested-only RECORD members
   and indirect use through composite or dynamic values. One live ID,
   stale ID or malformed value must prevent the whole result. Do not
   infer usage from name matches or byte patterns.
4. Remove the required 0x0001 list envelope when no declarations remain,
   as zero-count list descriptors are invalid. Keep required custom
   type tables byte-exact and in place relative to the surviving data.
   Reject nonempty edits with opaque optional features whose dependencies
   cannot be established. Reject unsupported required features. Never
   interpret opaque bytes as a known registry.
5. Use bounded staging, checked extents, the existing reader and writer
   infrastructure, and operation-wide accounting. Honor cancellation,
   work, allocation, output, field count and validation limits. Charge
   successful output once, release temporary resources on failure and
   never expose a partial result.

### Verification

- Demonstrate the missing operation against the previous installed
  headers. Add a native CMake test, focused Make target and installed
  package test. Exercise actual public calls. Compare whole expected
  files using pinned independent examples and explicit local variations
  prepared without the writer. Include 1.0 and 1.1 field and list cases.
- Cover partial and final declaration removal, multiple IDs in reverse
  request order, a duplicate name, empty batch, missing or repeated IDs,
  live root and nested members, mixed live and unused requests, late
  malformed data, opaque and required envelopes, custom types, Packed
  layout preservation and schema rejection. Reopen successes and check
  bindings or values. Include exact and failing budget boundaries and
  source immutability checks.
- Run strict GCC and Clang checks, clean Make, focused ASan/UBSan,
  both provider configurations in Release, installed consumers,
  independent corpus and readiness. Record commands, pins, tested
  revision, observed results and limits outside the goal. Separate
  local operation evidence from independent format regressions.

### Delivery and closure

Commit tested increments on a development branch. Synchronize the new
architecture and roadmap child ID. Mark only verified scope, leaving
4.1.7.1 open. Update usage and implementation status. Verify the original
assignment on remote main before normal fast-forward integration.
Rerun affected tests and verify every required CI job at delivery.
Follow RULES.md for a separate reset. Check its exact contents, parent,
remote tip and CI before completing DDM-97 in Codex. Stop there.
No new wire grammar, release, force push or changes to sibling repos.
