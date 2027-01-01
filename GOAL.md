# Current goal

## DDM-80 · Stream field extents across verified SchemaDDM files (7.1.9.7)

A verified SchemaBatch locates individual rows and retains encoded pages.
To inspect the storage of every field today, a client must coordinate
per-file scans or repeatedly look up variable rows. Provide one ordered
C++ scan over the existing batch, with early termination and no retained
page. Keep existing APIs and on-disk data compatible.

### Observable contract

1. Expose SchemaBatch::visit_records and a named visitor type. Supply
   the global row number, the original block ordinal and exact catalog
   key, the local row number, access to the verified reader, and a
   callback-scoped span of RecordFieldExtent in physical descriptor
   order. Bind by field ID through that reader's layout. Never assume
   that adjacent layouts have matching descriptor order.
2. Deliver each row exactly once, in input order. Preserve repeated
   paths and skip empty blocks without renumbering. Forward absolute
   file offsets, lengths, stored missing, explicit null and payload
   states unchanged. Do not resolve defaults or copy field values
   into the output. Explain how to retain the reader or copy extents.
3. Reject an empty callback even on a batch with no rows. A false
   result stops the whole scan successfully, including at a block
   boundary. Application exceptions must reach the caller safely
   across the reader's error translation boundary. Return reader and
   context errors without further callbacks. Document prefix effects,
   lifetime rules and cancellation behavior.

### Implementation constraints

- Delegate once per nonempty input to DocumentReader::visit_records.
  Do not reopen files or catalogs, plan pages, locate individual
  rows or build a second record parser. Use verified cumulative
  ends to derive global positions. Bound temporary extent storage
  by one block's field count, independent of total rows.
- Charge the existing operation context for traversal including
  empty blocks. Honor cancellation before delivery and after user
  code, including the final callback. Preserve existing reader
  validation and resource limits. Release temporary charges on
  early exit, resource errors and exceptions.

### Acceptance and closure

- Start with a failing client on the independent catalog and derived
  one-row UINT block. Verify identity and payload 42 at offset 25.
- Exercise separate mixed-mode controls with reversed descriptors,
  overflow, missing data, repeated files and empty blocks. Compare
  all emitted extents with the source reader and literal expectations.
  Exercise every early stop position, cancellation, exceptions,
  work exhaustion and cleanup. Check a file read trace against a
  direct sequential scan with checkpoints disabled and enabled.
- Run strict GCC and Clang checks, targeted sanitizers, Makefile
  tests, both Release configurations, installed consumers, independent
  vectors and large Blob regressions. Record commands, pinned inputs,
  observed results and limitations. Update implementation status and
  synchronize architecture and roadmap. Keep 7.1.9 and WD-027 open.
- Check readiness. Deliver verified increments by fast-forward on
  main. Verify exact CI and unchanged assignment before the isolated
  RULES.md reset. Verify remote reset bytes, ancestry and CI before
  marking DDM-80 complete. No release or next assignment in this run.
