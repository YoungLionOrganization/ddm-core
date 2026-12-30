# Current goal

## DDM-42 · Measure ordered encoding pipelines (5.1.9.1)

### Purpose and boundary

Extend the representative distribution work in 5.1.9 with the complete
revision 1 matrix from 5.1.7.5 and 5.1.7.6. Existing PackedDDM layout
measurements do not exercise these in-memory combinations. Compare their
costs on identical logical slots and show exactly what each number counts.
Use the public pipeline as shipped on 7f9d083. Keep library behavior,
installed interfaces, default build footprint and file bytes unchanged.
Leave 5.1.9 open for the rest of the shared encodings. Do not select a
default codec, assign wire IDs, alter provider policy or publish a release.

### Deliverables and acceptance

1. Reproduce the missing measurement target. Build an opt-in executable
   under DDM_BUILD_BENCHMARKS with no new dependency. Register a small
   correctness run when tests and benchmarks are enabled. Reject malformed,
   zero and excessive repetition counts before doing work.
2. Generate fixed-width little-endian slots deterministically. Include
   constant, long runs, low-cardinality scattered values, increasing
   values and full-width noise. Use a partial final restart group. Record
   seed, dimensions, interval and resource bounds. Never read user files.
3. Exercise opaque, frame plus bitpack, delta plus bitpack, dictionary and
   RLE with each of plain, Zstd, AES-GCM and Zstd then AES-GCM. Require
   100 distinct distribution/start/wrapper rows per sample. Explicitly
   identify unavailable combinations and verify the provider error.
   Do not turn unavailable rows into zero-cost samples.
4. Report machine-readable raw samples with complete encode and decode
   times including applied wrappers. Show logical bytes, inner bytes
   including all references, counts, bases, signs and checkpoints, final
   stored bytes, retained control metadata and total retained cost.
   Account for protection overhead and avoid double counting intermediate
   data. State platform dependencies and exclusions.
5. Validate every decoded byte against the generated source in order.
   Also check a deterministic permutation of every slot against that
   oracle. Measure and label the cost of random lookup via whole-block
   reconstruction, without suggesting a native seek operation. Bound the
   number of timed probes. Keep validation failures fatal.
6. Exercise negative controls for output mismatch and insufficient limits.
   Check matrix uniqueness, size accounting, availability and CLI errors.
   Run Release samples with both optional providers enabled and disabled.
   Preserve representative results and reproduction steps without speed
   thresholds or machine-independent performance claims.
7. Recheck provider builds, installed consumers, independent fixtures and
   readiness. Pin source and companion revisions in durable evidence.
   Synchronize architecture, roadmap and implementation status. Check
   only the child supported by observed results.

### Delivery

Commit reviewed increments on a working branch. Verify unchanged assignment
and remote ancestry before fast-forward delivery. Require all main CI jobs
on the exact delivery revision. Follow RULES.md for the isolated reset,
verify remote bytes and CI again, then complete DDM-42 and stop.
