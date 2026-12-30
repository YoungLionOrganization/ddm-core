# Current goal

## DDM-51 · Shared native encoding registry and capability checks

### Priority and baseline

Deliver ROADMAP 5.1.3 against the eight standalone encodings available
after DDM-50. Architecture 5.1.3 requires declarative capabilities.
DDM-37 describes one supplied plan and checks operations, but callers
cannot discover the available kinds, admissible inputs or transform
order before constructing that plan. Remove the separate operation
switch so discovery and preflight cannot report different support.

### Deliverables

1. Publish an immutable, allocation-free registry in ddm/binary.hpp.
   Enumerate every existing EncodingKind exactly once. Lookup by kind
   returns a stable entry or null for unknown values. All returned
   views live for the lifetime of the program. Bound work by the fixed
   registry size, independently of the supplied element count.
2. Declare native version, admissible input domains, minimum count,
   parameter type, framing and side context, ordered transformations,
   canonical restrictions and standalone operations for every entry.
   Distinguish plain and ZigZag groups, anchor and predecessor prefixes,
   checkpointed first and second differences and frame residuals.
3. Drive supports_encoding and descriptor preflight from that registry.
   Keep the existing operation matrix including unsupported iteration.
   Preserve exact layout recomputation, overflow handling and limits.
4. Add a domain-aware preflight. Reject an unknown domain and an
   incorrect concrete order even when a family accepts both orders.
   Retain existing errors for malformed plans and exhausted budgets.
   Shape checks cannot certify payload contents or canonicality.
5. Document lifetime, bounded cost, logical versus physical domains,
   a small client example, canonical rules and the limits of discovery.
   Link the contract to the existing descriptor guide and roadmap.

### Acceptance evidence

- Start with a failing C++20 public client. Run it in the source build
  and through the installed package. Independently assert identity,
  version, domains, count, context, parameter family, stages and every
  operation for all eight rows. Check absence, duplicates and stability.
- Exercise both integer orders, empty and nonempty boundaries, forged
  metadata, invalid enums and budget equality and exhaustion. Include
  a known packed example and prove existing descriptor tests stay green.
- Run strict GCC and Clang compilation, focused ASan and UBSan, enabled
  and disabled Release suites, installed consumers and the independent
  corpus. Record exact revisions, counts, fallback and large Blob checks.
- Update implementation status, architecture and generated roadmap
  references together. Run reference checks and release readiness.
  Verify assignment and delivery CI on their exact main revisions.
  Follow RULES.md for an isolated reset and verify remote main and CI
  again before completing DDM-51 and stopping.

### Boundaries

Use process-local identities only. Keep WD-013 open. Preserve PackedDDM
mode 8 and all existing bytes, codecs and APIs. Exclude signed packing,
new wire IDs, automatic selection, persisted pipelines, release publication
and unrelated roadmap work. Preserve the assignment if verification fails.
