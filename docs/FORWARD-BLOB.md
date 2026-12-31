# DDM-64 · Forward-only Blob transfers (5.2.6)

Use `write_blob_stream_exact` in `ddm/blob_stream.hpp` for a mode 10
record of known logical size. Use `DocumentReader::read_streamed_blob_range`
when the transport supplies the encoded size. Neither direction needs a
seekable file or a temporary spool. Leave the next record on the pipe.
The older iostream writer expects EOF after the logical payload.

## Example with two Linux pipes

Build this client against ddm-core with OpenSSL enabled. The example
knows the raw record size from the independent two-chunk fixture.
For variable compressed sizes, pass the encoded extent through the
surrounding transport. A receiver that needs the count before reading
can deadlock if the writer must finish a large pipe write first.

```cpp
#include <ddm/blob_stream.hpp>
#include <ddm/storage.hpp>
#include <iostream>

int main(int argc, char**) {
    if (argc == 1) {
        ddm::StreamSource source(*std::cin.rdbuf());
        ddm::StreamSink sink(*std::cout.rdbuf());
        auto result = ddm::write_blob_stream_exact(
            source, sink, 18, 9, ddm::CompressionCodec::none, true);
        const auto* report = std::get_if<ddm::BlobStreamReport>(&result);
        if (!report || !report->logical_sha256 || report->encoded_bytes != 51 ||
            report->logical_bytes != 18) return 1;
    } else {
        if (ddm::DocumentReader::read_streamed_blob_range(
                std::cin, 51, 7, 4, std::cout)) return 1;
    }
    return std::cout.flush() ? 0 : 1;
}
```

```sh
set -o pipefail
printf 123456789123456789 | ./pipe64 | tee encoded.ddm | ./pipe64 read
sha256sum encoded.ddm
```

## Limits and failure handling

- Borrow distinct binary buffers at their current positions. Give the
  cursors one shared OperationContext or leave both unset. Extents are
  absolute exclusive bounds. Successful counts are relative to entry.
  Each cursor charges its own transfers. Failed requests can consume
  budget beyond the confirmed prefix. Check cursor positions for
  progress. A throwing stream buffer may have unreported side effects.
- Pick a positive chunk size. The writer retains at most one logical
  chunk and one optional compressed frame plus headers and provider
  state. The chunk size can equal the entire input. Limit it explicitly.
  The context accounts for the frame capacity after compression and
  does not bound provider-internal allocations. Hashing charges one
  extra work unit per logical byte, independent of compression work.
- Optional OpenSSL SHA-256 covers logical bytes in order, including
  the empty message for an empty Blob. The report never enters the
  file. Each stored chunk has its own CRC32C. Neither value authenticates
  the sender. WD-029 and authenticated mode 13 remain unchanged.
- Raw, Zstd, LZ4 frame and zlib DEFLATE use existing codec assignments.
  A missing compressor for nonempty input or missing requested hash
  provider fails before the prefix. Empty records need no compressor.
  A later failure returns only a DocumentError. Discard partial output.
  Callers own flush, close and publication.
- The reader checks framing across the record and verifies selected
  chunks before emitting their slices. A range read can skip corrupt
  unselected payloads. A later failure can leave a verified prefix.
  Request the entire logical range for complete payload verification.

## Evidence

Core `913186d47965cc4d93517775e16028cf85ada66e628d339b8a49cdc6aaceefa2`
uses the existing writer in src/blob_stream.cpp, cursor transfers in
src/stream_adapter.cpp and forward reader in src/document.cpp.
See ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`,
FORMAT-1.1.md, Chunked BlobDDM, and ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
fixtures/blob-chunks.md block 1 and BLOB-VISIT-LATE.

On Linux x86-64 the example printed 8912. The 51 encoded bytes matched
the fixture SHA-256
`bafc655724de865747ddc4a741e23385bb31d83f4d0b96ed08ac1200fa8d2968`.
The 18 logical bytes yielded
`b5867a2a76366b304f8334d38e94a77dde29b4a935098d7ad2448a4fefc84174`.
tests/storage_integration.cpp also checks two-byte reads, three-byte
writes, nonzero origins, a trailing sentinel, short final and empty
records, cancellation, context mismatch, rejected providers, work and
extent limits. Changing the last payload byte to zero left only the
first nine bytes in the sink and returned integrity_failure.

The focused Make target was `make test-storage-integration`. GCC 14
(syntax check) and Clang 19 (object compilation) checked the client and
src/blob_stream.cpp with C++20 -Wall -Wextra -Wconversion -Werror.
With OpenSSL and DDM_ENABLE_SANITIZERS, CTest passed storage-integration
and blob_stream under ASan and UBSan. The providers job in
.github/workflows/ci.yml enables all four optional libraries, including
LZ4. Local builds exercised the unavailable LZ4 path.

CMake Release with OpenSSL, Zstd, Deflate and mmap enabled together
and disabled together passed 29 tests per configuration with
`ctest --output-on-failure`. After `cmake --install`, tests/consumer
passed 15 per prefix including installed_storage_integration.

For regression coverage in each configuration the pinned corpus
passed 397 cases via tools/run_vectors.py --verify-providers with
zero skips, 19 lazy cases and 19 observations per mapped and buffered
path (buffered fallback when mmap is off). tools/blob_cases.py --large
passed 35 cases each with one and four workers. These are format
regressions. The cursor and logical digest checks use the native client.
