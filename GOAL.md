# Current goal

## DDM-64 · Bounded forward-only Blob transfers (5.2.6)

Build on 5.2.1 and 5.2.2.3. The existing mode 10 range reader can
consume a known file extent without seeking. The exact cursor writer
offers only raw or Zstd output and no logical digest. A pipe producer
cannot replay its input to compute a digest after writing. Close this
gap using the common writer and demonstrate both directions on pipes.

### Contract and boundaries

1. Add a public exact cursor operation for format 1.1 mode 10. Accept
   the logical byte count, positive chunk size and an assigned codec.
   Allow callers to request incremental SHA-256 of the logical payload.
   Return logical and encoded transfer counts relative to the starting
   positions, and a digest only on requested, complete success.
2. Use the existing codec mappings, chunk CRCs and frame limits. Keep
   old cursor and iostream APIs, EOF conventions and byte encodings.
   Include raw, Zstd, LZ4 and Deflate when available. Report unavailable
   required providers before consuming input or writing a prefix.
3. Require matching contexts. Charge input and output once, respect
   cancellation and checked extents. Use caller chunk bounds and the
   operation budget. Do not spool to disk, buffer the whole document,
   rewind, probe a following record or take ownership of either stream.
4. Explain partial writes, confirmed cursor counts on failure, reader
   range validation and the distinction between logical digest, stored
   integrity and authentication. Never publish partial results.
   Keep WD-029, authenticated mutation, new codecs, unknown lengths and
   format decisions outside this assignment.

### Acceptance and evidence

- Start with a failing client. Test nonzero cursor origins, exact bounds,
  short positive transfers, trailing data, empty input, multi-chunk and
  final short chunks. Compare the raw encoding and a cross-chunk read
  with ddm-conformance blob-chunks.md. Check a known SHA-256 value.
- Exercise each available codec through the forward reader. Cover
  unsupported providers, invalid chunk sizes, context mismatch,
  cancellation, short input, output exhaustion and late CRC failure.
  Check counts and failure behavior. Never expose a success report on
  error. Prove no seeking and preserve the next input byte on success.
- Run targeted tests, strict builds and sanitizer checks, then Release
  builds with providers and mmap enabled and disabled, installed clients
  and the independent corpus. Record revisions, test commands and
  outcomes separately for native contracts and format regressions.
- Document usage and limits. Review the exact 5.2.6 evidence before
  updating ROADMAP.md and synchronized architecture references. Run
  release readiness without publishing. Leave concurrency work open.
- Deliver by fast-forward to main. Verify the exact assignment, delivery
  and CI. Apply RULES.md with an isolated goal reset, verify remote bytes,
  parent and reset CI, then complete DDM-64 and stop.
