# DDM Core benchmarks

Build and run the benchmark from the repository root. No external benchmark
framework or input files are needed. Turn on the optional providers to measure
Zstd compression and SHA-256-verified delta chains.

```sh
cmake -S . -B build-bench -DCMAKE_BUILD_TYPE=Release -DDDM_BUILD_BENCHMARKS=ON
cmake --build build-bench --target ddm-bench
./build-bench/ddm-bench 3 all
```

The same executable can be built directly with GCC or Clang on a POSIX system.

```sh
c++ -std=c++20 -O2 -Iinclude benchmarks/bench.cpp src/*.cpp -o /tmp/ddm-bench
/tmp/ddm-bench 3 all
```

Acceptable suites are `all`, `uint`, `layouts`, `lazy`, `lists`, `records`, `strings`, `blob`, and
`snapshots`. The default is three measured samples per operation and one
discarded warmup. The runner accepts 1 to 100 samples. It puts file-backed
fixtures in a unique directory under the system temporary directory and removes
them at exit. Choose a different temporary filesystem through the platform's
temporary-directory setting when testing storage behavior.

For a published result, include the Git revision, CPU model, compiler and
linker flags, provider versions, operating system, architecture, and exact
command. The runner prints the compiler and provider availability. It also
prints the operating system and architecture where the platform exposes them
through `uname`. The environment variables `DDM_BENCH_CPU` and
`DDM_BENCH_BUILD_FLAGS` copy the supplied machine and build metadata into the
output. With CMake, a build with `--verbose` gives the compile and link commands.

## Datasets and operations

| Suite | Deterministic data | Measured operations |
| --- | --- | --- |
| `layouts` | 1,024 UINTs in runs of 16 or with a 61-bit outlier every 97 values. | Compare four forced Packed layouts for encoding, sequential reads, 128 random probes and a one-item rewrite. |
| `lazy` | 1,024 fixed-seed three-byte UINT values. | Run the same sequential scan directly, cold, warm, with prefetch and with eviction over buffered and mapped files. |
| `lists` | 2,048 Standard mode 1 strings cycling through lengths 0–3. | Open with and without 32-item checkpoints, read every ordinal in a fixed permutation and visit the list once. |
| `uint` | 1,000,000 UINT values with three-byte logical representations. A fixed-seed generator also selects 4,096 indices. | PackedDDM layout selection and encoding, sequential materialization from memory and a true mapping, random lookup from memory, file I/O and a true mapping. |
| `records` | 512 records with a three-byte UINT, a signed 16-byte INT and a three-byte string. A nullable version replaces half the strings with NULL. A second fixture wraps two levels of nested records in 64 ContainerDDM sections. | Same fixed records encoded, validated and decoded under StandardDDM, SchemaDDM and PackedDDM. SchemaDDM presence layout, ContainerDDM encode and validate, and nested lookup with and without a container. |
| `strings` | A 4 MiB string, 16,384 strings drawn from four 128-byte values, and a variant with every eighth item replaced by NULL. | StandardDDM encode and decode, StandardDDM to PackedDDM dictionary conversion, dictionary reads and StandardDDM offset-based nullable reads and writes. |
| `blob` | 32 MiB split into 128 chunks. Each chunk combines repeatable bytes and fixed-seed pseudorandom bytes. | Raw and Zstd BlobDDM encoding, sequential 64 KiB file reads, and cross-chunk range reads. |
| `snapshots` | A StandardDDM document with a 1 MiB value and four persisted deltas. Each delta changes the last payload byte and carries the digests of its base and target. | Validation and publication at a fresh path, and a four-step DeltaDDM chain where each step consumes the published output of its predecessor. |

The generic sequence and record writers retain their normal verification
costs. Materialized reads include result allocation, value access and fixture
checks. `validate_all()` timings describe validation where listed. File and
mapped timings use warmed fixtures. Mapping fallback is reported as a skip for
mapped timings. Snapshot timings include the file-size check and removal.
Delta timings include parsing each delta, verifying and publishing a new
snapshot, reading back and checking its bytes, and removing it. The operating
system, filesystem, available providers, and concurrent host activity can all
affect the results.

Output records have these meanings.

- `time` reports median and minimum wall-clock sample duration, median time
  divided by the number of operations, and logical MiB per second. A record
  decode counts one record per operation. A blob stream counts the requested
  bytes, including when the reader verifies complete chunks to supply a range.
  Encode samples count one complete document. The checksum column identifies
  the values processed or the stable result size.
- `size` shows the whole encoded file, physical header, and layout framing
  where known. Framing includes metadata outside the bootstrap header such as
  directory entries, chunk descriptors, dictionaries' index arrays or record
  presence bitmaps. The last column is logical bytes divided by file bytes.
  For the container, logical bytes are the sum of the encoded child sizes.
  For the UINT tests, they are the size of the three-byte representations.
- `skip` names unavailable optional capabilities.
- `process_peak_rss_bytes` is the process high-water mark on Linux and macOS.
  It includes generated input, output buffers, and fixture setup. Run a suite
  by itself for its process-level peak. The BlobDDM range scan holds one returned
  range per iteration; its process high-water mark also includes its in-process
  fixture generation. Allocation counts and isolated streaming RSS require an
  allocator or process profiler. No cross-format comparison is included.

## Example results

One run used GCC 14.2.0 on an AMD EPYC 9V74 host under Linux 6.18.64
(x86_64), with Zstd 1.5.7 and OpenSSL 3.5.7. The flags were
`-std=c++20 -O2 -Wall -Wextra -Wconversion -DDDM_WITH_ZSTD -DDDM_WITH_OPENSSL`
with `-lzstd -lcrypto`. These are medians from `ddm-bench 3 all`.

| Operation | Median | Encoded file size |
| --- | ---: | ---: |
| Pack 1,000,000 UINTs | 19.299 ms | 2,500,025 bytes |
| Read 1,000,000 UINTs sequentially from memory | 74.056 ms | 2,500,025 bytes |
| Read 4,096 random UINTs from memory | 88.644 ns per lookup | 2,500,025 bytes |
| Read 4,096 random UINTs through file I/O | 710.823 ns per lookup | 2,500,025 bytes |
| Read 4,096 random UINTs through a mapping | 83.136 ns per lookup | 2,500,025 bytes |
| Convert fixed strings to a packed dictionary | 3.130 ms | 16,928 bytes |
| Read 32 MiB from the raw blob in 64 KiB ranges | 1,294.175 ms | 33,556,121 bytes |
| Read 32 MiB from the Zstd blob in 64 KiB ranges | 331.140 ms | 8,427,953 bytes |
| Publish a 1 MiB snapshot | 0.213 ms | 1,048,611 bytes |
| Apply the four-step delta chain | 7.360 ms | 106 bytes per delta |

The run reported a process peak RSS of 143,867,904 bytes.

### Packed layout rankings (8.1.8.3)

Run `ddm-bench 3 layouts` for a short comparison. For each dataset and
workload, the four `rank` rows appear in ascending median elapsed time,
using peak allocation as the tie breaker. The last two columns show the
maximum allocation tracked by a single Core operation context and the
original file size in bytes. This peak excludes caller-owned vectors and
untracked allocations. It is distinct from process RSS.

Each sample uses a new context. Read samples include opening from memory.
Sequential reads materialize all items. Random reads use the same
permutation prefix in each layout. The rewrite sample materializes the
list, flips the low bit of the middle value, re-encodes the whole list,
then reopens it and checks the changed item. Encoding verifies the
output against a warm-up encoding. These measurements include the checks
and do not model in-place updates. Compare results on the intended host
and build before choosing a layout.


## Lazy cache measurements

Run `ddm-bench 5 lazy` to compare direct reads with an LRU cache.
Cold samples construct a fresh cache. Warm samples start with every
entry resident. The cold prefetch sample enables one-item lookahead.
The eviction sample reduces the cache budget from 1 MiB to 4 KiB.
These labels describe the DDM cache only. The OS page cache is shared
across scans. A mapping fallback produces a skip record.

Each `time` row includes validation of the decoded values. The associated
`cache` row reports the last scan's requested hits and misses, evictions,
speculative insertions, final entry count, retained charge and configured
budget. Retained charge includes metadata and differs from process RSS.
Compare elapsed times on the same machine. A speculative insertion can
save a demand miss while still adding work to the measured scan.

## Ordered encoding pipelines

Build the optional target `ddm-bench-pipeline` and run it with a repetition
count from 1 to 20. See [5.1.9.1](../docs/PIPELINE-BENCHMARK.md) for the
CSV columns, provider matrix, checks and sample results.

## Capacity tables

Run `ddm-bench-capacity` with a repetition count from 1 to 20. See
[5.1.9.2](../docs/CAPACITY-BENCHMARK.md) for placement, access and
relocation costs and the two-build CSV check.

## Prefix and front coding

Run `ddm-bench-prefix` with a repetition count from 1 to 20. See
[5.1.9.3](../docs/PREFIX-BENCHMARK.md) for restart costs, storage
accounting and the two-build CSV check.

## VARINT and ZigZag

Run `ddm-bench-varint` with a repetition count from 1 to 20. See
[5.1.9.4](../docs/VARINT-BENCHMARK.md) for offset policies, measurement
boundaries and the two-build CSV check.

## Integer differences

Run `ddm-bench-deltas` with a repetition count from 1 to 20. See
[5.1.9.5](../docs/DELTA-BENCHMARK.md) for restart costs, timing
boundaries and independent verification of all three byte streams.

## Bit packing and frames

Run `ddm-bench-bits` with a repetition count from 1 to 20. See
[5.1.9.6](../docs/BITS-BENCHMARK.md) for the slot and mask generators,
retained costs and independent verification of encoded bytes.

## Serialized sequences

Run `ddm-bench-sequences` with a repetition count from 1 to 20. See
[5.1.9.7](../docs/SEQUENCE-BENCHMARK.md) for file costs, input generation
and independent reconstruction of the Standard and Packed documents.

## Shared encoding coverage

From the root, with Python 3.8+, a single-configuration CMake generator,
C++20, OpenSSL and Zstd development packages, run the 5.1.9 checks:

~~~sh
python3 benchmarks/check_encodings.py build-encoding-checks
~~~

Use a dedicated build root. The script configures ON and OFF subtrees
for Release with OpenSSL and Zstd switched together. It builds the eight
drivers, runs their smoke tests and invokes each checker for three
repetitions and seven malformed calls per executable. A failure stops
the run. Individual drivers take a repetition count from 1 to 20 and
emit CSV. The checkers never gate on speed.

| ID | Driver suffix | Exercised operations | Rows per repetition |
| --- | --- | --- | ---: |
| [5.1.9.1](../docs/PIPELINE-BENCHMARK.md) | pipeline | Encode and decode all five starts with optional Zstd and AES-GCM, whole-block probes | 100 |
| [5.1.9.2](../docs/CAPACITY-BENCHMARK.md) | capacity | Plan, pack, validate, read and relocate fixed, whole and chunked values | 25 |
| [5.1.9.3](../docs/PREFIX-BENCHMARK.md) | prefix | Plan, pack, validate and get anchor and previous prefix values | 40 |
| [5.1.9.4](../docs/VARINT-BENCHMARK.md) | varint | Plan, pack, validate and decode unsigned and ZigZag streams, caller-side indexing | 72 |
| [5.1.9.5](../docs/DELTA-BENCHMARK.md) | deltas | Plan, pack and get first and second differences | 240 |
| [5.1.9.6](../docs/BITS-BENCHMARK.md) | bits | Size, pack and get direct and masked UINTs and both frame orders | 144 |
| [5.1.9.7](../docs/SEQUENCE-BENCHMARK.md) | sequences | Write, open, validate, list and get all eleven supported Standard and Packed layout combinations | 55 |
| [5.1.9.8](../docs/PHYSICAL-BENCHMARK.md) | physical | Measure and locate inline, sparse and tiled ranges | 36 |

This inventory covers the eight EncodingKind alternatives exposed by
supports_encoding in src/binary.cpp and the implemented shared layouts
and pipelines at this revision. The 712 rows include unavailable
provider combinations. Only the pipeline checker expects those rows,
with explicit errors and blank metrics. Other checkers compare all
deterministic columns across builds. File sizes and native retained
memory have separate definitions in the linked records. The scope
excludes future codecs, profile-specific extensions and unresolved
decisions under 5.1.3, 5.1.4 and 5.1.5.2. Extend the inventory when
another shared encoding becomes executable.
