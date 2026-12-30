# Current goal

## DDM-46 · Integer delta storage and replay (5.1.9.5)

### Purpose and limits

Compare the standalone first and second differences in 5.1.6.2–5.1.6.4
under the representative workload requirements in 5.1.9. The existing
pipeline driver cannot compare second differences or direct checkpoint
reads. Start at ba3e3ee. Use the public in-memory API and synthetic data.
Keep library behavior, default builds, installed targets and wire rules
unchanged. Do not assign format identifiers, recommend a universal
interval, change providers or publish. Keep 5.1.9 open for other codecs.

### Required outcomes

1. Reproduce the missing target. Add an optional C++20 benchmark under
   DDM_BUILD_BENCHMARKS and a bounded CTest smoke run. Reject invalid
   argument counts and malformed, zero or excessive repetition counts
   before emitting data. Keep dependencies out of the library.
2. Generate identical little-endian slots for each predictor. Include
   constant, increasing, accelerating, alternating extreme and irregular
   inputs. Exercise unsigned and two's-complement interpretations at
   one, eight and seventeen bytes. Include an unsigned reversal that
   needs a magnitude wider than the physical value.
3. Use four restart intervals covering every-value restart, pairs,
   partial final groups and a single block. Report 240 unique rows
   per sample. Separate logical size, checkpoints, sign and magnitude
   storage, bit width, native plan, scratch, total retained bytes and
   maximum and aggregate replay counts.
4. Measure planning, packing, sequential and permuted indexed reads
   separately. Visit every ordinal once in each order. Use exact work
   limits and compare every slot with the original input. Verify a
   one-step budget shortfall preserves output and a short checkpoint
   buffer fails without partial writes. No timing thresholds.
5. Provide a separate Python check using arbitrary precision arithmetic.
   Reconstruct every checkpoint, packed sign and magnitude byte,
   including high padding. Verify dimensions, replay and storage costs,
   matrix completeness and CLI rejection. Compare three Release samples
   across enabled and disabled provider configurations. Keep raw timing
   and correctness evidence distinguishable.
6. Check strict compilation, both regression builds, installed consumers,
   independent wire fixtures and release readiness. Document commands,
   tested revisions, representative results and limitations. Distinguish
   local transform evidence from file conformance. Synchronize roadmap
   and architecture and mark only the proven child.

### Delivery

Commit tested increments on a development branch. Confirm unchanged
remote assignment and ancestry before normal fast-forward delivery.
Require all main jobs on the exact delivered revision. Perform only
the isolated RULES.md reset, verify remote bytes and CI, then mark
DDM-46 complete and stop.
