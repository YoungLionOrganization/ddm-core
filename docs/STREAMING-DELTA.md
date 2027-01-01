# DDM-90 · Bounded streaming range selection (10.2.8.2)

Use stable regular inputs, fresh output paths and a build with OpenSSL
for SHA-256. Both inputs must pass document validation.

```sh
ddm-inspect delta-create base.ddm revised.ddm patch.ddm --stream
ddm-inspect validate patch.ddm --full
ddm-inspect delta-apply base.ddm patch.ddm restored.ddm
cmp revised.ddm restored.ddm
```

The command calls `create_delta_file_streaming` in src/storage.cpp,
declared in include/ddm/revisions.hpp. Application still checks the
declared sizes, base digest, reconstructed document and target digest.
Use the exact base file. Equal logical values can have different bytes.

## How the writer chooses a patch

The writer hashes both documents and trims equal prefixes and suffixes.
The original single replacement remains a candidate. An identical pair
needs only the header. For a sufficiently long middle the writer also
scans for retained runs in two 64 KiB buffers. It remembers base and
revised coordinates separately, so insertion bytes always come from the
revised stream and removals always refer to the original base.

A gap of up to 24 equal bytes stays in the pending edit. At 25 bytes
the writer closes it and skips the matching run, including across reads.
At a mismatch the writer first checks for 25 equal bytes after replacing
one byte. Otherwise it tries skipping 1 through 128 bytes in either
stream, checking exact matches, base first at each distance. A 153-byte
lookahead overlaps nonfinal blocks. After 1024 mismatch searches the
writer continues aligned comparisons without further shift probes.
A candidate that needs more than 256 ranges is discarded. This bounds
memory and search work even on repetitive or densely changed data.
The search is greedy and can miss savings on large shifts or repeated
sequences. There is no guarantee of a globally minimal diff.

Each plan costs 113 header bytes plus 24 bytes per physical entry plus
the inserted payload. Insertions split at the smaller of 64 KiB and
max_value_bytes. Only the first piece removes base bytes. Subsequent
pieces insert at the end of the removal in directory order. A pure
deletion occupies one entry. The range cap applies to logical ranges
before this split. Both plans must independently qualify under max_fields
and max_file_bytes to be eligible. The simpler plan wins ties. A smaller
plan can succeed even when the simple replacement exceeds the file cap.

The optional operation context charges input for hashing, block reads
including overlap, and insertion reads. It charges work for those passes
and up to 25 units per anchor comparison. Parser, staging and publication
charges also apply. Budget or I/O errors stop the operation. The fallback
never retries a failed read or bypasses a limit. Before publishing at a
fresh path the writer checks the emitted size and validates the staged
delta. No semantic operation or catalog policy is introduced.

## Evidence

- Core `712b6fce94578b5d0d6857ae1b999a621afce110b091dbe819e660f77f675570`
- [1.1 mode 11 grammar](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md#persistent-snapshot-deltas)
- [Independent snapshot and delta vectors](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/snapshot-delta.md)

In tests/revisions.cpp, exercise_streamed_ranges changes the first and
last byte of an 80000-byte string in an 80038-byte document. Before
DDM-90, the size check failed with an 80161-byte patch. The new patch
measured 163 bytes, saving 79998 bytes. Application recovered the exact
target. These are encoded sizes for this input, not throughput estimates.

| Other local controls | Observed result |
| --- | --- |
| 24 and 25 equal bytes between two changes | One entry and two entries respectively |
| One-entry limit with a 25-byte gap | 164-byte simple replacement |
| Insertion at payload index 65535 and deletion at 75000 with both ends changed | Four entries and 214 bytes in both directions |
| 70000 changed bytes, 9999 equal bytes and a final change | Three entries, including a split insertion |
| 257 isolated replacements | Complete simple replacement |
| Output and temporary caps of 163 then 162 bytes | Exact fit succeeded, smaller caps failed without publication |

The same suite checks cancellation, input and work limits, identical
snapshots and destination collisions. In tests/inspect.py,
check_stream_ranges constructs the expected mode 11 file independently
using Python integer encoding and hashlib for two binary controls. It
checks shifted offsets, resized targets, incorrect bases, existing paths
and the unavailable provider. These local checks supplement the pinned
DELTA-GENERATE-STREAM and DELTA-APPLY-STREAM cases, which both passed.

On Linux x86-64 GCC 14 syntax checking and Clang 19 object compilation
passed for src/storage.cpp and tests/revisions.cpp with -std=c++20
-Wall -Wextra -Wconversion -Werror -Iinclude. The following checks
passed in a clean source archive and a separate CMake build with
DDM_ENABLE_SANITIZERS=ON and DDM_WITH_OPENSSL=ON respectively.

```sh
make test-revisions DDM_WITH_OPENSSL=1 CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
ctest --test-dir "$sanitized" -R '^(revisions|inspect)$' --output-on-failure
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
using the core revision above. With mapping, OpenSSL, Deflate and Zstd
enabled together and disabled together, each build passed 29 CTests,
15 installed consumer tests and 397 independent cases with no failures,
errors or untested cases. Large Blob checks passed 35 cases with one
and four workers in each configuration. These are regression checks.

Both installations passed python3 tests/inspect.py "$prefix/bin/ddm-inspect".
