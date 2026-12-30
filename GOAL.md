# Current goal

## DDM-48 · Serialized sequence layout measurements (5.1.9.7)

### Scope

Start at 510194c. Extend 5.1.9 from standalone transforms to all
supported StandardDDM and PackedDDM SequenceLayout writer combinations
in 5.1.1 and 5.1.2. Existing layout timing covers only a subset of
PackedDDM. Compare actual complete documents using the public writer
and reader. Preserve the existing benchmark interface, wire grammar,
library, installed package and default build. Leave 5.1.9 open for
specialized sparse and tiled access coverage. Do not introduce format
decisions, select a universal layout, change providers or publish.

### Required outcomes

1. Demonstrate the missing target and add an optional C++20 driver with
   a smoke CTest under the existing benchmark and test switches. Bound
   all data and repetitions. Reject invalid invocations before output.
2. Exercise Standard modes 0 through 4 and Packed modes 1, 2, 3, 7,
   8 and 9. Use identical logical UINT values for each layout across
   at least five deterministic distributions. Include long runs,
   repeated nonconsecutive values, mixed byte widths, zero and wide
   magnitudes. Explicitly account for fixed slot width normalization.
3. Require 55 unique CSV rows per repetition. Separate logical minimal
   bytes, actual value storage, serialized index bytes and all remaining
   framing. Include the complete file extent and verify the sums.
   Define the treatment of offsets, run counts and dictionary references.
   No native memory or speed claims based on file sizes.
4. Time encoding, opening, validation, sequential materialization and
   permuted indexed lookup separately. Validate every document. Compare
   every ordinal to the original numbers in both orders, including
   logical type. Check that a one-byte output shortfall fails, that a
   truncated document cannot validate, and that unsupported layout
   combinations are rejected.
5. Independently reconstruct exact document bytes in Python for each
   case. Verify mode headers, little-endian widths, adaptive boundaries,
   bit padding, run lengths, dictionary order and offset extents.
   Check malformed CLI calls and compare deterministic results across
   three Release repetitions with optional providers enabled and off.
6. Run strict compilation checks, both standard regression builds,
   installed consumers, independent wire fixtures and release readiness.
   Document commands, pinned revisions, representative costs, exclusions
   and limits. Separate local byte checks from independent conformance.
   Synchronize architecture and roadmap and check only the proven child.

### Delivery

Commit tested increments on a development branch. Verify unchanged
assignment and ancestry before fast-forward delivery on main. Require
successful CI on the exact delivered revision. Follow RULES.md for
the isolated reset, verify remote contents and CI again, then complete
DDM-48 and stop.
