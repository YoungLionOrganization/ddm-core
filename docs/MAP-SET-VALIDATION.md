# DDM-15 · Verifying MAP and SET in StandardDDM 1.1 field roots

## Usage and cost

Use the [DDM-12 reader and import example](NESTED-FIELD-IMPORT.md).
Call `reader.validate_nested_fields()` for a memory or file reader,
`DocumentReader::validate_streamed_fields` for one known-size forward
document, or `import_standard_fields` to verify a private copy before
publishing to a new path. Successful forward validation leaves the next
byte unread. Import preserves order, original widths and all encoded bytes.
Retry failed imports with fresh input. An occupied destination stays intact.
[Positional selection](MAP-SET-PATHS.md) skips duplicate checks.
See [streamed construction](STREAMED-COLLECTIONS.md) for new trees.

Each MAP pair contributes two typed children. The pair count must fit
`max_fields / 2` before expansion. Each SET member contributes one.
The walker checks TYPE and LEN inside the enclosing extent and validates
each value recursively, including unselected siblings. Child framing
cannot borrow bytes from the following root field.

Each collection has its own identity index. NULL and BOOL follow scalar
validation. STRING requires valid UTF-8 and compares exact bytes. BYTES
is opaque. UINT ignores redundant high zeros. INT, TIMESTAMP and DURATION
ignore redundant high sign extension, retaining a byte for zero or minus
one. Logical type participates in equality. These rules apply to keys and
members. Ordinary MAP values use the existing nested value support.

Memory grows with retained keys and members. The validator budgets 128
bytes per index entry plus original payload length before allocating.
Vectors live until their collection ends. Budget charges can accumulate
throughout validation. Identity payloads count toward materialized bytes
and work. Nested extents count once toward validation bytes. For the
45-byte fixture the exact limits are 15 validation bytes, six nodes,
four canonical work units, depth one and 29 materialized bytes (25 header
and four identity bytes). Lowering any one by one fails. Cancellation and
error paths release live leases.

## Reproduction

Assignment d5646aa. Linux x86-64, GCC 14.2.

- ddm-core `3f1939a4fb4df95550afdd192706b8d712df6f3b6604b0aa51dd0e97427b7c57`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
  (FORMAT-1.1.md, MAP and SET with scalar identities)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
  (fixtures/map-set.md and STD-VISIT-MAP-PAIR)

Run the [Release, install, scale and strict Make commands](NESTED-SCALAR-STREAMS.md#evidence)
with both ON and OFF, followed by the [adapter procedure](CONTAINER-EXTRACTION.md#reproduction)
at these revisions. The local tests in tests/nested_stream.cpp use literal
independent bytes without modifying the corpus. The original rejected
fixture now passes. A widened duplicate UINT fails at offset 43 in
field 2. The duplicate second MAP key fails at 37. Invalid UTF-8, missing
values, trailing bytes, repeated keys in separate scopes, import cleanup
and a successful retry exercise both validation and storage boundaries.

Both builds passed 20/20 CTests, 7/7 installed consumers, 397/397
independent cases, 19 lazy checks, 19 observations each in mapped
and buffered modes and 35 large Blob cases each with one and four
workers. OFF uses buffered fallback. Strict Make passed. In a temporary
copy of the installed consumer sources, changing the expected duplicate
offset from 43 to 42 and rebuilding ddm-nested-stream-consumer against
the ON install produced `nested stream check failed: full nested diagnostic`
before scratch creation.

The generated 8,388,611-byte BYTES value produced an 8,388,662-byte MAP
document. With a 128 KiB live limit and 128 materialized bytes allowed,
file validation, forward validation and byte-exact import each peaked at
6,502 charged bytes ON and 6,486 OFF. Maximum transfer was 4,096 bytes.
Validation used no temporary storage and 8,388,617 work units per path.
Import used 8,388,662 temporary bytes and 16,777,279 work units.
These library counters exclude process RSS and filesystem caching.
Reversing the payload sizes made the key exceed budget at offset 45
before any key payload read.
