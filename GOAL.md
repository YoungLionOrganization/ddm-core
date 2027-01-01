# Current goal

## DDM-75 · Verified physical layout inventory (7.1.9.2)

DDM-74 resolves the latest revision of a known physical layout. A
caller examining a logical schema still needs to know which layout IDs
exist and whether superseded revisions can be opened. Provide a bounded
read-only inventory for one exact logical ID and logical revision.
Use catalog format 1 as it stands. Do not introduce any persisted
index, policy, new feature flag or mixed-record grammar.

### Observable contract

1. Add a public C++ query returning owned summaries or a diagnostic.
   Each summary must contain the complete four-component key, actual
   descriptor mode and field count. Return every matching physical
   revision sorted numerically by layout ID then physical revision.
   Return an empty vector for no match. Leave exact and latest lookup,
   migration and publication compatible.
2. Enumerate immediate canonical names in a stable caller-controlled
   directory. Share traversal and parsing with latest lookup. Enforce
   positive layout components, ASCII unsigned decimal, no leading
   zeroes, exact suffix and checked conversion through UINT64_MAX.
   Exclude unrelated logical revisions, malformed names and temporary
   files. Neither recurse nor open unrelated entries.
3. Validate every matching candidate with the existing exact reader,
   including older revisions. On bad content, wrong embedded key,
   nonregular entry or disappearance return an error without exposing
   a partial inventory. Distinguish a missing directory from no match.
   Keep only one descriptor open at a time and make no catalog writes.
4. Require explicit bounds on directory entries and returned matches.
   Count unrelated names against traversal. Respect per-entry file
   limits, a shared context for work, cancellation and live allocation,
   and checked workspace growth. Avoid allocating from untrusted numeric
   IDs or reserving the entire caller limit for an empty catalog.
   Bound ordering work and release operation scratch on every path.

### Acceptance and delivery

- Begin with a failing native client for the independent literal
  schema-catalog.md entry. Verify summary metadata, deterministic order
  for sparse IDs and revisions including 2, 10 and UINT64_MAX, and
  distinct descriptor modes. Separate derived and same-core controls
  from independent input. Prove a corrupt superseded revision fails
  inventory while latest lookup can still succeed.
- Exercise isolation, malformed names, wrong identities, nonregular
  entries, empty and missing directories, exact and short bounds,
  cancellation, work and memory exhaustion and retained results.
- Run strict GCC and Clang checks, targeted sanitizer and Makefile
  tests, Release builds with providers and mapping enabled and disabled,
  installed consumers and independent regressions. Document revisions,
  reproduction, observed results, costs, trust assumptions and usage.
  Synchronize architecture and roadmap and update implementation
  status. Leave 7.1.9, in-document mixing and WD-027 open.
- Check readiness and deliver verified increments by fast-forward to
  main. Verify exact CI and accepted assignment before the isolated
  RULES.md reset. Verify remote ancestry, reset bytes and CI before
  closing DDM-75 in Codex. No release or follow-on goal in this run.
