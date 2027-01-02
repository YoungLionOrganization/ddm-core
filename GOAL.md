# Current goal

## DDM-93 · Exact numeric updates in nested StandardDDM values (10.2.6.5)

### Why this work

The ordered root API can add and subtract. The nested editor already
resolves fields, list and tuple indices, map values and tagged branches.
Callers currently have to extract, calculate and replace a nested number
themselves. Complete the arithmetic leaf of 10.2.6 using those existing
paths, the exact number primitives of 3.1.1–3.1.4 and the width planner.
Keep the transaction private and preserve type identity across growth.

### Scope and observable contract

1. Extend the public C++ NestedMutation API with addition and subtraction
   in mutate_standard_nested. Keep existing operation values and defaults.
   Use the typed value as operand and the existing optional expected
   value as a guard. Resolve each operation against the state left by its
   predecessors. A later failure must discard the entire private batch.
2. Support built-in INT, UINT and DECIMAL without native narrowing. Require
   the same type on both sides. Reject other types and custom identities
   without treating them as numbers of their physical base type. Keep
   integer sign extension correct, reject UINT underflow and retain the
   natural decimal scale. Interpret operands in the original width context
   even when the eventual result requires wider metadata.
3. Exercise registered field IDs and nested RECORD fields, sequence indices,
   MAP values and tagged branches using existing selectors. Preserve keys,
   siblings, registry, unrelated bytes and supported optional features.
   Never add a field, switch a UNION branch or coerce an incompatible type.
   Keep invalid paths, malformed operands, stale expectations and budget
   failures observable as errors. Unknown operations may not silently pass.
4. Reuse the nested writer's reject and reencode policies. Distinguish a
   wider integer payload from a wider LEN slot. Recompute enclosing sizes,
   including DECIMAL component lengths, across metadata width transitions.
   Never truncate, saturate or silently widen under the reject policy.
5. Use the caller's operation context throughout. Bound depth, work, value
   bytes, allocation and final output. Preserve cancellation and typed
   resource errors. Document operand lifetime, numeric limits, failure
   behavior, width policy, scale and cost.

### Verification and acceptance

- Demonstrate the missing public API against the prior installed headers.
  Check exact results with independent StandardDDM fixture inputs and
  locally calculated expected bytes. Include UINT 255 + 1, signed positive
  and negative sign boundaries, a carry beyond 64 bits and inverse changes.
  Test exact DECIMAL addition and subtraction with different exponents.
- Verify repeated paths and guards after successful prefixes. Check wrong
  kinds, missing values, malformed inputs, underflow, unknown operations,
  cancellation and resource limits. Compare the original bytes after
  failures. Exercise both policies at the one-byte LEN boundary, verify
  output with an exact cap and reject one byte less.
- Exercise the public interface as an installed consumer. Run focused
  Make checks, strict GCC and Clang checks, focused ASan/UBSan, both
  Release configurations, installed consumers, pinned independent
  conformance and readiness. Record commands, pins, outcomes and limits.
  Distinguish local arithmetic assertions from independent format cases.

### Boundaries and delivery

No new wire type, persisted semantic patch, implicit conversion, new path
syntax, standalone arithmetic engine or release. WD-012 remains open.
Leave the parent 10.2.6 and its other leaves unchanged. Commit each tested
increment on the development branch. Record usage, evidence and the exact
verified roadmap item. Compare remote assignment and ownership before
normal fast-forward delivery to main. Recheck integration and require all
delivery jobs to pass before the RULES.md reset. Verify the reset content,
parent, remote tip and all CI jobs before completing the Codex goal.
