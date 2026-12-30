# Current goal

## DDM-32 · Checked integer frame-of-reference encoding in memory

Begin at abacb24 after DDM-31. Implement 5.1.6.1 under reusable
encodings. DDM-30 supplied raw arbitrary-width unsigned packing.
Build the next shared primitive for clustered integer values. For
example, 1000000, 1000001, 1000005 and 1000009 should share one
base and four four-bit differences. Both the base and differences
must also work beyond native integer widths.

### Authority and boundaries

Use ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only
references. Reuse little-endian unsigned magnitude and signed
two's-complement slot semantics and the existing low-bit-first
packing convention. Expose the base and residual buffers separately
with explicit caller-supplied dimensions. This is an in-memory
transform. Assign no file header, type, mode, flag, persisted
descriptor or signed bit grammar. Preserve the Mode 8 width limit.
Exclude signed residuals, deltas, restarts, automatic profile
selection, optional masks, new dependencies and releases.

### Library outcomes

1. Provide checked public binary helpers for planning, encoding and
   indexed reconstruction. Use nonempty fixed-stride caller-owned
   byte slots and explicit unsigned or signed interpretation. Reject
   empty frames and zero width. Document lifetimes, exact extents,
   errors, overlap and complexity. Avoid heap allocation and native
   narrowing. Keep dependencies within the binary layer.
2. Select the numeric minimum as the base, preserving its exact
   physical bytes. Compute the mathematical maximum minus minimum
   using arbitrary-width byte arithmetic. Use the smallest unsigned
   residual bit width, with one bit for all-equal inputs. Return
   count, bit width and checked packed payload length. Include
   sign-crossing and full signed-range cases without signed overflow.
3. Encode into bounded disjoint destinations. Check all dimensions,
   output capacity and overlap before writing either buffer. Reuse
   checked bit extent and bit transfer code. Zero unused high bits,
   preserve suffixes and leave both outputs unchanged on error.
4. Reconstruct any ordinal without replaying other values. Return
   a complete original-width slot. Check ordinal, width, payload
   length, padding and addition overflow for both interpretations.
   Preserve caller output on every failure. Use constant scratch and
   work proportional to the slot width for lookup.

### Verification

5. Start from a failing client. Add permanent exact controls for the
   architecture example, signed negative and mixed ranges, constant
   frames and non-native widths including 9, 17 and 33 bytes. Cover
   high residual bits, carry and borrow chains, and unaligned starts.
   Check reverse lookup and independent expected bytes.
6. Exercise invalid widths, size overflow, short outputs, aliased
   buffers, invalid padding, out-of-range ordinals, truncated payloads
   and malformed residual overflow. Verify guard bytes and failure
   atomicity. Run an installed client against independent Python
   integer vectors with a deliberately wrong control. Distinguish
   raw arithmetic evidence from document-format conformance.
7. Run strict Make, sanitizer checks, enabled and disabled Release
   CTest and installed consumers, independent corpus, lazy, mapped,
   buffered and large Blob suites. Pin tested revisions, commands,
   measured results and limitations outside this file.

### Delivery and closure

8. Commit tested increments in English on a development branch.
   Update implementation status, architecture evidence and only the
   verified roadmap leaf. Keep 5.1.6 open. Check links, readiness and
   integrated changes. Confirm assignment CI and unchanged criteria.
9. Deliver by ordinary fast-forward to main. Verify every delivery
   job before applying the isolated RULES.md reset. Check the exact
   idle file, parent and remote reset CI. Complete the native Codex
   goal only after verification, then stop this run.
