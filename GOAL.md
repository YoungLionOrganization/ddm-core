# Current goal

## DDM-82 · Inspect SchemaDDM descriptors, records and growth from the CLI (13.3.4.1)

The installed command can read one field by ID and show logical schema
identity. Operators still need C++ to discover physical field order,
distinguish stored absence from null without resolving values, or
estimate the cost of moving overflow inline. Bring these three queries
to ddm-inspect using existing public reader and DDM-81 APIs.

### Read-only command contract

1. Add schema FILE for SchemaDDM 1.1 record layouts. Emit one JSON
   object with numeric schema ID, revision, physical mode, row count
   and descriptor-ordered fields. Include exact numeric field and type
   IDs, width, raw flags and default presence. Never dump default or
   record payloads. Preserve existing analyze and record behavior.
2. Add schema FILE --row INDEX for one zero-based row. Include the
   selected index and each field's physical storage state. Report
   absolute file offsets and lengths only for stored payloads including
   zero-length values. Keep missing, explicit null and empty distinct.
   A missing row exits 3 without JSON. Do not apply defaults.
3. Add schema FILE --growth MAX_CAPACITY MAX_ADDED_SLOT_BYTES using
   preview_schema_overflows. Expose per-field proposed widths,
   overflow counts and tail bytes, gross added slot bytes, removed
   tails and projected file bytes. Respect both caller ceilings and
   a documented bound on the field report. Explain that an estimate
   does not guarantee a writable target.
4. Parse mutually exclusive forms and unsigned decimal arguments
   before opening the file. Reject bad arity, negative, overflowing,
   trailing or unknown arguments with usage exit 2. Report reader,
   validation and growth policy errors on stderr with exit 1. Validate
   before printing so damaged later rows cannot produce partial JSON.
   Never write a source or destination or introduce wire decisions.

### Implementation and acceptance

- Start with a failing installed-style command test on the independent
  schema-defaults vector. Exercise schema, missing, null, out-of-range
  and payload positions. Add exact independent two-tail mode 9 checks
  for offsets and the 66 to 58 byte growth projection. Include short
  budgets, unsupported profiles, malformed late data, empty payload,
  strict argument handling and source preservation.
- Use existing public metadata and validation paths. Avoid new binary
  decoding, per-field rescans or copying values to format the report.
  Maintain CMake and Makefile builds, help and getting-started docs.
- Run strict GCC and Clang checks, CLI sanitizer tests, Makefile CLI
  tests, Release and installed command checks in both configurations,
  installed consumers, independent vectors and large Blob regressions.
  Record commands, revisions, results and limitations. Synchronize
  architecture and roadmap. Leave 13.3.4 open for remaining commands.
- Verify readiness, push by normal fast-forward to main and verify
  delivery CI. Compare the accepted goal before the isolated RULES.md
  reset. Verify remote ancestry, exact bytes and CI before completing
  DDM-82 in Codex. No publication or follow-on goal in this run.
