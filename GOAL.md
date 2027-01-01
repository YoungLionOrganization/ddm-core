# Current goal

## DDM-87 · Inspect MAP keys and select typed pairs (13.3.4.5)

Start from bd17e26 after the DDM-86 reset. Complete the MAP key part
of 13.3.4 on the established 1.1 reader. Existing field and element
commands expose a whole MAP payload. Callers need to find a key without
decoding nested framing, guessing its type or losing stored integer width.
Keep this work in ddm-core, using 3.2.1 and the reviewed scalar identity
rules in FORMAT-1.1.md. No new key domains or changes to stored bytes.

### Query contract

1. Add ddm-inspect map FILE (--field ID | --element INDEX) to the
   installed CLI. Support a StandardDDM 1.1 field or a StandardDDM or
   PackedDDM 1.1 list element. Use zero-based list and pair positions.
   Return an array of keys in stored order. Preserve empty MAP as [].
   Only include key metadata and key bytes in this listing.
2. Support --at INDEX to inspect a single stored pair, and --key TYPE HEX
   to look up one validated scalar key by logical identity. Each selected
   object reports the stored pair index, key and value. Include numeric
   type ID, logical label, byte length and exact lowercase payload hex
   in each typed JSON item. Preserve registered type numbers on values.
   Emit the original stored key even if a shorter query matched it.
3. Accept NULL, BOOL, INT, UINT, STRING, BYTES, TIMESTAMP and DURATION as
   exact uppercase labels with a separate case-insensitive hex argument.
   Allow an empty argument for zero bytes. Limit query bytes to 4096.
   Compare using the public reader's canonical scalar rules, including
   arbitrary-width sign and zero extension, exact strings and byte arrays
   and type separation. Never coerce values into native numeric keys.
4. Validate syntax before file access. Invalid selectors, malformed hex,
   unknown key labels, oversized query input and invalid unsigned decimal
   arguments return usage status 2. A missing outer field or element,
   missing key or out-of-range pair in a valid document returns 3 silently.
   Input, root, profile, non-MAP, invalid scalar payload and validation
   failures return 1 with a diagnostic and no partial JSON. Success is 0.
5. Use the existing shared inspection context (1 GiB input, 256 MiB live
   allocations, 256 Mi work units) and reader limits. Fully validate before
   returning a match or absence, including duplicates and late failures.
   Use public accessors and a linear MAP visit for key scans. Avoid repeated
   indexed scans, a second wire decoder and copies of all value payloads.
   Keep borrowed spans alive through output. No input edits, output files,
   key retrieval, external resolution, new library APIs or new dependencies.

### Verification and delivery

- Reproduce the missing command with a failing CLI test. Use independent
  ddm-conformance fixtures/map-set.md and derived controls to verify
  order, selection by index and identity, all eight key types, repeated
  normalized keys, late corruption, empty keys and values, wide integers,
  wrong roots, malformed options, exact cap and one over. Exercise field
  and list sources and compare file bytes and directory contents.
- Run Release CLI tests, GCC and Clang strict diagnostics, ASan/UBSan CLI
  and a clean Makefile build. Test mapping, OpenSSL, Zstd and Deflate on
  and off, full CTest, installed consumers and installed CLI queries.
  Verify the independent corpus with zero skips and large Blob tests with
  one and four workers in both builds. Check release readiness only.
- Document commands, scope and limits, source and test paths, fixture
  provenance, pinned revisions and measured results outside GOAL.md.
  Update getting started, implementation status and synchronized roadmap
  and architecture. Check only the verified leaf. Keep composite keys,
  cross-registry identity and new format decisions out of scope.
- Commit separate meaningful increments on a working branch. Confirm
  remote assignment ownership and deliver via fast-forward to main.
  Verify the delivered SHA and all CI jobs. Follow RULES.md once, confirm
  the exact remote reset and its CI, then complete DDM-87 and stop.
