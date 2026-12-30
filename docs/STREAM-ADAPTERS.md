# DDM-54 · Stream sources and sinks (5.2.2.3)

## Forward transfer

StreamSource and StreamSink in ddm/storage.hpp borrow a binary
std::streambuf by reference. The simplest configuration works without
a length or any ability to seek. Here the input and output buffers are
independent and start at zero.

```cpp
#include <ddm/storage.hpp>
#include <array>

ddm::StreamTransfer copy_header(std::streambuf& in, std::streambuf& out) {
    ddm::StreamSource source(in);
    ddm::StreamSink sink(out);
    std::array<std::byte, 16> header{};
    auto read = source.read_exact(header);
    if (read.error) return read;
    return sink.write_exact(header);
}
```

The result counts bytes in the last attempted transfer. Check error
before using the header or publishing any output. Exact success means
the buffer accepted the requested bytes. The caller owns flushing,
closing, durability and handling any later failure.

## Cursor contract

Keep the buffer alive and exclusively positioned until the adapter is
destroyed. The cursor cannot be copied or moved. Construction stores
options by value and performs no tell, seek, allocation or IO. Set
initial_position to the current absolute byte position. A supplied
extent is an absolute exclusive input end or output capacity. Supply
a position within that bound. The adapter never discovers the physical
length or grows the declared bound. It talks directly to the stream
buffer and does not manage an enclosing iostream's state or exceptions.

Set seekable only for buffers supporting absolute binary pubseekpos
in the selected direction. random_access() returns this declaration.
Forward-only seek returns unsupported_feature without contacting the
buffer. A seekable cursor validates extent and streamoff range and
checks cancellation before calling the buffer. Success requires the
exact target position and restores the cursor after an uncertain IO
failure. Failure leaves position() at the last confirmed position.

## Exact transfers

src/stream_adapter.cpp checks offset arithmetic and extent before
charging the full request once to the optional shared OperationContext.
Input overruns report truncated_input and output overruns resource_limit
at the declared end. Arithmetic overflow reports resource_limit at the
cursor. Rejected preflight leaves storage and position unchanged.
Empty transfers at the end succeed unless cancelled or blocked by an
uncertain position. Charges remain consumed after a short transfer.

Each request uses constant extra space. The loop checks cancellation
between calls and asks for at most 65536 bytes or the streamsize
maximum, whichever is smaller. Every positive count advances the
cursor. Zero stops immediately with truncated_input for input and
io_error for output. The caller may resume at a confirmed position.
A buffer that can distinguish a physical input failure from EOF should
throw on failure. A cancellation cannot interrupt a blocking buffer call.

On a transfer failure, transferred counts only the confirmed prefix and
the error offset identifies the first unconfirmed byte. A throwing
buffer may already have changed other bytes. Exceptions, invalid counts
and unsuccessful external seeks block subsequent transfers until an
absolute seek succeeds. Discard uncertain forward-only cursors. Allocation
exceptions yield resource_limit and other buffer exceptions yield io_error.
These adapters do not add framing or spool data. Parser migration remains
open under 5.2.2.4.

## Verification

On Linux x86-64 at core
`11a81012538df05e03a25e510ce32ed780c6605415874b48da864933cf3529cc`,
make test-stream-adapter passed with GCC 14, with and without
-DDDM_DISABLE_MMAP. GCC and Clang 19 compiled tests/stream_adapter.cpp
and src/stream_adapter.cpp under C++20 with -Wall -Wextra -Wconversion
-Werror (focused Clang check compile only). The GCC run with -O1 -g
-fsanitize=address,undefined -fno-omit-frame-pointer and
UBSAN_OPTIONS=halt_on_error=1 passed. The example above compiled.

The client tested absolute seeks in both directions, empty endpoint
requests, maximum positions, failed and incorrect seeks, exception
recovery, zero progress, guards, budgets and mid-write cancellation.
A 131073-byte write used three calls. The first 51-byte stored vector
in ddm-conformance fixtures/blob-chunks.md at
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
matched byte for byte through 26 reads and 17 writes with zero seeks.
This exercises raw transfer only. The Blob grammar in ddm-spec
FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
remains unchanged.

CMake Release with OpenSSL, Deflate, Zstd and mapping enabled together
and disabled together passed 26 CTests and 12 installed clients each,
including stream-adapter and installed_stream_adapter. At the same
conformance revision, tools/run_vectors.py --verify-providers passed
397 cases without skips per build. Each configuration passed 19 lazy
cases, 19 mapped and 19 buffered observations (fallback when disabled)
and 35 large Blob cases at each of one and four workers. These cover
existing document paths separately from the native adapter tests.
