# Capacity table measurements (DDM-43, 5.1.9.2)

[The driver](../benchmarks/capacity.cpp) exercises the public
[capacity policies](CAPACITY-POLICIES.md) at
`213217a37eb8d0cc2e9e04914aeb71fbfb21f76bdcaabf4fbb816e783bcbe2d2`.
The comparison concerns caller-owned in-memory tables. SchemaDDM mode 9
has its own wire layout. These numbers do not predict file sizes.

## Reproduce

Run on a single ABI with Python 3, C++20, CMake, OpenSSL and Zstd.

~~~sh
set -e
for p in ON OFF; do
  d="build-capacity-$p"
  cmake -S . -B "$d" -DCMAKE_BUILD_TYPE=Release -DDDM_BUILD_TESTS=ON \
    -DDDM_BUILD_BENCHMARKS=ON -DDDM_WITH_OPENSSL="$p" -DDDM_WITH_ZSTD="$p"
  cmake --build "$d" --target ddm-bench-capacity
  ctest --test-dir "$d" -R capacity-benchmark --output-on-failure --no-tests=error
  "$d/ddm-bench-capacity" 3 > "capacity-$p.csv"
done
python3 benchmarks/check_capacity.py build-capacity-ON/ddm-bench-capacity \
  build-capacity-OFF/ddm-bench-capacity
~~~

The repetition count is 1–20. Each repetition emits five rows per
distribution. Fixed uses the largest length with a minimum of one.
Whole and chunked each use 8 and 32 byte slots. Chunks hold 16 bytes.
For ordinals i from 0 through 96, byte j is (31i + 17j) modulo 256.
Limits are 97 values, 65,536 logical bytes, 131,072 stored bytes per
table and no scratch allowance.

| Distribution | Length in bytes |
| --- | --- |
| empty | 0 |
| small | i modulo 9 |
| edges | cycle through 7, 8, 9, 15, 16, 17, 31, 32, 33, 48, 49 |
| large | 64 + (i modulo 65) |
| outliers | 513 at 0, 43 and 86, otherwise i modulo 7 |

Stored equals inline plus tail plus 97 native records. Unused equals
inline plus tail minus logical, including vacant external slots and
per-value chunk padding. Add the separate control column once for
the borrowed CapacityTable descriptor. Measurements exclude allocator
overhead, excess vector capacity, owner bookkeeping, temporary plans,
input and snapshots. During relocation both tables must coexist.

Each elapsed column uses steady-clock nanoseconds. Packing includes
internal planning. Relocation packs from a validated fixed table into
disjoint buffers, including source revalidation. Output allocation and
comparison with direct packing are outside these timings. Sequential
and permuted columns each time 97 reads with byte comparison. Every
read validates the entire table. The second order visits (37i modulo
97) exactly once per slot. Separate untimed checks verify all chunk
slices, source preservation and canonical records and bytes after
relocation. An undersized fixed width, one-byte storage shortfall and
modified offset must fail with the expected errors.

## Observations

Linux x86-64, GCC 14.2 Release, providers enabled. The outlier input
has 1,824 logical bytes. Each row includes 2,328 record bytes in stored
and requires another 56 bytes for the descriptor. Times are medians of
three runs in fixed order without cache isolation or warmup.

| Policy / width | Tail | Unused | Stored | Plan | Pack | Validate | Sequential | Permuted | Relocate |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Fixed 513 | 0 | 47937 | 52089 | 250 | 2104 | 12593 | 1490247 | 1779937 | 17513 |
| Whole 8 | 1539 | 491 | 4643 | 401 | 1242 | 1062 | 62296 | 59651 | 12873 |
| Whole 32 | 1539 | 2819 | 6971 | 171 | 1092 | 1403 | 112409 | 290962 | 13044 |
| Chunked 8 | 1584 | 536 | 4688 | 240 | 1082 | 862 | 60363 | 59801 | 12273 |
| Chunked 32 | 1584 | 2864 | 7016 | 110 | 901 | 1282 | 107811 | 107711 | 12252 |

Three 513-byte values each need 15 padding bytes under chunking,
explaining the 45-byte tail difference. Fixed reserves space for the
largest value in all 97 slots. The timing differences include repeated
padding checks and host load. No speed threshold or default follows.

## Checks

The benchmark CTest passed in both builds. The [independent arithmetic
check](../benchmarks/check_capacity.py) matched all 75 rows per build
excluding timings and rejected seven invalid invocations per build.
Strict GCC and Clang compilation passed with C++20, Wall, Wextra,
Wconversion and Werror.

Separate Release runs with OpenSSL, Zstd, Deflate and mmap enabled
together and disabled together each passed 21 CTests and seven installed
consumer tests. With ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
tools/run_vectors.py with provider verification passed 397 cases per
build without skips. Lazy checks covered 19 cases, mapped and buffered
paths recorded 19 observations each with fallback when disabled, and
large Blob checks passed 35 cases at both one and four workers per build.
These are regression checks. The benchmark uses synthetic values.
The schema-capacity fixture and ddm-spec FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
remain unchanged.
