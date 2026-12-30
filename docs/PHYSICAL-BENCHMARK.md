# Physical layout access (DDM-49, 5.1.9.8)

[The driver](../benchmarks/physical.cpp) exercises the three
[physical descriptors](PHYSICAL-LAYOUTS.md) at
`bc0b0dd5e433aad8b3c517eb4e2f8f93a1db2b82f1e4228c78d08b51f752381e`.
These operations locate ranges in caller-owned memory. They neither
encode files nor choose logical defaults for gaps.

## Inputs and costs

For each of 1–20 repetitions, ddm-bench-physical emits 36 rows.
There are 11 rows of 13 logical cells each, with widths 1, 4 and
17 bytes. For source byte j, use (73j + floor(j / width)) modulo
256. The payload builder copies from this source independently of
the lookup API. The following patterns use zero-based ordinals i.

| Pattern | SMALL_INLINE length | Sparse stored ordinals | Tile rows × columns |
| --- | --- | --- | --- |
| 0 | 0 | None | 1 × 1 |
| 1 | width | Multiples of 17 | 3 × 5 |
| 2 | i modulo (width + 1) | Even-numbered rows | 6 × 2 |
| 3 | 0 for even i, width otherwise | All | 32 × 32 |

Inline slots reserve full width. Unused bytes are filled with 255
by this driver. Sparse entries are compact and in ascending order.
Tiles follow row-major order both across and within tiles, clipping
at both edges. There are no stored cells outside the rectangle.

Logical bytes sum occupied inline lengths or the full dense extent
for sparse and tiled layouts. Payload includes inline slack. Native
context counts one size_t per inline length or stored sparse ordinal.
Tiling needs no array. Retained adds payload, context and one
PhysicalDescriptor. It excludes spare capacity, allocator overhead,
owners, source, oracle, result stream and transient API copies.
Limits are 143 slots, 4,096 logical bytes, 8,192 stored bytes and
zero scratch. The descriptor is outside the API storage budget.

Measure times one measure_physical call. Both traversals time 143
locate_physical calls with range and source-byte comparisons. The
second visits 29i modulo 143, a permutation. Each call validates the
whole descriptor. Inline and sparse checks scan their context arrays
on each lookup, even though sparse selection uses binary search.
Tile checks and addressing take constant work per lookup. Payload
construction and CSV output are untimed. The ranges column lists
stored flag, byte offset and length separated by colons in ordinal
order. A stored empty slot has flag one. A gap has flag zero.

## Observations

Linux x86-64 GCC 14.2 Release, OpenSSL and Zstd enabled. These are
medians of three fixed-order runs in steady-clock nanoseconds with
no cache isolation or warmup. Width is four bytes. The descriptor
occupies 56 bytes and size_t occupies eight.

| Family / pattern | Logical | Payload | Context | Retained | Measure | Sequential | Permuted |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Inline 0 | 0 | 572 | 1144 | 1772 | 160 | 15750 | 15699 |
| Inline 2 | 283 | 572 | 1144 | 1772 | 140 | 17142 | 16971 |
| Sparse 0 | 572 | 0 | 0 | 56 | 60 | 3657 | 3617 |
| Sparse 1 | 572 | 36 | 72 | 164 | 70 | 4418 | 4368 |
| Sparse 2 | 572 | 312 | 624 | 992 | 130 | 12574 | 13775 |
| Sparse 3 | 572 | 572 | 1144 | 1772 | 120 | 19536 | 21229 |
| Tiled 1 | 572 | 572 | 0 | 628 | 50 | 4569 | 4418 |
| Tiled 3 | 572 | 572 | 0 | 628 | 50 | 4579 | 4418 |

In sparse pattern 2, 78 stored cells consume 312 payload bytes.
Their ordinals alone take 624 bytes, exceeding the dense payload.
The layouts have different semantics. No default or speed threshold
follows from the measurements.

## Verification

Run the [combined check](../benchmarks/README.md#shared-encoding-coverage)
or invoke the driver with argument 3 and pass the two executable paths
to benchmarks/check_physical.py (enabled first). The Python oracle
sorts cells by tile coordinates with stable within-tile order, derives
sparse ranks from stored ordinals and computes inline prefixes. Both
builds matched on all 108 rows excluding timing, including 15,444
ranges per build. Each rejected seven invalid invocations. Driver
controls reject excess inline lengths, duplicate ordinals, zero tile
height, count and nonzero storage budget shortfalls, wrong extents
and past-end ordinals. Strict GCC and Clang compilation passed with
C++20, Wall, Wextra, Wconversion and Werror.

Separate Release runs with OpenSSL, Zstd, Deflate and mmap together
enabled and disabled each passed 21 CTests and seven installed consumer
tests. With ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
tools/run_vectors.py with provider verification passed 397 cases per
build without skips. Each build covered 19 lazy cases, 19 observations
each for mapped and buffered paths (fallback when disabled), and 35
large Blob cases each at one and four workers. These regression checks
are separate from the synthetic layout oracle. WD-013 and ddm-spec
FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
remain unchanged.

## Combined 5.1.9 verification

At `3057de5e33cb16c46ff40d90f7efbcb3359d55608724cfb1309823a2ad5686f4`,
running python3 benchmarks/check_encodings.py /tmp/check49 repeated
the clean-build result. All eight smoke tests passed in each tree.
The seven non-pipeline checkers matched 1,836 rows per build across
configurations. The pipeline checker verified 300 available rows
with both providers and 75 available plus 225 unavailable without
them. That gives 2,136 checked rows and 56 rejected CLI calls per
build. Unavailable combinations contribute no performance samples.
The [coverage table](../benchmarks/README.md#shared-encoding-coverage)
links the generators, operations and individual measurement boundaries.
