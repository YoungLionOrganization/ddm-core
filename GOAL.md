# Current goal

## DDM-44 · Prefix and front coding measurements (5.1.9.3)

### Purpose

Extend 5.1.9 with the ordered byte-string operations from 5.1.7.3.
Measure how restart spacing trades suffix savings against replay work
for both reference modes. Neither the pipeline nor capacity benchmark
covers these operations. Start from e4de26b. Keep the public API,
wire decisions, installed outputs and default builds unchanged. Leave
5.1.9 open for remaining standalone encodings. Do not select a default
interval, publish a release or change any provider requirement.

### Required outcomes

1. Demonstrate the missing benchmark target before implementation.
   Add a dependency-free C++20 executable under DDM_BUILD_BENCHMARKS
   and a smoke CTest when testing is enabled. Accept only a bounded
   positive repetition count and reject invalid calls before output.
2. Generate at least five deterministic distributions of ordered byte
   strings. Include empty and duplicate values, embedded zeros, common
   namespaces, locally grouped prefixes, and poorly compressible bytes.
   Compare identical values under anchor and previous modes. Preserve
   input order. Document the generator and upper bounds.
3. Use four restart intervals covering one, two intermediate spacings
   with partial final groups, and a single block larger than the input.
   Emit 40 distinct CSV rows per repetition. Report logical, suffix,
   native record, table control and scratch costs separately. Include
   total retained representation, restart count, maximum and aggregate
   replay steps. Explain all exclusions and avoid double counting.
4. Check plan fields, each offset, longest shared prefix and exact
   suffix bytes independently of decoding. Validate full tables and
   compare every decoded value including its length against the
   original in sequential and permuted order. Use exact replay budgets.
   Time planning, packing, validation and both traversal orders separately.
5. Prove a one-step budget shortfall leaves output intact. Reject
   corrupt metadata and inadequate scratch space. Check invalid CLI
   calls, matrix completeness and deterministic metrics using a separate
   script. Timing values must never determine pass or fail.
6. Run three Release repetitions per configuration with optional
   providers enabled and disabled. Verify deterministic equivalence,
   record representative data and reproduction instructions, and
   distinguish synthetic measurements from wire conformance checks.

### Verification and delivery

Check strict compilation, both regression builds, installed consumers,
independent fixtures and release readiness. Record tested core and
companion revisions, results and limitations. Synchronize architecture
references and check only the proven child. Commit reviewed increments
on a development branch. Confirm remote ancestry and assignment bytes
before fast-forward delivery to main. Require successful CI at the
delivery revision, then perform the isolated RULES.md reset. Verify
remote reset bytes and all jobs before completing DDM-44 and stopping.
