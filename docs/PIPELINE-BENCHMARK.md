# Ordered pipeline measurements (DDM-42, 5.1.9.1)

At e6b3fcfbe78398d2d204d05b550cd67c296a21c2385d08ea218812f80911c7c4,
[the driver](../benchmarks/pipeline.cpp) exercises every revision 1
[start and wrapper sequence](ORDERED-PIPELINE.md). This covers the
in-memory pipeline subset of 5.1.9. Standalone encodings, file layouts
and capacity policies remain outside this measurement.

## Repeat locally

Run from the repository root with CMake, C++20, Python 3, Zstd and OpenSSL.

~~~sh
set -e
for p in ON OFF; do
  d="build-pipeline-$p"
  cmake -S . -B "$d" -DCMAKE_BUILD_TYPE=Release -DDDM_BUILD_TESTS=ON \
    -DDDM_BUILD_BENCHMARKS=ON -DDDM_WITH_ZSTD="$p" -DDDM_WITH_OPENSSL="$p"
  cmake --build "$d" --target ddm-bench-pipeline
  ctest --test-dir "$d" -R pipeline-benchmark --output-on-failure --no-tests=error
  python3 benchmarks/check_pipeline.py "$d/ddm-bench-pipeline" "$p"
  "$d/ddm-bench-pipeline" 3 >"samples-$p.csv"
done
~~~

One repetition generates 100 rows in fixed order. The driver accepts
1–20 repetitions. Each input has 1,027 eight-byte little-endian slots.
Constant uses 7, runs use floor(i/64), scattered uses the low four bits
of mt19937_64 seeded with 42, increasing starts at one million and noise
uses all 64 bits from the same seed. Delta checkpoints every 32 slots
leave three in the final group. Limits allow 8,216 elements (opaque
counts bytes), 8,216 logical bytes, 65,536 intermediate and stored bytes
each and 32,864 replay steps.

The sequential oracle is the generated buffer. Each decode must match
every byte, then every slot in Fisher–Yates order (mt19937_64 seed 43,
modulo remaining length). Eight fresh full decodes each check one slot
from that order. The last timing column sums these eight operations,
including checks and destruction. There is no native pipeline seek.
Encode includes planning and all wrappers. Decode includes authentication
where applicable. Both exclude subsequent comparison and result teardown.
The test key is synthetic, nonces come from the provider and AAD is empty.

## Reading the costs

All sizes are bytes. Inner is measured by the matching unwrapped encode,
including bases, checkpoints, signs, padding, dictionary references or
run counts. Stored is the final vector length including any Zstd frame.
The control column counts sizeof(PipelineBlock), sizeof(PipelineSpec)
and the active stage elements. The block variant reserves room for the
12-byte nonce and 16-byte tag even on plain rows. Slack counts unused
vector capacity. Retained sums stored, control and slack once. Inner is
transient when wrapped. This per-block model excludes caller key material,
shared limits, input, decoded output, allocator overhead, scratch and
provider state. It measures neither peak memory nor serialized file size.

Linux x86-64, GCC 14.2 Release, medians of three samples, nanoseconds.
Fixed order, no warmup or cache isolation. These observations include
host load and do not establish portable speed thresholds.

| Input / start / wrappers | Inner | Stored | Control | Slack | Retained | Encode | Decode | Eight lookups |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Constant / RLE / plain | 10 | 10 | 188 | 0 | 198 | 7344 | 4248 | 32020 |
| Runs / dictionary / plain | 1163 | 1163 | 188 | 0 | 1351 | 66244 | 10148 | 70772 |
| Scattered / dictionary / Zstd | 1155 | 597 | 192 | 625 | 1414 | 116307 | 22763 | 183321 |
| Increasing / delta + bitpack / Zstd + AES-GCM | 514 | 103 | 200 | 0 | 303 | 74017 | 433879 | 3344672 |
| Noise / frame + bitpack / plain | 8224 | 8224 | 192 | 0 | 8416 | 27702 | 70952 | 599086 |
| Constant / opaque / Zstd | 8216 | 25 | 192 | 8282 | 8499 | 19327 | 12192 | 84748 |

For example, compressing the constant opaque block left 8,282 bytes
unused in the output allocation. Ranking by stored length alone would
miss that cost.

## Verification at the revision above

The benchmark CTest passed in both Release builds. The
[CSV check](../benchmarks/check_pipeline.py) observed 300 successful
rows with both providers enabled and 75 successful plus 225 unavailable
with both disabled. Missing providers must return provider_unavailable
and leave all measurement fields blank. Seven invalid invocations were
rejected in each build. The driver also detects a changed last byte
and checks rejection at one byte below the required logical budget.
Strict GCC and Clang compilation passed with C++20, Wall, Wextra,
Wconversion and Werror.

Separate Release builds with OpenSSL, Zstd, Deflate and mmap together
enabled and disabled each passed 21 CTests and seven installed consumer
tests. Against ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
tools/run_vectors.py with provider verification passed 397 cases each
without skips, failures or errors. The lazy and mapped scripts recorded
19 lazy cases and 19 observations per mapped/buffered path per build
(with fallback when mmap is disabled). Large Blob runs at one and four
workers passed 35 cases each. These regression checks cover existing
behavior. The pipeline benchmark uses a local synthetic oracle.
WD-013 and ddm-spec FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
remain unchanged.
