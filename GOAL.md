# Current goal

## DDM-67 · Verified scalar projection from forward field roots (6.1.8)

Complete the StandardDDM field streaming review after the measured,
EOF-staged and ordered metadata increments. A selective path read skips
unselected payloads. Full validation consumes the same forward input.
A caller with a single pipe cannot currently obtain both results without
replaying the record. Provide a single-pass option that uses the existing
full traversal and delivers one requested scalar.

### Contract and implementation

1. Add a public DocumentReader operation for a known-size forward Standard
   field root, a root field ID, nested path, borrowed binary output and
   ReadLimits. Use the existing result and path conventions. Preserve
   selective projection, direct reader and full validator behavior.
2. Validate every supported sibling and later field under the same
   nested validation rules even when the requested path is absent.
   Resolve RECORD IDs, collection slots and dynamic tags through the
   existing traversal. Preserve declared local identity and exact payload
   bytes. Check MAP and SET uniqueness even for projected identities.
3. Consume the declared extent exactly on success with no seek, replay
   or following-byte probe. Return absence only for a validated root.
   Propagate invalid paths, malformed framing, late duplicate identities,
   short reads and failed writes. Document that output is provisional
   until success and may contain a prefix or a complete value on failure.
4. Share operation, validation and depth budgets across all fields.
   Charge output only for the selected payload. Retain only bounded
   metadata, transfer chunks and existing validation identity storage.
   Keep cancellation and cleanup effective. Do not spool or materialize
   the whole document. No new wire rules, profile or publication policy.

### Acceptance and evidence

- Begin with a failing client. Check selected and absent paths, direct
  and nested leaves, empty values, MAP keys, values and SET members.
  Include an independently sourced fixture, a malformed unselected value,
  a late duplicate, an exact boundary sentinel and negative budget cases.
- Exercise a multi-megabyte field with small transfers and verify bounded
  peak usage, output counts and cleanup. Check existing selective skipping
  and measured and EOF writer staging, validation and cleanup regressions.
- Run strict compiler checks, focused sanitizers, Release suites with
  mapping and providers on and off, installed consumers and independent
  cases. Record revisions, commands and observed results. Distinguish
  API behavior from wire evidence.
- Audit 6.1.8.1, all children of 6.1.8.2 and 6.1.8.3 and the surrounding
  6.1 field requirements. Close only supported nodes with complete
  descendants. Document remaining restrictions. Synchronize links and
  check readiness. Leave list mode work and release publication out.
- Deliver by fast-forward to main. Verify assignment and delivery CI,
  compare remote goal bytes and follow RULES.md for an isolated reset.
  Verify reset contents, parent and CI before completing DDM-67. Stop.
