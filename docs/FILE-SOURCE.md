# DDM-53 · File and mapped access (5.2.2.2)

## Read a bounded file range

FileSource in ddm/storage.hpp opens a regular file for raw random access.
Its size is known at open. Sections have the same relative addressing as
[MemorySource](MEMORY-SOURCE.md). A section keeps the handle alive.
For example, read four bytes beginning at absolute position 102 as follows.

```cpp
#include <ddm/storage.hpp>
#include <array>

ddm::DocumentResult<std::array<std::byte, 4>> sample(const std::filesystem::path& path) {
    auto opened = ddm::FileSource::open(path);
    if (auto* error = std::get_if<ddm::DocumentError>(&opened)) return *error;
    auto part = std::get<ddm::FileSource>(opened).section(100, 6);
    if (auto* error = std::get_if<ddm::DocumentError>(&part)) return *error;
    std::array<std::byte, 4> bytes{};
    if (auto error = std::get<ddm::FileSource>(part).read_at(2, bytes)) return *error;
    return bytes;
}
```

Use a trusted path to stable bytes. Keep the file unchanged while any
source exists. In particular, truncating a mapped file can cause an OS
fault. Opening follows ordinary system path resolution. There is no
document validation, decoding or external resource discovery.

## Transfer contract

- src/file_source.cpp checks cancellation before opening. Missing files,
  directories and embedded NUL paths fail with io_error. max_file_bytes
  bounds the initial length. Origin and size are in bytes. Copies and
  nested sections share one open identity and one operation context.
- A section or read must fit the current extent. Empty requests at its
  end succeed. Out-of-bounds requests return truncated_input at that
  absolute end before any IO or budget charge. No invalid relative start
  is added to the origin. An accepted read charges its requested input
  length once, including map hits. Cancellation and input limits apply
  before copying. A failed physical transfer can leave a prefix written.
  Discard output on error. There is no rollback of charged input.
- ReadLimits::mapping_window_bytes defaults to one MiB. Set it to zero
  for buffered reads. src/window_source.hpp rounds down to OS granularity.
  A fitting request can use a read-only window. is_mapped() reports the
  current shared cache state, so it can remain true after a buffered read.
  trace_read observes buffered requests with absolute offsets. Its target
  must be thread-safe, nonthrowing and valid for all copies.
- Disabled mapping, insufficient retained budget, windows below granularity,
  mapping failure and requests crossing windows use the same open handle
  for buffered transfers of at most 65536 bytes per system call. No path
  lookup occurs on fallback. A single window is cached. In-flight copies
  can briefly pin older windows, charged against the same retained budget.
  The last owner releases the file and cached window.
- Concurrent calls may use separate destinations. Window changes and
  buffered transfers use the existing mutex. The source has no logical
  cursor. Sections require constant space independent of depth. Reads
  copy only the requested bytes and require no file-sized allocation.
  Parser-specific limits and profile policies are outside this raw API.

## Verification

Core `249aec5d684444de356bad2864393ceba9f8a355734f1aeeb160008f5a4c5882`
on Linux x86-64 passed make test-file-source both normally and with
-DDDM_DISABLE_MMAP. GCC 14 and Clang 19 compiled tests/file_source.cpp
and src/file_source.cpp with C++20, -Wall -Wextra -Wconversion -Werror
(Clang compile only). The focused Make test also passed with GCC
-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer and
UBSAN_OPTIONS=halt_on_error=1.

The 131085-byte pattern fixture uses byte i modulo 251. With a 65536-byte
window and retention allowance, six of seven reads used mappings. The
cross-window request used buffered IO. All seven used buffered IO with
a one-byte window, zero retention, zero window or disabled mapping.
The last window charged 13 bytes and destruction released all charges.
The client checks invalid paths, empty files, nested bounds, range guards,
shared input exhaustion and cancellation independently.

A separate Linux sparse-file check sought to 4295032830 and wrote the
four ASCII bytes abcd. The resulting length was 4295032834 with 16
allocated 512-byte blocks. After opening with a 65536-byte window, the
test renamed the file and wrote replacement bytes at the original path.
Reading two bytes at 4295032832 returned cd and reading two at 4295032831
returned bc. The first read showed a cached mapping in the enabled build
and none in the disabled build. Both retained the original identity.

CMake Release with OpenSSL, Deflate, Zstd and mapping enabled together
and disabled together passed 25 CTests and 11 installed clients each,
including file-source and installed_file_source. The example compiled.
At ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
tools/run_vectors.py --verify-providers passed 397 cases without skips
per build. Each configuration passed 19 lazy cases, 19 mapped and 19
buffered observations (fallback when disabled) and 35 large Blob cases
at each of one and four workers. These cover existing reader paths.
The raw API has its own native client. No wire changes were made to
ddm-spec at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
