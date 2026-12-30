# Current goal

## DDM-43 · Capacity table costs and relocation (5.1.9.2)

### Why this slice

The ordered pipeline measurements in 5.1.9.1 cannot quantify the cost
of reserving slots or rounding overflow values. Exercise the existing
5.1.8 public operations with the same logical inputs under competing
policies. Make retained bytes, validation work and migration costs visible
to callers. Keep 5.1.9 open for other encodings. No library or format
change, new provider, default policy, wire ID or release is authorized.

### Required behavior

1. Reproduce the missing measurement on the idle baseline 48a3853.
   Add an opt-in C++20 benchmark under DDM_BUILD_BENCHMARKS with a
   bounded CTest smoke run. Keep it out of installed packages and
   ordinary builds. Reject missing, malformed, excessive, zero and
   extra arguments before producing any samples.
2. Use at least five reproducible size distributions covering empty
   values, small local strings, capacity boundaries, frequent large
   values and rare large outliers. Use nonuniform binary content.
   Document counts, generation and budgets. Never consume user data.
3. Compare a fixed capacity sized to fit the largest item with whole
   and chunked overflow at two inline widths. Exercise exact and
   partial final chunks. Emit 25 unique rows per repetition in a
   machine-readable form. Include policy parameters and overflow counts.
4. Independently calculate logical, inline, tail, record and unused
   bytes. Check the complete plan, including native records, against
   those totals. Account separately for retained table controls and
   storage. State exclusions and avoid claims about on-disk size.
5. Time planning, packing, validation, sequential access, permuted
   access and relocation into disjoint storage separately. Include
   public validation costs. Verify all slots in both orders against
   original bytes and every chunk against the corresponding slice.
   Require relocation from a common fixed source to match directly
   packed records and payload, with the source still valid and intact.
6. Exercise rejection of undersized fixed capacity, insufficient storage
   and corrupt metadata. Fail on any unexpected result. Add repeatable
   checks for matrix completeness, independent byte arithmetic and CLI
   errors. No timing threshold may substitute for correctness.

### Verification and handoff

Run three Release repetitions under both provider configurations.
Compare all deterministic metrics across builds. Record representative
measurements, reproduction commands, limits, revision and caveats in
durable evidence. Check strict compilation, regression suites, installed
consumers, pinned independent fixtures and release readiness. Distinguish
the benchmark oracle from existing wire conformance evidence.

Synchronize architecture and roadmap references, marking only the tested
child. Commit reviewed increments promptly. Confirm unchanged assignment
and remote ancestry before fast-forward main delivery. Verify all CI
jobs on the delivered SHA before the isolated RULES.md reset. Verify
remote reset bytes and CI again before completing DDM-43 and stopping.
