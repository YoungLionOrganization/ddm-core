# Current goal

## DDM-52 · Retained memory sources and bounded sections (5.2.2.1)

### Priority and starting point

Build the shared storage foundation in ROADMAP 5.2.2.1 after DDM-51.
ByteView already pins storage and slices it, while reader APIs interpret
their own offsets. A client needs a checked random-access source over
existing memory that can delegate a strict section to another consumer.
Nested sections must never regain access to excluded parent bytes.
Use the existing view lifetime contract and document errors consistently.

### Public contract

1. Expose a C++20 memory source in ddm/storage.hpp with an explicit
   immutable shared byte-vector entry point and a retained ByteView entry
   point. Accept an empty allocation. Reject missing storage. Preserve
   backing identity and keep the original owner alive across copies,
   moves, sections and returned views. Document aliasing obligations.
2. Report known length, random-access capability and absolute origin.
   Allow a caller-supplied origin for windows already cut from a larger
   input. Reject unrepresentable exclusive ends before exposing a source.
   Preserve exact offsets above 32 bits even for tiny buffers.
3. Expose relative section selection and zero-copy view access with
   subtraction-based bounds checks before narrowing or pointer arithmetic.
   Track absolute positions through nested sections in constant space.
   Permit empty ranges at the end. Reject even empty ranges past the end.
4. Supply an exact positional read into caller storage. On any range
   error leave the complete destination untouched. Avoid cursor state,
   hidden full-buffer copies, per-section allocations and parent chains.
   Specify deterministic absolute diagnostics for out-of-range requests,
   including offsets that cannot be represented after rebasing.
5. Keep raw source selection separate from profile validation, decoding,
   authentication and resource ownership. No implicit IO or external
   resolution. Preserve existing reader, writer and ByteView behavior.

### Proof and delivery gates

- Begin with a failing public client and add it to source and installed
  CMake tests. Exercise null and empty input, root and child boundaries,
  nested windows, moved objects, owner release, exact reads and failures,
  maximum offsets, zero lengths, sentinel bytes and repeated access.
- Compare every small range of multiple nested windows to a separate
  direct-index oracle. Verify pointer identity and lifetime after the
  root and intermediate owners are destroyed. Exercise an independent
  Container fixture as raw bytes without treating it as plaintext.
- Run strict GCC and Clang compilation and focused ASan and UBSan.
  Run Release suites and installed consumers with providers and mapping
  enabled and disabled. Recheck independent provider vectors, lazy and
  mapped fallback coverage and large Blob paths.
- Record commands, configurations, observed results and revision pins.
  Update implementation status, architecture and just the verified leaf.
  Check generated roadmap references and release readiness. Verify the
  exact assignment and delivery on main with CI, then apply the isolated
  RULES.md reset and verify its remote contents and CI before stopping.

### Exclusions

Keep 5.2.2 open. Defer file, mapped and stream adapters, sink design,
reader integration and publication policy to their own requirements.
Do not allocate wire identifiers, change grammar, introduce a new
profile, publish a release or alter companion repositories.
