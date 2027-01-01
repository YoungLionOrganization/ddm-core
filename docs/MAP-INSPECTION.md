# Inspect MAP keys and pairs (DDM-87 · 13.3.4.5)

Select a MAP by field ID in a StandardDDM 1.1 field root or by element
index in a StandardDDM or PackedDDM 1.1 list. All indices start at zero.

```sh
ddm-inspect map sample.ddm --field 1
ddm-inspect map sample.ddm --field 1 --at 0
ddm-inspect map sample.ddm --field 1 --key UINT 0100
ddm-inspect map list.ddm --element 0 --key STRING 616263
ddm-inspect map list.ddm --element 0 --key NULL ''
```

The first command lists keys in stored order as an array of objects
with index and key. An empty MAP gives `[]`. The second and third
commands select the same pair in the independent map-set.md fixture.

```json
{
  "index": 0,
  "key": {"type_id": 3, "type": "UINT", "length": 1, "hex": "01"},
  "value": {"type_id": 5, "type": "STRING", "length": 1, "hex": "41"}
}
```

The length counts payload bytes. Hex preserves those bytes, including
the original integer width. A registered value has label CUSTOM and
retains its document-local type_id. Use [registry](REGISTRY-INSPECTION.md)
to resolve it. A composite value's hex contains the encoded payload.
Listing keys omits values.

## Lookup rules

Use uppercase type names and two hex digits per byte, with either case
for the digits. Supply a separate empty argument for zero bytes. The
command accepts up to 4096 query bytes. This bound applies to the
argument only. Use --at to inspect a pair with a larger stored key.

| Type | Identity |
| --- | --- |
| NULL | Empty payload |
| BOOL | One byte, 00 or 01 |
| INT, TIMESTAMP, DURATION | Signed little-endian integer within the specified type |
| UINT | Unsigned little-endian integer |
| STRING | Exact UTF-8 bytes, including embedded zeroes |
| BYTES | Exact octets |

Numeric payloads require at least one byte. Redundant high zero bytes
on UINT and redundant high sign extension on signed types do not affect
identity. Type always matters. INT 01 misses the example UINT key.
Floating point, custom and composite keys are outside the 1.1 domain.

The command validates the entire document before reporting success or
absence. A duplicate key or SET member elsewhere invalidates the query.
The shared reader budget allows 1 GiB cumulative input, 256 MiB live
allocations and 256 Mi work units. Reader limits include 16 MiB per
value and at most 50,000 pairs per MAP. The tool keeps the selected
field or element alive while visiting pairs. Listing stores borrowed
key views. Typed lookup canonicalizes the argument once and compares
same-type keys in chunks. It does not build a separate index.

| Exit | Meaning |
| --- | --- |
| 0 | JSON result |
| 1 | Input, document, selector context, scalar payload or resource error on stderr |
| 2 | Invalid command syntax, hex syntax, label or argument limit, with usage on stderr |
| 3 | No such field, element, pair position or typed key, both streams empty |

## Evidence

At core `7b555d990ebec96c1385c4c0cccb3a0d8ae362506c4acee15675de989dc6aa5e`,
tools/ddm-inspect.cpp uses DocumentReader from include/ddm/document.hpp
and src/document.cpp for validation, field and element access, visit_map,
canonical_bytes and stream_canonical_bytes. The initial test in
tests/inspect.py received usage status 2 on the earlier executable.

The scalar and canonical rules come from FORMAT-1.1.md at ddm-spec
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
Decode the first hex block in fixtures/map-set.md at ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
as sample.ddm. Both installed builds produced the example above for
--at 0 and --key UINT 0100. Changing the final two bytes to 01 00
produced invalid_structure at byte 43 in field 2 with status 1 and
empty stdout on --at 0.

The regression suite also applies the documented STD-VISIT-MAP-PAIR
extension and derives a duplicate MAP key with a different width.
Additional local controls cover both list profiles, unsorted keys,
all eight types, a 17-byte magnitude, empty keys, NULL versus empty
STRING, invalid UTF-8 and BOOL, missing positions, bad arguments and
unchanged files. Two 4096-byte keys differing only at the last byte
select the correct pair across a canonical chunk boundary. A 4097-byte
query fails before I/O. A MAP derived from fixtures/type-registry.md
retains value type 300 and bytes 2a00.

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
