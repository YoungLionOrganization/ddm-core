# DDM-84 · Find and inspect catalog layouts (13.3.4.2)

Use a stable, trusted Schema Catalog 1 directory. To find the keys
for schema 23 revision 4, compare a populated file with its catalog
and inspect layout 8, run the following read-only commands.

```sh
ddm-inspect schema-catalog catalog list 23 4
ddm-inspect schema-catalog catalog match v4.ddm
ddm-inspect schema-catalog catalog show 23 4 8 latest
ddm-inspect schema-catalog catalog show 23 4 8 1
```

Each successful query prints one JSON document. For the single entry
in the independent catalog fixture, both collection queries return

```json
[{"id":23,"revision":4,"layout_id":8,"layout_revision":1,"mode":5,"field_count":1}]
```

- `list` validates every canonical entry for the specified logical
  identity. A malformed historical entry prevents a partial result.
- `match` validates the entire SchemaDDM 1.1 file and all candidates
  for its logical identity. It returns every matching key in numeric
  layout and revision order. Comparison includes metadata widths,
  ordered fields, defaults and features. Stored row count and values
  do not identify a layout. Multiple keys can describe the same file.
- `show` takes the four [migration key](SCHEMA-MIGRATION-CLI.md)
  components. With a numeric physical revision, only that exact entry
  is opened. With `latest`, the reader scans names and verifies the
  highest canonical revision of the specified layout. A broken head
  fails the query. A valid head can be inspected even if an older
  revision is corrupt.

For that fixture both detail queries return

```json
{
  "id": 23, "revision": 4, "layout_id": 8, "layout_revision": 1, "mode": 5,
  "metadata_widths": {"id": 1, "type": 1, "length": 1, "reference": 1, "offset": 1},
  "fields": [{"id": 1, "type_id": 3, "width": 1, "flags": 0, "has_default": false}]
}
```

The field order and properties follow [schema inspection](SCHEMA-INSPECTION.md).
The reports omit file paths, payloads and default contents. Preserve
unsigned 64-bit integers when parsing JSON. Physical key components
must be positive. A match identifies an existing layout. Choose the
target of a migration separately using its explicit four numbers.

## Limits and errors

Append `--max-entries N` to list, match or latest to reduce the scan
limit from 10000. Every directory entry counts, including unrelated
names. Zero allows only an empty directory. Exact lookup skips the
scan and rejects this option. List and match accept at most 1024
candidates for the logical revision before filtering. Each catalog
entry is limited to 4 MiB. One context per command bounds charged
input to 1 GiB, live allocation to 256 MiB and work to 268435456 units.
Keep the input and directory unchanged until the command returns.

| Exit | Result |
| --- | --- |
| 0 | Complete report, including an empty array for no collection results |
| 1 | I/O, validation or resource diagnostic on standard error |
| 2 | Usage error before opening input |
| 3 | No selected entry for show, with both streams empty |

## Evidence

- ddm-core `34fc33f27c9aa21b073d99032b646fb463ad84a31d11015f6aadb9ed12838e96`
- ddm-spec SCHEMA-CATALOG-1.md and FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-catalog.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The initial tests/inspect.py list query returned usage exit 2 on the
previous binary. tools/ddm-inspect.cpp now calls the public catalog
functions in src/schema_catalog.cpp. The independent container and
a derived one-row UINT block produced the reports above. Derived
aliases and a wider descriptor gave six inventory entries and five
matches, including the maximum unsigned 64-bit key. Tests cover
exact and short scan limits, invalid arguments, missing selections,
a malformed source row, damaged history and head, and unchanged
directory contents. An additional derived mode 7 descriptor verifies
default presence and field order without exposing the default.

For a separate limit check, copy the independent entry into an empty
directory with physical revisions 1 through 1024. Set the eight bytes
at offset 132 to each revision in little-endian order and use the
corresponding canonical filenames. List returned all 1024 in order.
Adding revision 1025 caused resource_limit with no JSON. Latest still
selected 1025. Extending that entry to 4194305 bytes made latest fail
with resource_limit.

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
Both also passed the additional 1024-entry boundary check. The four
example commands on the provider-enabled installation produced the
JSON shown above using the independent catalog and derived block.
