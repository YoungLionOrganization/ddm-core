# Current goal

## DDM-91 · Atomic ordered root-field transactions (10.2.8.1)

### Objective and scope

The existing apply_field_delta API checks all guards against the source and
allows each registered field once. A caller that wants to increment a value,
test the new value, and change the same field again must manage intermediate
documents and rollback. Add an opt-in ordered transaction for the existing
StandardDDM field-root operations in 10.2.4. Make ordering, limits and
failure observable through the public C++ API and installed package.

Use the existing FieldDelta and FieldExpectation types and canonical value
semantics. Retain apply_field_delta and its duplicate-ID rejection. Keep
edits in memory. Do not assign wire identifiers, persist semantic patches,
add paths, invoke external resources or change DeltaDDM mode 11. WD-012,
nested rollback vectors and unrelated migration policies remain open.

### API and execution

1. Expose apply_ordered_field_delta in include/ddm/semantic_delta.hpp with
   bounded options for operation count and cumulative staged document bytes.
   Accept optional SHA-256 guards over the exact source and final bytes.
   Guards requiring an unavailable provider must fail closed. Ordinary
   unguarded transactions must work with providers disabled.
2. Apply SET, REMOVE, ADD and SUBTRACT in caller span order. For each step
   read guards and operands from the immediately preceding private state.
   Support repeated IDs and interleaved updates, including removal and
   reinsertion of a declared field. Distinguish missing from present empty.
   Preserve existing per-step validation, registry, version, metadata widths,
   optional envelopes and numeric semantics. Never silently skip a malformed
   intermediate value even when a later SET would replace it.
3. Return the final validated bytes only after every operation and the final
   digest guard succeed. On failure return a typed error, include the
   zero-based step index for step failures, and preserve field diagnostics.
   Do not mutate caller inputs. Specify empty batch behavior. Keep the
   snapshot-based API source compatible with its existing behavior.
4. Reuse the existing reader, mutation and checked arithmetic paths. Bound
   private staging without retaining the entire history. Respect file and
   value limits and a shared operation context across the batch, including
   cancellation, cumulative work, allocation and output budgets. Document
   how intermediate states count, the performance cost and failure behavior.

### Measurable checks

- First reproduce the missing ordered behavior using the baseline API.
  Show that the original API still rejects duplicate fields while the new
  one accepts a dependent sequence and rejects a stale or reordered guard.
- Use pinned independent StandardDDM 1.0 and 1.1 inputs. Compare exact
  expected output bytes without deriving them from the transaction under
  test. Verify removal, empty reinsertion, canonical equality, arithmetic
  growth and at least one late arithmetic failure. Check optional data,
  malformed edits, a wrong final digest, a wrong base and original bytes.
- Exercise exact and insufficient cumulative staging limits, operation
  limits, resource exhaustion and cancellation. Check live scratch release
  and no partial result after a successful prefix followed by failure.
- Exercise the installed public API, strict GCC and Clang checks, Make,
  sanitizer tests, both Release provider configurations, installed consumers
  and the independent conformance corpus. Preserve counts, commands, pins,
  implementation paths and limitations in durable documentation. Run local
  readiness without publishing a release.

### Delivery

Update usage, implementation status and the verified leaf in ROADMAP.md.
Review each increment, keep commits buildable and verify the original goal
on remote main before normal fast-forward delivery. Require successful CI
before the separate RULES.md reset. Verify the reset contents, parent and
remote CI before marking DDM-91 complete with native Codex control. Stop.
