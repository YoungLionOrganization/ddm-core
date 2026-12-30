# Current goal

## DDM-39 · Bounded ordered transform execution (5.1.7.5)

Start at c5ec06e after DDM-38. Connect the installed binary plans to
the existing Zstd and AES-256-GCM providers through an explicit ordered
in-memory pipeline. Implement the architecture example end to end.
Make intermediate limits and inverse ordering observable to callers.

### Authority and boundaries

Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only references.
WD-013 stays open. The caller owns trusted pipeline parameters, key
management and associated data. No serialized plan, new wire IDs,
automatic profile selection, new cryptography or release. Preserve all
existing file readers and writers. Keep 5.1.7 open for general native
dictionary and RLE composition. A byte-preserving wrapper around an
existing PackedDDM file does not implement those logical stages.

### Required execution contract

1. Expose C++20 installed operations for forward and inverse execution.
   Provide an explicit versioned stage order and compatibility rules.
   Accept opaque bytes, fixed-width UINT frame-of-reference followed by
   bit packing, and first-order unsigned restart deltas with packed
   magnitudes. Reuse binary helpers and checked descriptor arithmetic.
   Allow optional Zstd then optional AES-GCM. Reject unsupported or
   reordered stages, duplicates, missing dependencies, incompatible
   plans and revisions. Do not silently fall back to weaker transforms.
2. Use trusted caller context on inverse including exact logical and
   intermediate sizes. Preserve all bytes including leading high zeros
   in wide slots. Cover checkpoints, signs and base together with the
   packed payload when wrapping. No native struct serialization.
3. Validate shapes and enforce explicit element, logical, intermediate,
   stored and reconstruction work limits before unbounded work or
   allocation. Include the uncompressed inner buffer in accounting.
   Bound delta replay even for a huge interval. Reject excess or short
   buffers, corrupt padding and invalid intermediate arithmetic.
   Return an owned result only on success. Document allocation bounds
   and what depends on caller trust.
4. Inverse execution must authenticate the complete encrypted buffer
   before invoking decompression or numeric decoding. Require the
   expected protection mode, key and caller AAD contract. Use existing
   provider nonce generation. Prove tampering and wrong AAD fail and
   distinguish disabled providers from malformed inputs. Exercise
   authenticated malformed compressed data as well as bad tags.

### Evidence and delivery

5. Start with a failing client. Add exact byte checks for frame and
   delta layouts, empty opaque bytes, wide slots and short final blocks.
   Test malformed order, incorrect parameters and dimensions, short
   budgets, invalid reconstruction, provider absence and enabled full
   composition. Preserve independent PackedDDM dictionary and run-length
   fixture bytes through the opaque path. Document the operation matrix.
6. Compare installed clients against independent Python integer packing
   for at least 100 numeric sequences, including slots beyond 64 bits.
   Verify exact inner bytes and inverse results and reject a deliberately
   wrong expectation. Separate these checks from file conformance.
7. Run strict Make and Clang checks, ASan and UBSan, provider-enabled
   and disabled Release CTest and installed consumers, independent corpus,
   lazy, mapped, buffered and large Blob suites. Document revisions,
   procedures, results and limitations. Ensure the new suite runs in CI.
8. Commit tested increments on a development branch. Update evidence,
   status, architecture and only verified roadmap scope. Verify roadmap
   sync, readiness, assignment CI, integrated diff and remote criteria.
   Deliver by ordinary fast-forward to main.
9. Require successful delivery CI on the exact revision before the
   isolated RULES.md reset. Verify remote parent, idle bytes and reset
   CI before completing the native goal and stopping this run.
