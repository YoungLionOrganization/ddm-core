# Current goal

## DDM-47 · Direct bit packing and frame measurements (5.1.9.6)

### Scope

Start at b104ae4 after the 5.1.9.5 handoff. Compare the standalone
operations from 5.1.5 and 5.1.6.1 under 5.1.9. Pipeline measurements
do not expose native ordinal reads, nullable masks or signed frame
bases. Use existing public APIs on bounded synthetic data. Keep the
library, installed surface, default build and wire contracts unchanged.
Do not assign IDs, select a default policy, publish or change providers.
Leave the parent open pending review of remaining layout coverage.

### Required outcomes

1. Demonstrate the missing benchmark target. Add an opt-in C++20
   executable and smoke CTest under the existing build switches.
   Reject missing, malformed, zero, excessive and extra arguments
   before emitting data. Avoid new library dependencies.
2. Cover direct unsigned packing, masked unsigned packing and frames
   in both unsigned and two's-complement order. Use at least nine
   bit widths spanning sub-byte, byte, 64-bit and wider slots through
   136 bits. Use constant, clustered, extreme and irregular inputs.
   Keep exact slot bytes consistent across dense cases. Include final
   partial bytes and non-byte-aligned masks. Produce 144 unique CSV
   rows per repetition for a four by nine by four matrix.
3. Verify every ordinal sequentially and in a deterministic permutation.
   Distinguish missing, NULL, numeric zero and ordinary values. Check
   that masked nonvalues preserve destination bytes. Test dirty padding
   and short outputs with unchanged destinations. Bound allocations
   and document operation-specific validation costs.
4. Report packing and traversal times, planning and view setup where
   applicable. Count base, masks, packed bytes and native controls
   separately and give total retained representation. Avoid double
   counting and document excluded memory. State how signed order
   interprets partial-width slots. No speed thresholds.
5. Independently reconstruct masks, minimum bases and packed bytes
   including padding with arbitrary precision arithmetic. Check CLI
   failures, coverage, sizes and deterministic equality across three
   Release samples per provider configuration. Preserve representative
   measurements and reproduction steps outside this assignment.
6. Check strict compilation, both provider regressions, installed
   consumers, independent fixtures and readiness. Record revisions,
   results and limitations. Separate synthetic checks from wire
   evidence. Synchronize architecture and roadmap references and
   check only the verified child.

### Delivery

Commit tested increments on a branch. Verify unchanged assignment
and remote ancestry before fast-forward delivery. Require successful
CI on the exact delivery SHA before the isolated RULES.md reset.
Verify remote reset bytes and all jobs before completing DDM-47.
Stop after this assignment.
