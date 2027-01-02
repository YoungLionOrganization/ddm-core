# Current goal

## DDM-98 · Declare custom types and field values together (4.1.7.2.1)

### Priority and limits of the assignment

P0 registry work in 4.1.7.2 requires atomic declaration plus value.
The standalone 1.1 encoder can build required feature 0x0002 and the
field editor can add declarations referring to an existing table.
An application with an existing StandardDDM field document needs to
publish new local types and their first values without rebuilding every
old value or exposing an intermediate document. Split out this operation
as 4.1.7.2.1. Keep schema declaration and registry merging open under
4.1.7.2. Preserve the decisions tracked by WD-005 and WD-006.

Use the current FORMAT-1.1.md local type registry, field framing and
bootstrap rules. Change no wire assignments. Do not introduce automatic
revision selection, ID remapping, inheritance, alias or retirement rules.
Do not modify sibling repositories, release metadata or provider policy.

### Observable contract

1. Add a C++20 writer API available to installed consumers. Accept
   borrowed source bytes, an explicit expected registry state (absent
   or exact registry identity and revision), a caller-supplied target
   registry identity and revision, one or more TypeDefinition additions
   and optional StandardField additions with their raw payloads. Include
   an output ceiling and ReadLimits. Return exactly one new byte vector
   or a DocumentError. Leave all input bytes unchanged.
2. Require a valid StandardDDM 1.1 field root. Require TYPE_WIDTH at
   least two. Reject unsupported versions, profiles, list roots and
   invalid existing data, even if an addition might repair it. Refuse
   stale state or registry identity replacement. Do not silently widen
   metadata or select another local ID.
3. Initialize an absent required table or extend a matching one. Accept
   strictly increasing batches, including IDs between existing entries.
   Preserve existing definitions exactly. Enforce the registered ranges,
   positive revisions, nonzero identities, admitted bases, byte counts,
   valid UTF-8 and uniqueness of both local ID and the namespace, stable
   identity and type revision tuple across the final table. A display
   name change cannot disguise a collision. Type-only additions are legal.
4. Keep an existing table in its envelope position. Append a new one
   after existing envelopes. Optional 0x0002 remains opaque and prevents
   creation. Preserve unrelated optional payloads, flags and order.
   Unsupported required features fail. Retain all five metadata widths,
   field declaration order, existing value frames and padding.
5. Append new fields in caller order, with one value each. Resolve
   static and nested references using the complete final registries.
   A new compound type may use fields declared in this batch. Do not
   repeat TYPE in a registered field frame. Reject duplicate field IDs,
   unknown types, malformed names, values or nested members and slot
   overflow. Validate the complete candidate before returning bytes.
6. Bound staging by the wire header ceiling and configured limits.
   Honor input and output sizes, counts, value and validation limits,
   operation work, cancellation, allocation and output budgets. Fail
   without partial output. Release temporary charges on failure. Charge
   successful output once. Reuse existing encoders and reader validation.

### Verification and evidence

- Reproduce the missing API with the previous installed headers before
  implementation. Exercise the installed public interface through a
  native CTest, focused Make target and installed package consumer.
- Reconstruct the first independent type-registry.md file exactly from
  a local empty source. Test sorted interleaving, identity conflicts,
  stale expectations, opaque envelope positions, registry-only changes,
  padded integer preservation and a new RECORD using a same-batch field.
  Use independent examples and hand-built expectations. Check reopened
  bindings and validate success bytes, including existing value frames.
- Exercise a malformed final member or payload, unsupported input,
  request and width failures, exact output size and one byte less,
  resource exhaustion, cancellation and input immutability. Verify
  error paths never charge successful output or retain live allocation.
- Check strict GCC and Clang builds of changed C++ units, focused
  ASan/UBSan and clean Make. Run both Release provider configurations,
  installed consumers, independent corpus checks and readiness. Record
  actual commands, pins, tested core revision, outcomes and limitations.
  Separate direct operation checks from general format regressions.

### Integration and closure

Work in tested increments on a branch. Update the API guide, status,
architecture and generated roadmap references together with durable
evidence. Check only the verified child. Recheck remote assignment and
ownership before a normal fast-forward to main. Rerun affected checks
after integration. Require all delivery jobs to pass before the separate
RULES.md reset. Verify its sole path, bytes, parent, remote SHA and
all CI jobs. Complete DDM-98 in Codex only then and stop this run.
