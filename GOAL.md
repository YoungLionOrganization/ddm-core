# Current goal

## DDM-49 · Physical layout access and encoding benchmark coverage (5.1.9.8)

### Scope

Start at bcc9c18. Complete the measurement gap identified in DDM-48
using all three PhysicalDescriptor alternatives from 5.1.7.4. Audit
the existing 5.1.9 children together against currently implemented
shared encodings. Reuse the public APIs. Keep the default build,
installed package, library and file formats unchanged. Do not activate
WD-013, create wire identifiers, select a default layout or publish.

### Required outcomes

1. Demonstrate the missing target. Add an optional C++20 executable
   and smoke CTest under the existing build switches. Limit synthetic
   data and repetitions. Reject malformed, excessive, zero, missing
   and extra arguments before output.
2. Exercise SMALL_INLINE, sparse and tiled layouts with at least three
   widths, including one above machine width. Use four cases per
   family. Include empty and full slots, sparse gaps and dense ordinals,
   row-major and clipped rectangular tiles, and an oversized tile.
   Produce 36 unique CSV rows per repetition.
3. Construct caller-owned payloads independently of locate_physical.
   Verify every ordinal sequentially and in a deterministic permutation
   against the generated ranges and original bytes. Preserve the
   distinction between a stored empty value and a sparse gap. Check
   clipped edge placement without fictitious padding.
4. Report logical, payload, native context, descriptor and retained
   bytes. Time measurement and both traversals separately including
   API validation. Explain exclusions, complexity and synthetic scope.
   Reject invalid descriptors, short budgets, incorrect payload
   extents and out-of-range ordinals without timing thresholds.
5. Independently recompute every range and cost using Python. Verify
   matrix completeness, invalid CLI calls and deterministic equality
   for three Release repetitions with providers enabled and disabled.
6. Provide one reproducible command to check the full 5.1.9 matrix.
   Run the existing seven drivers and their checks alongside this
   one in both configurations. Preserve disabled-provider semantics.
   Map supported public operations and layout families to evidence.
   Mark the parent only if all children pass and all implemented
   shared encoding families are covered. Keep unimplemented roadmap
   items and unrelated profile-specific work separate.
7. Run strict compilation, provider regressions, installed consumers,
   independent wire fixtures and release readiness. Record commands,
   tested revisions, representative costs and limitations outside
   GOAL.md. Synchronize architecture and roadmap references.

### Delivery

Commit reviewed increments on a branch. Verify unchanged assignment
and ancestry before fast-forward delivery. Require successful main
CI on the delivery revision before the isolated RULES.md reset.
Verify remote reset bytes and CI before completing DDM-49 and stop.
