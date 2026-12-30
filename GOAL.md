# Current goal

## DDM-34 · Second differences with bounded integer reconstruction

Start from a5ae37a after DDM-33. Complete 5.1.6.3, the last open
child of 5.1.6. The first-order helpers already provide checked
restart lookup. Add a second-order option for sequences with slowly
changing increments. For [100,102,105,109], retain base 100, the
first difference +2 and subsequent changes +1,+1.

### Authority and scope

Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only references.
This is an in-memory arithmetic transform. Use a versioned public plan
for the algorithm parameters, separate checkpoint, sign and magnitude
buffers and the established low-bit-first convention. Preserve DDM-33
public signatures, plan layout, first-order behavior and error contracts.
No wire IDs, version negotiation changes, stored descriptors, signed
packing grammar, time-series policy, releases or external dependencies.

### Planning and encoding

1. Provide documented, allocation-free noexcept planning, packing and
   indexed lookup in the installed binary interface. Accept nonempty
   little-endian fixed-stride signed or unsigned slots, explicit order
   and positive restart interval. Identify the supported in-memory
   algorithm revision and reject unsupported revisions at lookup.
2. Reset both predictors at each block. Preserve its checkpoint slot
   verbatim. The first change is an ordinary signed difference. Each
   later change is the current first difference minus its predecessor.
   Never carry a trend across a restart. Intervals one and two, short
   final blocks and intervals larger than the count must all work.
3. Determine the narrowest common positive magnitude width. Accommodate
   the extra bit needed for two opposing full-range differences, even
   beyond 64 bits. Use checked dimension arithmetic and exact bytewise
   computation without signed overflow or native narrowing. Keep zero
   nonnegative. Check capacities and overlap before modifying outputs.
   Preserve suffixes and clear high padding. Share existing arithmetic,
   extent and buffer checks where appropriate.

### Reconstruction and safety

4. Read only the requested path and global shape/padding. Respect
   ordinal modulo interval as the exact replay budget. Bound working
   memory to two caller-provided slots plus constant state. Validate
   every reconstructed value before returning it. A malformed earlier
   step must fail even if a later change could return to range.
5. Reject impossible dimensions, truncated or extra streams, invalid
   ordinals, dirty padding, negative zero, short budgets, insufficient
   scratch and output, aliases and signed/unsigned range violations.
   Leave final output unchanged on errors. Document validation scope,
   scratch effects and complexity. Prove independence of later blocks.

### Evidence and handoff

6. Start with a failing client. Add exact architecture and mixed-sign
   vectors, constant slopes, extreme oscillations, carry chains, restart
   boundaries and malformed inputs. Compare every ordinal against the
   original sequence. Exercise 9-, 17- and 33-byte slots. Run independent
   Python arbitrary-precision controls through installed libraries and
   a deliberately wrong expectation. Separate local arithmetic tests
   from unchanged file conformance.
7. Run strict Make, sanitizer checks, Release CTest and installed
   consumers with providers enabled and disabled, independent corpus,
   lazy, mapped, buffered and large Blob suites. Record pins, procedures,
   observations and limitations outside this file. Recheck frame and
   first-order regressions before marking 5.1.6 complete.
8. Commit tested increments on a development branch. Synchronize status,
   evidence, architecture and roadmap. Verify assignment CI, unchanged
   criteria, readiness and integrated diff. Fast-forward main normally.
9. Require all delivery jobs on the exact revision before the isolated
   RULES.md reset. Verify remote parent, idle bytes and all reset jobs
   before completing the native goal and stopping this run.
