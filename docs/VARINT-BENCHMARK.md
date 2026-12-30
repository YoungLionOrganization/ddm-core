# VARINT and ZigZag measurements (DDM-45, 5.1.9.4)

[The driver](../benchmarks/varint.cpp) measures the [revision 1
transforms](VARINT.md) at
`8ea49afa6b98e2759bf4f885353d28616f150b65ccd091901b72e7a4358f09ee`.
Offset indexing is a benchmark experiment on validated immutable bytes.
It adds no library seek operation, file metadata or persisted encoding.

## Reproduction

Use C++20, CMake, Python 3, OpenSSL and Zstd on one ABI.

~~~sh
set -e
for p in ON OFF; do
  d="build-varint-$p"
  cmake -S . -B "$d" -DCMAKE_BUILD_TYPE=Release -DDDM_BUILD_TESTS=ON \
    -DDDM_BUILD_BENCHMARKS=ON -DDDM_WITH_OPENSSL="$p" -DDDM_WITH_ZSTD="$p"
  cmake --build "$d" --target ddm-bench-varint
  ctest --test-dir "$d" -R varint-benchmark --output-on-failure --no-tests=error
  "$d/ddm-bench-varint" 3 > "varint-$p.csv"
done
python3 benchmarks/check_varint.py build-varint-ON/ddm-bench-varint \
  build-varint-OFF/ddm-bench-varint
~~~

A run accepts 1–20 repetitions. Each emits 72 rows from four input
families, widths 1, 8 and 17 bytes, two interpretations and three
index strides. Each stream holds 257 little-endian slots. Identical
bits can represent different logical integers under unsigned and
two's-complement interpretation. ZigZag applies only to the latter.

| Family | Construction for ordinal i and byte j starting at zero |
| --- | --- |
| small | i modulo 128 |
| near_zero | floor(i/2) modulo 128, complement every byte for odd i |
| edges | Alternate powers of two and their predecessors. Cycle exponents through positive multiples of seven up to the slot bit count rounded up to a multiple of seven, clamping each to the sign bit position. |
| noise | Byte (73i + 47j + ij) modulo 256 |

The driver bounds encoded length by 257 times ceil(width × 8 / 7).
It validates before indexing, checks that truncation and a one-byte
budget shortfall preserve output, then compares bulk output with input.
For each stride, a complete terminator scan records an offset at each
multiple of the stride including zero. Stride 512 retains one offset.
Lookup visits all ordinals in order 53i modulo 257. It scans past
i modulo stride values for target i, locates its end and unpacks the
exact slice with a one-value plan. The comparison uses the verified
bulk output. The offset scan assumes the validated buffer stays unchanged.

Retained bytes sum encoded bytes, sizeof(VarintPlan) and native size_t
offsets. This representation excludes caller policy parameters, vector
owners, allocator overhead, spare capacity, original input, decoded
output and temporary slots. The first four timings are measured once
per stream and repeated across its three rows. Packing includes internal
planning and decoding includes validation. Index time includes allocation.
Lookup time includes all 257 checks. Timings use steady-clock nanoseconds.

## Observations

Linux x86-64 GCC 14.2 Release with both providers enabled. Medians of
three runs in fixed order without warmup or cache isolation. For
near_zero at 17 bytes the logical buffer occupies 4,369 bytes and
the plan occupies 40 bytes.

| Interpretation | Stride | Encoded | Index | Retained | Max skip | Total skipped | Index ns | Lookup ns |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Unsigned | 1 | 2689 | 2056 | 4785 | 0 | 0 | 1814 | 21810 |
| Unsigned | 16 | 2689 | 136 | 2865 | 15 | 1920 | 2044 | 29535 |
| Unsigned | 512 | 2689 | 8 | 2737 | 256 | 32896 | 1803 | 158045 |
| ZigZag | 1 | 385 | 2056 | 2481 | 0 | 0 | 601 | 13615 |
| ZigZag | 16 | 385 | 136 | 561 | 15 | 1920 | 581 | 15710 |
| ZigZag | 512 | 385 | 8 | 433 | 256 | 32896 | 591 | 36348 |

For ZigZag, moving from stride 16 to one offset saved 128 bytes and
required scanning past 30,976 more values. The same bit patterns
include large unsigned magnitudes, so interpretation must follow the
logical type. No timing threshold or default is inferred.

## Verification

Both benchmark CTests passed. The [Python check](../benchmarks/check_varint.py)
used arbitrary precision bit lengths and triangular skip sums. All
216 rows matched across builds excluding timings. Each build rejected
seven invalid calls. GCC and Clang compiled the driver with C++20,
Wall, Wextra, Wconversion and Werror.

Release builds with OpenSSL, Zstd, Deflate and mmap together enabled
and disabled each passed 21 CTests and seven installed consumer tests.
With ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
tools/run_vectors.py with provider verification passed 397 cases per
build without skips. Each build covered 19 lazy cases, 19 observations
each for mapped and buffered paths (fallback when disabled), and 35
large Blob cases each at one and four workers. These regression checks
are separate from the synthetic numeric oracle. WD-013 and ddm-spec
FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
remain unchanged.
