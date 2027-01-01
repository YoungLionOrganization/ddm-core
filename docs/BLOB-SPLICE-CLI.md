# DDM-89 · Edit a BlobDDM snapshot (13.3.5.2)

Use `ddm-inspect blob-splice` on a stable 1.1 mode 10 file. Each command
requires a new output name. Keep both inputs unchanged until it returns.
For a blob containing two nine-byte chunks, these examples replace five
bytes across the boundary, append a chunk, then delete that last chunk.

```sh
printf XYZ > patch.bin
ddm-inspect blob-splice pair.ddm --bytes 7 5 --insert patch.bin --output revised.ddm --chunk-bytes 9
ddm-inspect blob-splice revised.ddm --chunks 2 0 --insert patch.bin --output appended.ddm
ddm-inspect blob-splice appended.ddm --chunks 2 1 --delete --output trimmed.ddm
ddm-inspect validate trimmed.ddm --full
```

The two decimal numbers specify the zero-based start and removal count
in plaintext bytes or complete chunks. With zero removal, insertion at
the end appends. To truncate, delete the suffix. Deleting everything
produces a valid zero-chunk blob. Use a positive count with `--delete`.
An empty insertion file is an error. No argument reads from stdin.

On success the first command returns exit 0 and prints one line.

```json
{"operation":"blob-splice","published":true,"unit":"bytes","first":7,"removed":5,"inserted_bytes":3}
```

Usage errors exit 2. File, range, validation and publication errors exit
1 with a diagnostic on stderr and no JSON. Existing destinations,
including either input, are never replaced. Use stable regular inputs
and a trusted output directory. Paths beginning with two hyphens or
named a single dash require an explicit directory prefix.

## Limits and validation

- The binary insertion is limited to 16 MiB before allocation. The
  command reads it through FileSource and accounts for its allocation
  in the same operation context used for the edit.
- After the output name, set `--max-bytes` to 1 through 67108864 to
  constrain the encoded input blob and output separately. The default
  is 64 MiB each. The inspection context also limits cumulative input
  to 1 GiB, live allocations to 256 MiB and work to 268435456 units.
- `--chunk-bytes` sets the upper bound for newly built raw chunks
  (1 through 16777216, default 65536). The original length width and
  reader limits can reduce this further. An unrepresentable chunk count
  fails. A whole-chunk insertion can produce multiple new chunks.
- Core validates every original chunk, including removed chunks. It
  copies unaffected frames verbatim, rebuilds boundary fragments and
  inserted bytes as raw frames, then validates the staged result before
  publishing it. A missing decoder prevents publication even if the
  edit would have removed the compressed frame.

The CLI in tools/ddm-inspect.cpp calls splice_blob_file and
splice_blob_chunks_file in src/storage.cpp (10.5.4). The
[1.1 chunk grammar](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md#chunked-blobddm)
is unchanged. No key lookup is performed. Authenticated mutation and
reuse remain open under [WD-029](WIRE-DECISIONS-OPEN.md). This evidence
covers only the mode 10 leaf of 13.3.5.

## Evidence

The first cross-boundary test exited 2 with usage on the pre-feature CLI.
At Core `1102d124b8f4a7c28e98754e75159bdc0484cdebffae75c9b7ae77834f8e02f6`,
tests/inspect.py::check_blob_splice exercises the
[raw pair and Zstd controls](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/blob-chunks.md)
and the [mode 13 rejection](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/blob-authenticated.md).
These independent inputs and expected file edits exercise candidate API
behavior. The CLI assertions are local regression tests.

The replacement extracted as `1234567XYZ456789` and matched both
expected frames including CRC32C. Appending XYZ succeeded at 61 bytes
and failed at 60. A 50-byte input cap rejected the 51-byte pair.
Tests compared directory contents across failures, including a damaged
last chunk selected for deletion, excess count, range overflow, invalid
flags, insertion size violations and late destination collisions.
Both mixed frame orders passed with Zstd and failed closed without it.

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
