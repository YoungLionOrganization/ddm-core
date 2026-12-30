# Current goal

## DDM-45 · VARINT and ZigZag access costs (5.1.9.4)

### Scope

Measure revision 1 of the standalone numeric transforms from 5.1.7.2
against the common requirements in 5.1.9. Start at cb8da6c. Compare
stream size and indexed access under explicit caller-side policies.
The public API decodes complete spans. Keep all offset experiments
inside the optional benchmark. Do not change the library, installed
package, provider requirements, wire grammar or default build. Leave
5.1.9 open for other standalone codecs. No publication or version bump.

### Acceptance

1. Demonstrate the missing target. Add a dependency-free C++20 driver
   under DDM_BUILD_BENCHMARKS with a CTest smoke invocation. Bound the
   repetition count and reject invalid calls before emitting output.
2. Generate identical deterministic little-endian slots for unsigned
   and two's-complement interpretation. Include one-byte, eight-byte
   and wider-than-machine slots. Cover small values, signed near-zero
   patterns, group boundaries and full-width variation. Exercise
   partial final blocks. Document dimensions and generation rules.
3. Validate complete encoded spans before deriving any lookup index.
   Compare the complete sequential decode byte for byte with input.
   Check every ordinal in a deterministic permutation against that
   oracle for dense, sparse and single-block offset policies. Use
   bounded spans and existing decoding operations. Do not claim
   native seek support. Report maximum and aggregate skipped values.
4. Publish raw CSV samples for every combination. Account for logical
   bytes, encoded groups, native plan, offset storage and total retained
   representation. Separately time plan, pack, validation, bulk decode,
   index construction and permuted lookup. State excluded costs. Avoid
   machine-dependent thresholds and automatic codec recommendations.
5. Check short byte budgets and truncated input with unchanged output.
   Independently verify encoded lengths with arbitrary precision
   arithmetic, including signed extremes. Check CLI failures, unique
   rows, offset costs and traversal counts. Compare all deterministic
   metrics across three Release repetitions with providers on and off.
6. Check strict compilation, provider regressions, installed consumers,
   independent fixtures and readiness. Preserve representative results,
   commands, tested source and companion revisions in durable evidence.
   Separate the synthetic oracle from file conformance. Synchronize
   architecture and roadmap, checking only the verified child.

### Delivery

Commit tested increments on a branch. Confirm remote ancestry and
unchanged assignment before normal fast-forward delivery. Require
successful main CI on the delivery SHA. Apply the isolated RULES.md
reset and verify remote bytes and CI again before completing DDM-45.
Stop after this assignment.
