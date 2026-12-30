# Serialized sequence layouts (DDM-48, 5.1.9.7)

[The driver](../benchmarks/sequences.cpp) uses encode_sequence and
DocumentReader at
`044d143866f7bbe9e89611a918239c173dd819a1a550cfa86f9557003ad68a2e`.
It covers the eleven supported StandardDDM and PackedDDM combinations
of SequenceLayout. All inputs are homogeneous UINT, including the
heterogeneous-capable mode. This comparison excludes nested records,
optional extensions, mixed logical types and nullable offsets.

## Reproduce

Use C++20, CMake, Python 3.8 or newer, OpenSSL and Zstd.

~~~sh
set -e
for p in ON OFF; do
  d="build-sequences-$p"
  cmake -S . -B "$d" -DCMAKE_BUILD_TYPE=Release -DDDM_BUILD_TESTS=ON \
    -DDDM_WITH_OPENSSL="$p" -DDDM_WITH_ZSTD="$p"
  cmake --build "$d" --target ddm-bench-sequences
  ctest --test-dir "$d" -R sequences-benchmark --output-on-failure --no-tests=error
  "$d/ddm-bench-sequences" 3 > "sequences-$p.csv"
done
python3 benchmarks/check_sequences.py build-sequences-ON/ddm-bench-sequences \
  build-sequences-OFF/ddm-bench-sequences
~~~

Each repetition (1–20) emits 55 CSV rows. Each document contains 67
values, with a 4,096-byte output limit and two-byte metadata widths.
For zero-based ordinal i, the five distributions are zero, runs of
floor(i/13) × 257, repeats of (7i modulo 11) × 37, mixed widths
(i + 1) × 256 raised to the power (floor(i/3) modulo 8) where only
256 is exponentiated, and descending values starting at 2^64 − 1.

Logical bytes sum the shortest nonempty little-endian representations.
Fixed slots zero-extend every input to the largest required width.
Payload counts actual value bytes, including fixed padding, one value
per run or dictionary entry, or the complete bitstream with padding.
Index counts the initial and terminal offsets and all intermediate
offsets in mode 4 or all dictionary IDs in mode 9. Framing includes
the 18-byte header, mode, count, type fields, lengths, run and group
controls, nullable flag and bit width where present. Payload, index
and framing sum to the entire file shown in the last column as hex.
These costs exclude all in-memory structures.

Encode includes the writer's internal work but excludes input preparation.
Open uses memory. Full validation, list materialization and indexed
access use that same reader in order. List timing excludes the subsequent
UINT checks. Lookup includes checking all 67 results in order 29i modulo
67 against the same input oracle. Each check requires UINT and compares
the decoded magnitude, allowing fixed padding. No cold-cache, native
memory or universal speed claims follow.

## Observations

Linux x86-64 GCC 14.2 Release with providers enabled. Median steady-clock
nanoseconds over three repetitions in fixed order, without cache isolation.

| Input / profile / mode | Payload | Index | Framing | File | Encode | Open | Validate | List | Lookup |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed / Standard 0 | 286 | 0 | 289 | 575 | 10389 | 351 | 5730 | 6833 | 73818 |
| Mixed / Standard 1 | 286 | 0 | 157 | 443 | 8546 | 391 | 4869 | 6052 | 44633 |
| Mixed / Standard 2 | 536 | 0 | 25 | 561 | 6733 | 351 | 4328 | 4949 | 5711 |
| Mixed / Standard 3 | 286 | 0 | 117 | 403 | 9057 | 1192 | 4348 | 5239 | 7284 |
| Mixed / Standard 4 | 286 | 136 | 24 | 446 | 10379 | 1212 | 5671 | 6622 | 7594 |
| Runs / Packed 7 | 11 | 0 | 49 | 60 | 3657 | 792 | 521 | 2725 | 6421 |
| Runs / Packed 8 | 93 | 0 | 24 | 117 | 3086 | 401 | 70 | 4348 | 5361 |
| Runs / Packed 9 | 11 | 134 | 37 | 182 | 10058 | 601 | 1403 | 5781 | 6802 |

Mixed inputs require 250 extra value bytes under fixed placement.
Adaptive groups reduce framing compared with individual lengths.
For runs, both dictionary and RLE store eleven value bytes. Dictionary
adds 134 bytes of indices. The result depends on the distribution.

## Checks

Both smoke CTests passed. The [Python checker](../benchmarks/check_sequences.py)
reconstructed every complete file and cost component. All 165 rows
matched across builds excluding timing. Seven invalid calls failed per
build. The driver rejected all five unsupported profile/layout pairs,
one-byte output shortfalls and one-byte truncations. GCC and Clang
compiled with C++20, Wall, Wextra, Wconversion and Werror.

Release builds with OpenSSL, Zstd, Deflate and mmap together enabled
and disabled each passed 21 CTests and seven installed consumer tests.
With ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
tools/run_vectors.py with provider verification passed 397 cases per
build without skips. Each build covered 19 lazy cases, 19 observations
each for mapped and buffered paths (fallback when disabled), and 35
large Blob cases each at one and four workers. These regression checks
are separate from the local byte oracle. See packed-choice.md in the
fixture corpus and ddm-spec FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
