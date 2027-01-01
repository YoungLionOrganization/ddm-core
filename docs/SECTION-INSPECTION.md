# Inspect ContainerDDM sections (DDM-85 · 13.3.4.3)

Use the installed command on a 1.0 or 1.1 ContainerDDM file.

```sh
ddm-inspect sections archive.ddm
ddm-inspect sections archive.ddm --id 7
ddm-inspect sections archive.ddm --dependencies
ddm-inspect sections archive.ddm --dependencies --max-references 500
```

## Directory queries

The first command returns a JSON array in stored directory order. The
second returns one object by unsigned decimal section ID. For example,
section 7 in the independent encrypted fixture yields

```json
{"id":7,"profile":1,"required":true,"encrypted":true,"offset":23,"length":54}
```

The profile is the numeric child profile declared in the directory.
Offset counts bytes from the beginning of the input. Length includes the
whole stored extent, including any encryption envelope. Use a JSON parser
that preserves unsigned 64-bit integers. Unknown optional entries retain
their profile numbers.

Opening the file checks directory framing, including uniqueness and
contiguous extents. Both queries read metadata without opening children.
Even a corrupt child, an unknown required profile or an encrypted section
without a key can have a valid directory entry. Listing it makes no claim
about child validity or authenticity.

## Dependency queries

The reader validates known children before the command prints any edges.
Unknown optional children are skipped. Unknown required children and
references to absent or unsupported targets fail validation. The command
supplies no keys. For encrypted known children, expect provider_unavailable
without OpenSSL and key_unavailable with OpenSSL.

Each object names the referencing section and its immediate target.
Pairs are unique and sorted by source then target. A cycle can appear as
`[{"source":7,"target":9},{"source":9,"target":7}]`. References inside a
nested container belong to its own graph. The default limit counts up to
1,000,000 references before deduplication. Lower it with --max-references.
Zero accepts a graph with no references. Each invocation shares a budget
of 1 GiB input, 256 MiB live allocations and 256 Mi work units across
reader operations. The reader's other limits still apply.

| Exit | Meaning |
| --- | --- |
| 0 | JSON result, including [] for an empty directory or graph |
| 1 | File, profile, validation or resource error reported on stderr |
| 2 | Invalid syntax or limit, with usage on stderr before opening the file |
| 3 | Valid directory with no matching ID, both streams empty |

## Evidence

Core `853e10c0825491cb2c55ebca0a6b14365b5998e506d175d382340ff498ecd62f`
implements the queries in tools/ddm-inspect.cpp using DocumentReader
from include/ddm/document.hpp and src/document.cpp. The CLI test in
tests/inspect.py first reproduced exit 2 for a valid mixed container
on the previous executable. It now checks the exact directory, the
maximum unsigned ID, empty input directories, wrong profiles including
a mixed StandardDDM root, bad flags, duplicate IDs, gaps, truncation,
invalid child magic and argument errors. Two references from 9 to 7
and one back from 7 to 9 yield the two pairs above at limit 3 and
resource_limit at limit 2. A dangling final edge produces no JSON.
Wrapping those children in a nested container gives an empty outer graph.
The tests compare input bytes and check for extra files after queries.

The directory and reference rules follow ddm-spec BOOTSTRAP-DRAFT.md
and the authenticated section rules follow FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
For independent checks, decode the mixed ContainerDDM hex block from
fixtures/complete-layouts.md and the block in fixtures/container-encrypted.md
at ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.
Run the first three commands above on each file, selecting its last ID.
Both installed tools reported opaque ID 3 at offset 83 with length 1 and
an empty graph for the mixed file. Both returned the encrypted object
above and failed graph validation at byte 23 with the expected provider
or key diagnostic. Neither input changed.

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
