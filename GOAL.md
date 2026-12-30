# Current goal

## DDM-50 · Checked width tables and prefix checkpoints (5.1.4)

### Purpose

Start at 779a7c4. Provide reusable bounded ordinal access to contiguous
variable-width byte values in the shared binary layer. A caller that
already knows each extent should not scan from the first value for
every read. Use process-local metadata only. WD-013 remains open.
Do not introduce a wire grammar, infer widths from file bytes, change
profile readers, assign IDs, select a default interval or publish.

### Required contract

1. Reproduce the absent API with a failing C++ client. Provide public
   C++20 planning, checkpoint construction, validated opening and
   lookup through ddm/binary.hpp and src/binary.cpp. Use native size_t
   arrays owned by the caller and stable borrowed views. Require no
   dynamic allocation, external dependencies or mutable global state.
2. Require a positive interval and explicit maximum individual width.
   Support empty tables, empty values and positive lengths beyond
   machine integer width. Keep empty distinct from absent. Return
   byte offset and actual length without interpreting the payload.
   Require the sum of widths to equal the exact payload extent.
3. Account for payload, width table and all checkpoints under existing
   count, logical and stored limits. Check count arithmetic, products
   and cumulative sums for overflow before use. Report canonical
   checkpoint count and context cost. Cover interval one, incomplete
   final blocks and intervals larger than the table.
4. Compute one exclusive prefix per block. Reject short or overlapping
   writable output before changing it. Preserve untouched suffixes.
   Validate supplied checkpoints against exact prefixes on open,
   including the first and last. Reject short, excess or noncanonical
   input and preserve any previous usable view on failure.
5. Lookup must use one checkpoint and at most ordinal modulo interval
   preceding widths. Enforce an explicit per-call work budget before
   scanning. No whole-table revalidation per read. Reject past-end
   access. Document metadata lifetime and complexity.
6. Include literal independent vectors and generated sequential-oracle
   tests for every ordinal in permuted order. Check exact budget and
   one-step shortfalls, zero lengths, overflow, malformed checkpoints,
   metadata costs, overlap and failure atomicity. Provide a reproducible
   installed-library client exercising the interface across intervals.
7. Run strict compiler checks, both Release provider configurations,
   installed consumer suites, pinned independent file fixtures and
   readiness. Record tested revisions, commands, negative evidence and
   limitations. Update architecture, status and roadmap for 5.1.4 only.
   Keep registry and signed packing decisions separate.

### Delivery

Commit tested increments on a working branch. Verify unchanged assignment
and ancestry before normal fast-forward main delivery. Require successful
CI at the exact delivery revision, then follow RULES.md for the isolated
reset. Verify remote bytes and all reset jobs before completing DDM-50.
Stop after this assignment.
