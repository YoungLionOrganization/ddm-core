# Prefix and front coding measurements (DDM-44, 5.1.9.3)

[The driver](../benchmarks/prefix.cpp) uses the public [prefix
operations](PREFIX-CODING.md) at
`8f51028b8f5fe7b01b7417a4dd9b12a9cbbb170e64fc52e9990115423d140d77`.
Both modes preserve input order. Anchor compares with the first entry
of a block. Previous compares with the last entry seen. Both readers
check the path from the restart through the requested entry.

## Reproduce on the same ABI

Use C++20, CMake, Python 3, Zstd and OpenSSL.

~~~sh
set -e
for p in ON OFF; do
  d="build-prefix-$p"
  cmake -S . -B "$d" -DCMAKE_BUILD_TYPE=Release -DDDM_BUILD_TESTS=ON \
    -DDDM_BUILD_BENCHMARKS=ON -DDDM_WITH_OPENSSL="$p" -DDDM_WITH_ZSTD="$p"
  cmake --build "$d" --target ddm-bench-prefix
  ctest --test-dir "$d" -R prefix-benchmark --output-on-failure --no-tests=error
  "$d/ddm-bench-prefix" 3 > "prefix-$p.csv"
done
python3 benchmarks/check_prefix.py build-prefix-ON/ddm-bench-prefix \
  build-prefix-OFF/ddm-bench-prefix
~~~

Each of 1–20 repetitions emits 40 rows. Each input has 131 entries
of zero or 32 bytes. For zero-based ordinal i and byte j, reduce byte
values modulo 256 and use integer division.

| Distribution | Construction |
| --- | --- |
| empty | All lengths zero |
| duplicates | Empty at multiples of nine, otherwise j + floor(i/7) |
| namespace | Bytes 0 through 30, then i |
| groups | 31 copies of floor(i/11), then i |
| noise | 73i + 47j + ij, giving distinct first bytes |

Intervals 1, 8, 32 and 256 cover full restarts, two partial final
groups and one block. Steps sum i modulo interval over all ordinals
for one traversal. Max steps bounds a single read. Sequential and
permuted timings each cover all 131 indexed reads with exact budgets
and comparisons. The permutation visits 53i modulo 131. Plan, pack
and validation timings exclude buffer allocation and oracle generation.
The driver checks every record and concatenated suffix against the
source, including empty suffixes. It rejects a corrupt final offset,
checks short scratch where required and verifies unchanged output
when a nonzero replay budget is shortened by one.

Retained bytes count the suffix region, all native PrefixRecords and
sizeof(PrefixTable), which includes the plan and views. Scratch is
reported separately. The output buffer, input, oracle, allocator costs,
spare capacity and vector owners are excluded. This measures required
in-memory representation on this ABI. No file layout is implied.

## Grouped input observations

Linux x86-64 GCC 14.2 Release with providers enabled. Times below are
median nanoseconds over three repetitions in fixed order. No cache
isolation or warmup. Each row represents 4,192 logical bytes with
3,144 record bytes, 88 control bytes and 32 scratch bytes.

| Mode | Interval | Suffix bytes | Retained | Steps | Plan | Pack | Validate | Sequential | Permuted |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Anchor | 8 | 1960 | 5192 | 451 | 1853 | 3807 | 571 | 9117 | 9067 |
| Anchor | 32 | 3727 | 6959 | 1987 | 711 | 1814 | 622 | 14487 | 14377 |
| Anchor | 256 | 3882 | 7114 | 8515 | 521 | 1533 | 521 | 36508 | 36438 |
| Previous | 8 | 968 | 4200 | 451 | 2144 | 4538 | 952 | 8836 | 8926 |
| Previous | 32 | 627 | 3859 | 1987 | 2173 | 4578 | 762 | 14967 | 15338 |
| Previous | 256 | 503 | 3735 | 8515 | 2204 | 4598 | 591 | 39714 | 39844 |

Long blocks cross groups of eleven. An anchor then shares no first
byte with later groups. Previous can reuse 31 bytes within each group.
Increasing its interval from 32 to 256 saves 124 bytes at the cost of
6,528 additional steps per traversal. Timings depend on host load and
do not establish a default or a performance threshold.

## Verification

Both smoke CTests passed. The [Python check](../benchmarks/check_prefix.py)
derived suffix lengths from group identities and replay counts from
triangular sums. All 120 deterministic rows matched across builds.
Seven invalid calls failed per build. GCC and Clang compiled the driver
with C++20, Wall, Wextra, Wconversion and Werror.

Separate Release builds with OpenSSL, Zstd, Deflate and mmap enabled
together and disabled together each passed 21 CTests and seven installed
consumer tests. Against ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
tools/run_vectors.py with provider verification passed 397 cases per
build without skips. Each build covered 19 lazy cases, 19 observations
each for mapped and buffered paths (fallback when disabled), and 35
large Blob cases each at one and four workers. These regression checks
are separate from the synthetic prefix oracle. WD-013 and ddm-spec
FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
remain unchanged.
