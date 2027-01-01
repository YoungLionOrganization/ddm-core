# DDM-82 · Inspect SchemaDDM 1.1 files (13.3.4.1)

Use the installed command to inspect physical storage without printing
field values or default bytes. Each successful command writes one JSON
object to standard output and leaves the input unchanged.

```sh
ddm-inspect schema records.ddm
ddm-inspect schema records.ddm --row 0
ddm-inspect schema records.ddm --growth 4 6
```

The common keys are logical schema id and revision, numeric mode,
rows and fields. Each descriptor gives its id, numeric type_id, width,
raw flags and has_default boolean. Interpret flags and widths in the
reported mode. Fields remain in descriptor order. Use a JSON reader
that preserves large integers for exact identities and offsets.

## Row placement

The row option takes a zero-based unsigned decimal index. The result
includes row and a storage string on every field. The strings "missing"
and "null" identify absence and explicit null. Neither includes an
offset or length. A "payload" has an absolute byte offset and length,
including any dynamic type discriminator. Length zero is still a
payload. Use the existing record command with --resolved to read a
default for a missing value.

## Growth estimate

For modes 9 and 12 supply the maximum new capacity per growing field,
then the gross added slot budget in bytes for the whole block. Both
are unsigned decimal numbers that must fit size_t. Each field gains
proposed_capacity, overflow_count and tail_bytes. The top-level
added_slot_bytes, removed_tail_bytes and projected_bytes describe
the whole file at unchanged metadata widths. The command caps the
[preview field array](SCHEMA-GROWTH-PREVIEW.md) at 64 MiB. Reader
limits apply separately. A projection does not guarantee that the
writer can represent the new row lengths or publish a result.

## Exit codes and validation

| Exit | Meaning |
| --- | --- |
| 0 | Complete JSON report |
| 1 | Diagnostic on standard error, including unsupported input, damaged records, no growth or exceeded policy |
| 2 | Invalid arguments, with usage on standard error |
| 3 | Row outside a valid file, without output |

The options are mutually exclusive. tools/ddm-inspect.cpp parses
arguments before opening the file. Descriptor and row requests run
validate_all before output, so even an absent index cannot hide a
bad later row. Row lookup then calls record_extents once. Growth uses
the validating scan in preview_schema_overflows. All three operations
can read the entire file. No query resolves external resources.

## Evidence

- ddm-core `b5896c83c0cef942204a37560e31f0cd88fa8eb86087bbd1b497e5e87196c283`
- ddm-spec FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-defaults.md and schema-capacity.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The first tests/inspect.py descriptor assertion received usage exit 2
on the previous executable. The independent mode 7 file now reports
missing and null for field 7 in successive rows while resolved record
lookup still gives UINT 42 and NULL. The independent mode 9 file
reports payloads at 41, 44, 59 and 62 with lengths 3, 4, 3 and 4.
The projection is 66 + 6 − 14 = 58 bytes. A derived empty inline
STRING reports offset 30 and length zero. Tests also exercise caller
limits, invalid arguments before I/O, unsupported profile, unchanged
input bytes and invalid UTF-8 at byte 62 across all three queries.

On Linux x86-64, GCC 14 syntax checking and Clang 19 object compilation
passed for tools/ddm-inspect.cpp with -std=c++20 -Wall -Wextra
-Wconversion -Werror -Iinclude. The Makefile build from a clean
archive and the ASan/UBSan build with DDM_ENABLE_SANITIZERS=ON passed
the following checks in their respective trees.

```sh
make test-inspect CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
ctest --test-dir "$sanitized" -R '^inspect$' --output-on-failure
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
using the core revision above. With mapping, OpenSSL, Deflate and Zstd
enabled together and disabled together, each build passed 29 CTests,
15 installed consumer tests and 397 independent cases with no failures,
errors or untested cases. Large Blob checks passed 35 cases with one
and four workers in each configuration. These are regression checks.

Both installations passed python3 tests/inspect.py "$prefix/bin/ddm-inspect".
For an additional manual check, decode both Mode 12 hex blocks from
ddm-conformance fixtures/schema-writer.md at the revision above.
Run --row 0 and --growth 2 1 on each. The first payload offset matched
the literal 2A byte and the second pointed to the final two bytes.
The projections were 42 bytes from 43 at W=1 and 154 from 155 at W=8.
