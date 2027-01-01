# Inspect a SchemaDDM record range (DDM-88 · 13.3.4.6)

Use the installed command to inspect a sequence of separate SchemaDDM
1.1 files for one logical schema revision. For example, select five
records starting at global row 2, first as a plan and then with their
encoded bytes.

```sh
ddm-inspect schema-batch catalog 23 4 2 5 \
    --block fixed.ddm 8 1 --block variable.ddm 12 2 --block fixed.ddm 8 1
ddm-inspect schema-batch catalog 23 4 2 5 --hex --max-bytes 12 \
    --block fixed.ddm 8 1 --block variable.ddm 12 2 --block fixed.ddm 8 1
```

The arguments after the catalog directory are schema ID, logical revision,
first row and count. Each --block supplies a file path, positive layout
ID and positive physical revision. Give options in the order shown.
All numbers are unsigned decimal. Use a path such as ./--data for a
filename starting with two hyphens. File paths are relative to the
working directory unless absolute.

Keep the catalog and files stable throughout the command. Use trusted
local paths. The tool opens the exact named entries and checks every
descriptor and every block, including empty files and rows outside
the request. It never chooses a newer layout. To identify possible
bindings first, see [catalog inspection](SCHEMA-CATALOG-CLI.md).
Separate blocks can use different layouts. The single-document layout
decision remains open under WD-027.

## Reading a result

The JSON object reports total_rows across the input sequence, first,
count and an ordered segments array. A repeated file counts again.
Empty blocks keep their positions but have no segments. Each segment
covers whole record frames in one file. For example, the middle segment
of the second command using the test data is

```json
{
  "id": 23, "revision": 4, "layout_id": 12, "layout_revision": 2,
  "block_index": 1, "global_row": 3, "local_row": 0, "row_count": 3,
  "offset": 25, "length": 10, "hex": "02012a0302000102017f"
}
```

Indices start at zero. Offset counts from the beginning of that file.
Length includes record prefixes, bitmaps and stored payloads. The
default plan excludes hex. With --hex each byte becomes two lowercase
digits. This exposes the selected stored bytes, including any sensitive
data. The command leaves defaults unresolved. Use record with --resolved
on an individual file for the logical value. No path appears in the JSON.

## Bounds and status

Supply 1 to 64 blocks totaling at most 256 MiB and one million records.
Each catalog entry is limited to 4 MiB. The shared reader context allows
1 GiB cumulative input, 256 MiB live allocations and 256 Mi work units.
Other reader limits apply. The 16 MiB selection limit covers the sum of
encoded frame lengths even for a plan. Lower it with --max-bytes, down
to zero. All reads and range checks finish before JSON output starts.

| Exit | Meaning |
| --- | --- |
| 0 | Complete interval, including an empty interval at or before EOF |
| 1 | File, catalog, validation, resource or I/O error, overrun from a valid row, or empty interval past EOF |
| 2 | Invalid syntax or option limit, checked before opening files |
| 3 | Positive count with no starting row in a verified batch, both streams empty |

## Evidence

Core `280126598a40314f95b2149417a1e2f562b701d6b70aceec7f79279537b19abf`
uses SchemaBatch::open, plan_range and read_page from include/ddm/schema.hpp
and src/schema_catalog.cpp in tools/ddm-inspect.cpp. The initial query
in tests/inspect.py returned usage status 2 on the previous executable.
References are SCHEMA-CATALOG-1.md, BOOTSTRAP-DRAFT.md and FORMAT-1.1.md at
ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
and fixtures/schema-catalog.md and fixtures/schema-defaults.md at
ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.

check_batch uses the literal catalog and its zero-row child, and derives
fixed and variable Mode 5 blocks. Three intersections consumed 1, 10
and 1 bytes. Both queries accepted 12 bytes and rejected 11 without
partial output. Coverage includes 64 versus 65 inputs, repeated paths,
empty blocks, unsigned overflow, mismatched and missing bindings, and
truncation beyond the requested interval. Tests compare directory
contents and bytes before and after each batch query.

For a separate installed check use the unmodified schema-defaults.md
file twice. Derive schema-1-2-8-1.ddm from the catalog vector by changing
the first two key payloads to 1 and 2, setting the descriptor length to
34 and replacing the descriptor with the first 34 bytes of the defaults
file with its two-byte count at offset 19 cleared. Query first 1, count 2,
--hex --max-bytes 8. Both installations returned 02000100 at offset 38
and 02000000 at offset 34. The original file was unchanged. Resolved
field 7 gave UINT 42 at row 0 and explicit NULL at row 1.

### Command coverage for 13.3.4

The same installed tests exercise all inspection categories. These
checks apply to the supported profiles and existing type domains.

| Category | Commands and observed checks in tests/inspect.py |
| --- | --- |
| Registry | registry preserves duplicate names, full IDs and custom definitions |
| Schema | schema reports row extents and growth, schema-catalog verifies layout identities |
| Section | sections retains opaque and encrypted metadata and rejects invalid dependency graphs |
| Key | map distinguishes INT and UINT and matches padded integers without losing the stored bytes |
| Record | record distinguishes missing, default and NULL, schema-batch preserves frame boundaries |
| Range | blob-range returns bytes 32 33 34 at offset 1 and rejects corruption, schema-batch checks aggregate limits |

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
