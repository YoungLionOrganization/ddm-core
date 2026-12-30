# Bit packing and integer frames (DDM-47, 5.1.9.6)

[The driver](../benchmarks/bits.cpp) uses the binary API and
[integer frames](INTEGER-FRAMES.md) at
`6e954a7d8412bc1f751b5287cf082092bf850ca3f35399b8ac173b299d090196`.
It compares in-memory representations. PackedDDM mode 8 retains its
existing UINT width range of 1–64 bits.

## Reproduce on one ABI

Use C++20, CMake, Python 3, OpenSSL and Zstd.

~~~sh
set -e
for p in ON OFF; do
  d="build-bits-$p"
  cmake -S . -B "$d" -DCMAKE_BUILD_TYPE=Release -DDDM_BUILD_TESTS=ON \
    -DDDM_BUILD_BENCHMARKS=ON -DDDM_WITH_OPENSSL="$p" -DDDM_WITH_ZSTD="$p"
  cmake --build "$d" --target ddm-bench-bits
  ctest --test-dir "$d" -R bits-benchmark --output-on-failure --no-tests=error
  "$d/ddm-bench-bits" 3 > "bits-$p.csv"
done
python3 benchmarks/check_bits.py build-bits-ON/ddm-bench-bits build-bits-OFF/ddm-bench-bits
~~~

Each of 1–20 repetitions emits 144 rows. The 67 slots have 1, 7, 8,
9, 63, 64, 65, 129 or 136 input bits. Round up to whole little-endian
bytes and clear excess high bits. For zero-based ordinal i and byte j,
constant uses 85 throughout. Cluster replaces the low byte with 80
plus i modulo 13. Extremes alternate zero and all ones. Noise uses
(73i + 47j + ij) modulo 256.

Direct packs at the input bit width. Both frames use the same slots
and subtract the numeric minimum before packing. Signed order reads
the sign from the physical slot's top bit, so partially filled slots
remain nonnegative. Masked uses the direct width but changes the data.
Residues 0, 1 and 2 modulo seven mean missing, explicit NULL and
present zero, respectively. The two masks each occupy nine bytes.
Missing and NULL have zero filler and must leave read output intact.

The logical column measures dense input slot bytes. Retained sums the
packed region, exact base, mask bytes and one native control object
(PackedUIntShape, OptionalUIntView or FrameShape). Caller allocations,
owner bookkeeping, spare capacity, input and output are excluded. There
is no separate index. Four final hex fields expose base, presence,
validity and packed bytes. Absent regions give empty fields.

Plan measures size calculation or frame planning. Frame packing repeats
planning. Mask generation is outside timing. Only masked rows time
opening and validating the view, with zero in that column elsewhere.
Sequential and permuted traversals each time 67 indexed reads with
comparisons, including sentinel resets for masked reads. The permutation
visits 29i modulo 67. Short-output checks and invalid high padding tests
on partial bytes are untimed.

## Observations

Linux x86-64 GCC 14.2 Release with providers enabled. Steady-clock
nanoseconds are medians of three fixed-order runs without warmup or
cache isolation. These 136-bit rows have 1,139 input bytes each.

| Input | Mode | Packed bits per value | Packed bytes | Retained | Plan | Pack | Open | Sequential | Permuted |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Cluster | Direct | 136 | 1139 | 1155 | 30 | 70 | 0 | 3787 | 3868 |
| Cluster | Masked | 136 | 1139 | 1221 | 30 | 320 | 592 | 3486 | 3657 |
| Cluster | Unsigned frame | 4 | 34 | 91 | 1332 | 2404 | 0 | 5200 | 5119 |
| Cluster | Signed frame | 4 | 34 | 91 | 1493 | 2315 | 0 | 5571 | 5531 |
| Extremes | Unsigned frame | 136 | 1139 | 1196 | 751 | 3847 | 0 | 10189 | 10189 |
| Extremes | Signed frame | 1 | 9 | 66 | 982 | 1463 | 0 | 5571 | 5521 |

The cluster spans only twelve units. Its 34 residual bytes need a
17-byte base and 40-byte control. At full width the all-ones slot
means −1 in signed order and the maximum in unsigned order. The
logical type determines interpretation. These measurements impose
no speed threshold or default policy.

## Verification

Both smoke CTests passed. The [Python check](../benchmarks/check_bits.py)
reconstructed all four regions with arbitrary precision integers.
All 432 rows matched across builds excluding timing. Seven invalid
calls failed per build. GCC and Clang compiled the driver with C++20,
Wall, Wextra, Wconversion and Werror.

Release builds with OpenSSL, Zstd, Deflate and mmap together enabled
and disabled each passed 21 CTests and seven installed consumer tests.
With ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
tools/run_vectors.py with provider verification passed 397 cases per
build without skips. Each build covered 19 lazy cases, 19 observations
each for mapped and buffered paths (fallback when disabled), and 35
large Blob cases each at one and four workers. Those regression checks
are separate from the synthetic oracle. WD-013 and ddm-spec
FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
remain unchanged.
