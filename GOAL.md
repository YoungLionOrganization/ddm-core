# Current goal

## DDM-74 · Bounded latest physical layout lookup (7.1.9.1)

The version 1 file catalog can hold multiple physical revisions of a
logical schema. Exact lookup requires callers to know all four key
components. Provide an explicit read-only operation that resolves the
highest physical revision for one exact logical ID, logical revision
and layout ID. Keep revision selection outside the wire format.

### Resolution contract

1. Expose a named C++ operation returning a diagnostic, an empty
   optional when the directory contains no match, or the complete key
   and an owning descriptor reader. Keep exact lookup, publication and
   migration source compatible. Reject a zero layout ID. Distinguish
   missing directories and other I/O errors from an absent key.
2. Use only canonical SCHEMA-CATALOG-1 filenames under the supplied
   directory. Match the logical revision and physical layout ID exactly.
   Compare physical revisions numerically through UINT64_MAX. Ignore
   unrelated names, malformed suffixes, signs, zero, leading zeroes,
   excess digits and out-of-range values. Do not recurse or depend on
   iterator order, host locale or lexical sorting.
3. Validate the highest candidate through the exact reader. A matching
   filename alone never establishes identity. Propagate wrong embedded
   keys, invalid descriptors, nonregular candidates, disappearance and
   read failures. Never fall back to an older revision after selecting
   a bad head. Do not open unrelated or superseded entries. Document
   this distinction from an audit and require a stable trusted directory.
4. Require an explicit directory entry bound, counting every entry
   including unrelated files. Do not return a partial answer on budget
   exhaustion. Retain one candidate, use checked numeric conversion,
   honor cancellation and cumulative work across traversal and exact
   open, preserve file size and reader limits. Do not build a catalog
   index, follow entry symlinks or write any file.

### Verification

- Start with a failing native client against the independent literal
  schema-catalog.md entry. Verify the returned key and descriptor.
  Test sparse revisions including 2 and 10, UINT64_MAX and overflow,
  different physical descriptors, isolation from other layout IDs and
  logical revisions, malformed names, and retained earlier readers.
- Exercise empty and missing directories, zero and exact entry bounds,
  a short scan, cancellation, limited work, file byte limits, a wrong
  embedded key and nonregular head. Prove no silent fallback and keep
  same-core controls separate from independent evidence.
- Run strict GCC and Clang checks, targeted ASan and UBSan, Makefile
  integration, Release tests and installed consumers with mapping and
  optional providers enabled and disabled, plus independent regressions.
  Document commands, pinned revisions, observed results, costs, usage
  and limitations. Synchronize roadmap and architecture and update
  implementation status. Leave in-document mixing and WD-027 open.
- Run readiness. Deliver verified changes by normal fast-forward to
  main. Verify exact CI and the assignment before the isolated RULES.md
  reset. Check remote history, reset bytes and CI before completing
  DDM-74 in Codex. No release, grammar change or subsequent goal here.
