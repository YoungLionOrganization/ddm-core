# DDM-03 · Bounded BlobDDM ranges on Linux

2026-12-25. Core started at c2500cb. CI runs
[51813042165](https://github.com/YoungLionOrganization/ddm-core/actions/runs/51813042165)
and [51813024873](https://github.com/YoungLionOrganization/ddm-conformance/actions/runs/51813024873)
passed before development. Spec uses local verification.
See the [1.1 behavior table](https://github.com/YoungLionOrganization/ddm-spec/blob/a8440b765fada0fb4377f14ec1df633e4f9e4cf06c713abbc0fb1563e80a793c/docs/BLOB-RANGES.md)
and [independent observations](https://github.com/YoungLionOrganization/ddm-conformance/blob/926483b0acad240049c2f6fad34ce8aecd10fbfb5d70e0bc6bde4b547fd7fe1b/docs/DDM-03.md).
The conformance pin preserves the historical 397-case grammar revision.
Delivery and CI identifiers are recorded in the goal reset commit bodies.

## Reader contract

Each immutable indexed reader builds checked logical prefixes incrementally
at open, one bounded descriptor read per chunk. The existing metadata lease,
field count and allocation limits bound growth. Binary search locates the
first touched extent, then traversal advances through just the intersecting
chunks. Opening still visits every descriptor. B-index uses the existing
LazyReader for repeated identical requests. No authenticated cache was enabled.
The POSIX replacement test in tests/revisions.cpp retains the original open
file while a new reader indexes the replacement. In-place changes remain
outside the immutable source contract.

ReadLimits::blob_workers defaults to one. Set it above one only with
thread-safe observers and a stable thread-safe key resolver. For each
stream_blob_range call, batches contain at most eight tasks, capped by
the requested worker count and blob_parallel_bytes (default 16 MiB).
The scheduler reserves room in its calculation for stored bytes, a second
copy during authentication and decoded bytes for compression. Allocation
leases follow results through the ordered drain. A smaller shared budget
reduces concurrency. Mapped, nested, forward-only and individually oversized
work runs serially under normal limits. Concurrent callers should share an
OperationContext for an aggregate limit. Per-call task caps do not limit
independent callers' thread counts.

The sink runs on the calling thread. Speculative tasks may consume work
before an earlier failure. Futures join before return. Cancellation is
cooperative between chunks and before emission. A codec already running
can finish. Discard a failed sink even if some bytes were accepted.
read_streamed_blob_range consumes one known-size document without seeking
or storing an index. It discards skipped bytes in 8 KiB blocks and checks
the final range after framing. A late error can follow a verified prefix.
Existing file staging tests cover publication collisions, corruption and
budget failure. No change to format IDs, publication policy or WD-029.

## Reproduce

Linux x86-64, AMD EPYC 7763, GCC 14.2 Release, OpenSSL, Zstd and DEFLATE.
From ddm-core with the pinned corpus checked out alongside, use a sparse
temporary volume with at least 512 MiB available in addition to the builds.
The baseline e089365 adds only the measurement harness to c2500cb.
The measured implementation is 6395e99346758c0630c41f4ceffe82b6c186e35e5159fc3b29922304106988ac.

```bash
set -eu
d=$(mktemp -d)
git archive e089365 | tar -x -C "$d"
for kind in baseline enabled disabled; do
  src=.
  flags=(-DDDM_WITH_ZSTD=ON -DDDM_WITH_OPENSSL=ON -DDDM_WITH_DEFLATE=ON)
  if [ "$kind" = baseline ]; then src="$d"; fi
  if [ "$kind" = disabled ]; then flags=(-DDDM_ENABLE_MMAP=OFF); fi
  cmake -S "$src" -B "$d/$kind" -DCMAKE_BUILD_TYPE=Release "${flags[@]}"
  cmake --build "$d/$kind" -j4 --target ddm-stress-blob
done
python3 -B tests/blob_scale.py ../ddm-conformance "$d"/{baseline,enabled,disabled}/ddm-stress-blob
```

The script removes the generated inputs and fault copy on exit. Build
directories remain for reuse. The original 22 GiB splice exercise still
uses its single-directory invocation. The smaller run uses the independent
seed 73 sparse oracle, LEN4 and 4097 chunks, including nonuniform edges
around 2^32 and the final byte at 2^32+36. Zstd and raw AES-GCM each
encode 128 copies of a 1 MiB block from mt19937(73) modulo 16 through a
forward-only writer. The test key is zero, identities and nonces are fresh.
Each stream checks all provider bytes or the sparse sentinels and count.

## Measurements

One process per row, identical files for all configurations. The first
three rows use the original library. Times include payload verification.
After open, read eight bytes at midpoint once and 50 more times, then
twice through LazyReader. Measure 100 eight-byte reads at mt19937_64(73)
positions modulo (size−7) with nearest-rank percentiles. Stream the full
logical range into the checking sink. Only full streams use workers.

```text
mode workers logical_B encoded_B disk_B open_ms open_calls cold_calls repeat_calls mean_repeat_us lazy_cold lazy_warm random_calls p50_us p95_us stream_calls MiB/s RSS_KiB context_peak_B
zstd 1 134217728 69606433 69607424 0.792972 516 1 50 2654.26 1 0 100 2587.64 7662.55 128 373.701 6500 1062960
auth 1 134217728 134222767 134225920 0.747578 518 3 150 3399.89 3 3 300 3424.01 3655.8 384 279.985 8132 1062731
raw 1 4294967333 4295020619 16846848 44.7781 16392 1 50 2748.06 1 0 100 2894.76 3105.75 4097 270.95 6208 1837100
zstd 1 134217728 69606433 69611520 1.37745 132 1 50 2936.36 1 0 100 2640.84 3303.56 128 375.945 6620 1606795
auth 1 134217728 134222767 134230016 1.10428 134 3 150 3676.59 3 3 300 3540.22 4211.38 384 275.405 8136 2111363
raw 1 4294967333 4295020619 16904192 51.8547 4101 1 50 2975.42 1 0 100 4632.28 5765.27 4097 185.366 6196 1837156
zstd 4 134217728 69606433 69611520 1.98417 132 1 50 2666.65 1 0 100 2815.25 4125.36 128 638.86 12732 6383852
auth 4 134217728 134222767 134230016 2.62614 134 3 150 4171.25 3 3 300 3853.75 5518.78 384 558.913 14508 8402811
raw 4 4294967333 4295020619 16904192 22.5921 4101 1 50 2959.6 1 0 100 2894.1 3488.17 4097 831.55 10324 4982876
```

The rows above were launched from the shell. Linux getrusage peak RSS
includes allocator, process and provider overhead. Running from Python
can also set a higher inherited RSS floor. The separate 32 MiB context
cap covers charged live allocations, including index and chunk storage.
The old counters released temporary leases before draining, undercounting
overlapping transform buffers. Neither counter estimates thread stacks or
provider internals separately. Disk bytes use st_blocks and can change
slightly after delayed allocation. Read counts measure trace_read calls,
including nonce and tag reads, independent of OS cache state.

Open calls fell from 16392 to 4101. Ordinary repeated reads still pay for
whole-chunk integrity. Lazy hits avoid raw and Zstd reads. All authenticated
requests recheck the key and payload. Four workers improved full streams
in this sample at higher RSS. Serial raw throughput dropped from 271 to
185 MiB/s and random latency increased. Shared machine load and cache
state were uncontrolled, including concurrent compilation during this
sample. A separate automated run before the final lease cleanup measured
254/334/959 MiB/s for raw baseline/serial/four workers. The serial path now
accounts work, output and longer-lived leases. These runs cannot isolate
the cause or support a serial speedup claim. Concurrency remains opt-in.

## Verification

Both installed Linux configurations passed 13 CTests and B-cross through
the four B-large probes (35 cases per worker count). The local enabled
build lacked LZ4. CI adds it and separately runs portable cases and the
397 baseline, lazy and mapped suites. B-order stalls the first payload
until the second completes. A changed B-cross byte failed the independent
comparison. See tests/blob_stream.cpp for index growth denial, cleanup,
serial fallback, forced order, cancellation and authenticated codec checks.

The separate 128 MiB runs passed both indexed and forward APIs, disabled
provider rejection before output and one-byte truncation at the first
missing encoded byte after 127 MiB. Flipping the tag on zero-based chunk
64 caused integrity_failure at 86 + 64 × (1048576 + 39) with exactly
64 MiB accepted for both worker settings and forward reads.
