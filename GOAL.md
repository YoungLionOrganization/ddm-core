# Current goal

## DDM-30 · Checked arbitrary-width unsigned bit packing

Start at bf9e53f after DDM-29. Implement the shared binary prerequisite
5.1.5.1, children 5.1.5.1.1 through 5.1.5.1.3 and the unsigned boundary
tests of 5.1.5.4. The current layout helpers operate on native UINTs.
Callers need reusable packing and indexed extraction for magnitudes wider
than a machine word before further work on 8.1.5.

### Decision boundary

Work in ddm-core. Pin ddm-spec 104b8e5 and ddm-conformance 8821845.
Use the existing least-significant-bit-first convention. This is an
in-memory binary primitive with caller-supplied dimensions. No additional
wire representation is approved. Keep DDM 1.1 mode 8 restricted to
1 through 64 bits and verify rejection above that range. Preserve one
logical UINT and existing reader, writer and optimizer policy. Exclude
signed transforms, validity maps, new headers, versions and releases.

### Library acceptance

1. Expose allocation-free, noexcept binary helpers for checked packed
   byte size, packing a dense sequence of fixed-stride little-endian
   magnitudes, and indexed unpacking into caller storage. Specify input
   extents, bit order, errors, overlap requirements and zero-count rules
   in the installed public header. Do not require a native-wide integer,
   platform-specific unaligned loads or external dependencies.
2. Compute count times width, rounded sizes, source dimensions and bit
   offsets without wraparound. Reject width zero, unrepresentable sizes,
   invalid ordinals, truncated buffers, nonzero high bits outside a
   magnitude and dirty final padding. Permit empty sequences with a
   positive width. Preserve destination bytes and size outputs on errors.
3. Validate every source slot before writing. Clear unused high bits,
   preserve neighboring destination bytes, and return a complete
   zero-extended slot on indexed reads. Read only the selected payload
   region and the final padding when applicable. Use bounded byte or
   limb operations with constant scratch and no shifts by a word width.
4. Reuse checked extent logic in the existing PackedDDM cost path where
   applicable. Preserve the exact four candidate costs and existing
   layout choices. Keep the profile width gate separate and explicit.

### Evidence and regression requirements

5. Start with a failing binary client. Add permanent exact byte controls
   for 9-, 17- and 33-byte magnitudes, including 129-bit elements and
   non-byte-aligned boundaries. Compare against an independent scalar
   bit oracle covering every width from 1 through 264, including 1-, 3-
   and 5-byte examples. Exercise indexed access out of order. Include
   the independent mode 8 packed-choice payload and distinguish local
   wide vectors from versioned conformance evidence.
6. Test zero and maximal arithmetic boundaries, padding corruption,
   count and index limits, malformed late input, short outputs and
   sentinel preservation. Verify the installed headers and libraries
   with a positive client and a deliberately incorrect expected byte.
   Run focused checks, strict Make, Release CTest and installed consumers
   with providers enabled and disabled, independent corpus, lazy, mapped,
   buffered and large Blob checks. Record procedures and results.

### Delivery and handoff

7. Commit tested increments on a branch. Document the API, constraints,
   tested revision, fixture pins and observations outside this file.
   Update implementation status and only verified roadmap IDs. Check
   architecture links, readiness and the complete diff. Keep 5.1.5 and
   8.1.5 open.
8. Confirm assignment CI and unchanged criteria before fast-forward
   delivery to main. Check every delivery job on that revision. Follow
   RULES.md for the isolated reset and verify its remote parent, exact
   idle bytes and CI before completing the native goal and stopping.
