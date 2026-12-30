# Current goal

## DDM-54 · Seekable and forward-only stream adapters (5.2.2.3)

### Priority and baseline

Continue the common storage layer after DDM-52 and DDM-53.
Architecture 5.2.2.3 requires observable source and sink capabilities,
exact transfer and short IO without an extra heap or dispatch layer.
The private stream cursors already protect existing parsing paths.
A public client still needs explicit forward-only operation, lengths
when supplied and confirmed progress even when output is short.

### Contract

1. Expose C++20 StreamSource and StreamSink in ddm/storage.hpp over
   borrowed binary stream buffers. Make ownership, exclusive cursor
   use, initial position and optional extent explicit. Avoid probing,
   seeking or allocating during construction. Prevent accidental
   copies of cursors. Keep existing private callers compatible.
2. Support forward-only input and output with no tell or seek calls.
   Report unsupported repositioning before touching a forward buffer.
   On declared seekable buffers support absolute repositioning in the
   appropriate direction. Validate the returned position and reject
   offsets beyond the declared extent or platform seek range.
3. Provide exact sequential transfers with confirmed byte counts.
   Continue on positive partial progress. Stop on zero progress without
   spinning. Distinguish truncated input, failed output and exceptions.
   Report the first unconfirmed offset, retain confirmed progress and
   prevent unsafe continuation after uncertain external side effects.
4. Validate 64-bit addition, declared extents and stream count limits
   before narrowing. Permit empty transfers at the endpoint. Use bounded
   chunks and constant auxiliary storage. Enforce shared input and output
   budgets and cancellation across calls including partial transfers.
   Document preflight, partial effects, recovery and caller flush duties.

### Acceptance gates

- Begin with a failing public client and run it in the source build and
  through the installed package. Check both directions with seekable
  and nonseekable buffers. Verify forward-only seek counters stay zero.
- Use independent short-transfer buffers, no-progress and throwing
  implementations, wrong or failed seeks, exact bounds and maximum
  positions, cancellation and shared budgets. Check bytes, counters,
  absolute errors, guard bytes, recovery and absence of repeated IO.
- Exercise the independent raw Blob chunk fixture through the adapters
  as stored bytes. Keep wire interpretation and document claims separate.
- Run strict GCC and Clang compilation, focused ASan and UBSan, enabled
  and disabled Release suites, installed tests and independent provider,
  lazy, mapped and large Blob regressions. Pin revisions and results.
- Document the API and tested limits, update implementation status and
  only the verified architecture and roadmap leaf. Verify generated
  links and readiness. Confirm assignment and delivery CI on main,
  then perform the isolated RULES.md reset and verify remote CI again.

### Boundaries

Leave 5.2.2 and parser integration open. No profile changes, new wire
rules, implicit spooling, publication, release or companion repository
edits. Preserve the assignment on failure. Stop after verified closure.
