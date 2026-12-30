# First and second differences (DDM-46, 5.1.9.5)

[The driver](../benchmarks/deltas.cpp) compares [first differences](INTEGER-DELTAS.md)
and [second differences](SECOND-DELTAS.md) at
`e93525073dedc7509103648c4472c4b56a9bb5d1d21c9110ef917f516bddbf7b`.
It uses the public indexed readers directly. There are no wrappers,
file headers or new format rules.

## Reproduce on one ABI

Use C++20, CMake, Python 3, OpenSSL and Zstd.

~~~sh
set -e
for p in ON OFF; do
  d="build-deltas-$p"
  cmake -S . -B "$d" -DCMAKE_BUILD_TYPE=Release -DDDM_BUILD_TESTS=ON \
    -DDDM_BUILD_BENCHMARKS=ON -DDDM_WITH_OPENSSL="$p" -DDDM_WITH_ZSTD="$p"
  cmake --build "$d" --target ddm-bench-deltas
  ctest --test-dir "$d" -R delta-benchmark --output-on-failure --no-tests=error
  "$d/ddm-bench-deltas" 3 > "deltas-$p.csv"
done
python3 benchmarks/check_deltas.py build-deltas-ON/ddm-bench-deltas \
  build-deltas-OFF/ddm-bench-deltas
~~~

Each repetition (1–20) emits 240 rows. Use 67 slots of 1, 8 or 17
little-endian bytes, interpreted as unsigned or two's complement.
With ordinal i starting at zero, the five families are constant 7,
i, i squared, alternating zero and all ones, and irregular bytes
(73i + 47j + ij) modulo 256 at byte j. Keep only the low slot bits.
Both predictors see identical slots. Intervals 1, 2, 16 and 128 cover
all checkpoints, pairs, a final three-value group and a single block.

Each traversal checks every reconstructed slot against the generated
source. Sequential visits i, permuted visits 29i modulo 67. Each read
allows exactly ordinal modulo interval replay steps. Steps sum those
budgets over one traversal. Timings include comparison and the reader's
path checks. Packing includes internal planning. Allocations, CSV output
and negative tests are outside the four timed regions.

Retained bytes sum verbatim checkpoints, packed signs, packed magnitudes
and the native plan. Scratch requires one or two slots and is separate.
Output, source, owner objects, allocator overhead and unused capacity
are excluded. The final three columns contain exact hexadecimal streams
for correctness checks. Empty streams give empty fields.

## Observations

Linux x86-64 GCC 14.2 Release with providers enabled. Medians of three
fixed-order runs in steady-clock nanoseconds without cache isolation.
All rows below use 17-byte unsigned slots (1,139 logical bytes).

| Input | Predictor | Interval | Bits | Retained | Steps | Plan | Pack | Sequential | Permuted |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Quadratic | 1 | 16 | 8 | 219 | 483 | 1873 | 4838 | 21750 | 21701 |
| Quadratic | 2 | 16 | 8 | 227 | 483 | 2515 | 6112 | 33262 | 25717 |
| Quadratic | 1 | 128 | 8 | 156 | 2211 | 1993 | 5160 | 89457 | 89567 |
| Quadratic | 2 | 128 | 2 | 115 | 2211 | 2535 | 6432 | 106999 | 107039 |
| Extremes | 1 | 16 | 136 | 1211 | 483 | 2645 | 6141 | 47519 | 47589 |
| Extremes | 2 | 16 | 137 | 1227 | 483 | 3927 | 10720 | 67696 | 68167 |

After each restart the second predictor must store a first difference.
For squares, the block starting at 64 begins with a difference of 129,
forcing eight bits across the stream. One block needs only two bits
but increases total replay. The alternating reversal needs 137 bits
because twice the unsigned maximum exceeds the slot width. No timing
threshold or default interval follows.

## Checks

Both smoke CTests passed. The [Python oracle](../benchmarks/check_deltas.py)
used arbitrary precision differences and packed integers to verify all
three streams including padding. All 720 rows matched across builds
excluding timings. Seven invalid calls failed per build. The driver
checks output preservation for a one-step shortfall where applicable
and for a one-byte checkpoint shortage across all three output regions.
GCC and Clang compiled with C++20, Wall, Wextra, Wconversion and Werror.

Release builds with OpenSSL, Zstd, Deflate and mmap together enabled
and disabled each passed 21 CTests and seven installed consumer tests.
With ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
tools/run_vectors.py with provider verification passed 397 cases per
build without skips. Each build covered 19 lazy cases, 19 observations
each for mapped and buffered paths (fallback when disabled), and 35
large Blob cases each at one and four workers. Those regression checks
are separate from the synthetic delta oracle. WD-013 and ddm-spec
FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
remain unchanged.
