# DDM-55 · Storage integration (5.2.2.4)

## Selected memory and lazy access

Include ddm/storage.hpp and call DocumentReader::open_source on a
[MemorySource](MEMORY-SOURCE.md) or a nested section. Only the selected
range is parsed. Its first byte is document offset zero regardless of
the window's absolute origin. The reader shares the existing immutable
owner. The retained lease accounts for the selected length, so a small
section may still keep a much larger caller allocation alive. Bound
the parent allocation separately. Keep every alias immutable.

src/document.cpp uses the same retained open path for shared vectors
and bounded sources. ByteView still pins the reader state. LazyReader
uses its existing reader and cache, including normal validation and
accounting. [FileSource](FILE-SOURCE.md) and mapped readers continue
to share detail::WindowSource with direct leases and buffered fallback.
Regular file reader opens retain their existing iostream path.

## Blob output inside a larger stream

Include ddm/blob_stream.hpp and ddm/storage.hpp. Pass a StreamSource,
a StreamSink, logical byte count and positive chunk size to
write_blob_stream. Both adapters must share one OperationContext or
both omit it. Use independent buffers. The optional compress flag
selects Zstd as on the iostream entry point.

```cpp
#include <ddm/blob_stream.hpp>
#include <ddm/storage.hpp>

std::optional<ddm::DocumentError> write_record(std::streambuf& in, std::streambuf& out) {
    auto budget = std::make_shared<ddm::OperationContext>();
    ddm::StreamSource source(in, {false, 18, budget});
    ddm::StreamSink sink(out, {false, 51, budget});
    return ddm::write_blob_stream(source, sink, 18, 9);
}
```

This overload consumes exactly one logical record on success. It never
peeks for EOF. The legacy overloads still require EOF. Both paths share
the prefix, codec, checksum and chunk implementation in src/blob_stream.cpp.
The [adapters](STREAM-ADAPTERS.md) charge their own transfers once.
Allocation and work use the same context. Cursor failures carry absolute
IO offsets. Format and planning errors remain document-relative.
Discard partial output on any error. The caller controls flush and close.

## Delta staging and transforms

src/storage.cpp uses bounded input for the base and a forward sink
limited to the declared target length. Seek checks apply to removed
extents. Base and staged verification feed Sha256Hasher through bounded
StreamSource reads. Both passes and unchanged runs reuse one 64 KiB
array. The surrounding transaction already charges base input,
temporary storage and digest work. Its internal cursors omit a second
budget and the transaction checks cancellation between blocks. The
standalone sha256_stream API remains unchanged. Target size, digest,
document validation and atomic publication remain separate checks.

## Evidence

The tested core revision is
`db0f0562674c7b2f16977bc860954170ba7f639b4ef9cbec567a81f0d6ddaafb`.
tests/storage_integration.cpp uses the 51 stored bytes from the first
ddm-conformance fixtures/blob-chunks.md vector at
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.
The nested reader rejects a one-byte truncation. A direct view points
at the original allocation plus two bytes and survives reader destruction.
The lazy range at logical offset seven is 8912. A 50-byte retained limit
fails. The stream writer consumes 18 bytes, leaves the following marker,
produces the exact 51 bytes and charges 18 input and 51 output bytes.
Short input, bounded output, mismatched contexts and cancellation fail.
The Blob grammar in ddm-spec FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
is unchanged.

On Linux x86-64 the enabled and disabled Release builds (OpenSSL,
Deflate, Zstd and mapping together) each passed 27 CTests and 13
installed client tests including storage-integration and
installed_storage_integration. tests/document.cpp exercises staged
Delta publication and rejection of a wrong digest without replacing
the target. The transform and legacy Blob suites passed. The OpenSSL
ASan/UBSan build passed document, storage-integration and blob_stream.
GCC 14 and Clang 19 accepted the changed implementation units and
integration test under C++20 with -Wall -Wextra -Wconversion -Werror.
The example compiled.

At the conformance revision above, tools/run_vectors.py
--verify-providers passed 397 cases per build with zero skips.
Each build also passed 19 lazy cases, 19 mapped and 19 buffered
observations (fallback when disabled), and 35 large Blob cases each
at one and four workers. This regression evidence complements the
native client and does not extend wire coverage.

## Before and after

Build benchmarks/bench.cpp with GCC 14.2, -std=c++20 -O3 -DNDEBUG,
the enabled Release static library and -lzstd -lcrypto -lz -pthread.
Compare 426b125 with db0f056 on Linux x86-64. Run ddm-bench 5 SUITE
for lazy, uint, blob and snapshots, one warmup per operation. To check
the impact of scheduling, repeat with taskset -c 0 ddm-bench 11 SUITE,
running the new binary first within each suite. Times are wall-clock
medians in milliseconds. These suites exercise existing paths including
the migrated Delta transaction. The memory section and bounded Blob
overloads have functional coverage separately.

| Dataset | Operation | Before 5 | After 5 | Before 11 | After 11 |
| --- | --- | ---: | ---: | ---: | ---: |
| lazy_file | direct | 0.617 | 0.577 | 0.677 | 0.670 |
| lazy_file | cold | 0.914 | 0.935 | 1.207 | 1.093 |
| lazy_file | warm | 0.085 | 0.084 | 0.079 | 0.079 |
| lazy_file | cold_prefetch | 0.977 | 1.130 | 1.113 | 1.182 |
| lazy_file | evict | 0.887 | 0.900 | 1.329 | 1.552 |
| lazy_mapped | direct | 0.096 | 0.094 | 0.094 | 0.126 |
| lazy_mapped | cold | 0.315 | 0.396 | 0.358 | 0.322 |
| lazy_mapped | warm | 0.081 | 0.089 | 0.083 | 0.080 |
| lazy_mapped | cold_prefetch | 0.407 | 0.475 | 0.505 | 0.473 |
| lazy_mapped | evict | 0.274 | 0.273 | 0.377 | 0.348 |
| million_uint | packed_uint_plan_and_encode | 20.170 | 15.994 | 16.023 | 16.415 |
| million_uint | decode_sequential_memory | 89.265 | 96.506 | 86.006 | 94.413 |
| million_uint | decode_random_memory | 0.735 | 0.566 | 0.538 | 0.518 |
| million_uint | decode_random_file | 4.207 | 4.110 | 3.640 | 4.000 |
| million_uint | decode_random_mapped | 20.145 | 23.809 | 20.448 | 19.756 |
| million_uint | decode_sequential_mapped | 103.294 | 108.569 | 98.465 | 100.627 |
| blob_32mib | blob_raw_encode | 195.307 | 211.950 | 196.853 | 205.066 |
| blob_32mib | blob_raw_file_range_scan | 408.759 | 446.226 | 398.185 | 418.602 |
| blob_32mib | blob_raw_cross_chunk_ranges | 51.598 | 45.890 | 47.249 | 54.238 |
| blob_32mib | blob_zstd_encode | 63.297 | 65.491 | 66.278 | 63.517 |
| blob_32mib | blob_zstd_file_range_scan | 120.317 | 121.439 | 122.561 | 125.717 |
| blob_32mib | blob_zstd_cross_chunk_ranges | 15.518 | 13.882 | 14.415 | 14.270 |
| snapshot_1mib | publish_snapshot | 1.671 | 1.702 | 1.700 | 1.479 |
| snapshot_1mib | apply_delta_chain | 16.444 | 17.624 | 18.454 | 18.786 |

All 24 checksums matched between revisions in each comparison. The
large cold mapped and random mapped differences changed direction on
repeat. To investigate the sequential memory difference, three more
paired runs of lazy and uint used seven iterations pinned to CPU 0
with reversed order on the middle pair. Median of medians for sequential
memory was 91.321 versus 90.949 ms, and direct lazy mapped was 0.095
versus 0.096 ms. Direct lazy file was 0.564 versus 0.642 ms in these
pairs, slower despite the opposite direction in both earlier comparisons.
That file path still uses the same checked file reads. The Delta chain
was slower by 1.180 and 0.332 ms across the two main comparisons. Its
new bounded transfers add position checks and digest checkpoints.
These wall times include filesystem variability and do not isolate
individual costs. No speedup or timing equivalence is claimed.

The four children of 5.2.2 now cover retained memory windows, file
and mapping fallback, sequential and seekable transfers and the
integration paths above. This closes the capability and ownership
contract. It does not require every backend to support mutation.
