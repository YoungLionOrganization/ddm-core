# Inspect document-local registries (DDM-86 · 13.3.4.4)

Use the installed command on StandardDDM field and list roots or
PackedDDM lists. For a SchemaDDM layout use [schema](SCHEMA-INSPECTION.md).
Mixed roots and containers have separate child contexts. This command
queries only the supplied document and never imports declarations.

```sh
ddm-inspect registry standard.ddm
ddm-inspect registry standard.ddm --field 2
ddm-inspect registry standard.ddm --name age
ddm-inspect registry custom.ddm --type 300
```

The full report contains a fields array in declaration order and a
type_registry object or null. Entries include unused declarations and
fields used only inside nested records. An empty array is valid. The
second command on STD-FIELD-001 returns one declaration

```json
{"id":2,"name":"age","type_id":3,"type":"UINT"}
```

The name query returns an array of every exact match in declaration
order. Matching compares the argument bytes to the UTF-8 name without
case folding or normalization. Pass an empty argument for an empty name.
Command-line arguments cannot carry embedded NUL. Use --field or the
full report for such names. JSON escapes control bytes, quotes and
backslashes. Use a parser that preserves unsigned 64-bit integers.

A field with a custom type carries type CUSTOM and its numeric local
type_id. Use --type with that number to select one definition within
the registry. The first independent custom fixture gives

```json
{
  "id": "101112131415161718191a1b1c1d1e1f",
  "revision": 7,
  "definitions": [
    {
      "local_id": 300,
      "stable_id": "000102030405060708090a0b0c0d0e0f",
      "revision": 3,
      "namespace": "org.test",
      "name": "Count",
      "base_id": 3,
      "base": "UINT"
    }
  ]
}
```

The full report lists all definitions in increasing local ID order.
Registry and stable IDs use lowercase hexadecimal in source byte order.
To compare custom types across files, use the namespace, stable ID and
type revision together. Display names, local numbers and registry
revisions can change independently.

## Validation and limits

The command checks arguments before opening the file and runs full
reader validation before any output or lookup result. This includes
values outside the query. Large documents can exhaust the shared
inspection budget of 1 GiB cumulative input, 256 MiB live allocations
and 256 Mi work units. Other reader limits still apply. The tool
streams declarations from the reader without displaying stored values.

| Exit | Result |
| --- | --- |
| 0 | JSON on stdout |
| 1 | Input, profile, validation or limit error on stderr, empty stdout |
| 2 | Invalid syntax or unsigned decimal argument, usage on stderr |
| 3 | No matching field, name or custom type, both streams empty |

## Evidence

Core `7a23b704fc4fb7decc7acab416d19712b437f3afea785777938f50abd45564b9`
uses the public registries in include/ddm/document.hpp and src/document.cpp
from tools/ddm-inspect.cpp. The first STD-FIELD-001 query in tests/inspect.py
returned usage status 2 on the previous binary. Tests now compare parsed
JSON, including a two-definition registry, repeated and empty names,
embedded control characters, UTF-8, ID zero and the maximum unsigned ID.
They cover missing selectors, invalid arguments before file access,
duplicate declarations, unsupported descriptors and malformed UTF-8.
Truncating the last value suppresses both an earlier match and a
missing-name result. Query checks compare input bytes and directory
contents on success and failure.

References are BOOTSTRAP-DRAFT.md and FORMAT-1.1.md (features 0x0001
and 0x0002) at ddm-spec
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
At ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
decode the first hex block from fixtures/standard-field.md and
fixtures/list-registry.md and all three from fixtures/type-registry.md.
Run the full report on each and --type with each custom local ID.
Both installed tools reported field IDs 1, 2, 3 and list declarations
5, 9 despite storage order 9, 5. The three custom reports showed
300/Count, 400/Total and 300/Count with identical stable ID bytes.
Only the last changed namespace from org.test to org.other.
The selected type reports matched each full registry.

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
