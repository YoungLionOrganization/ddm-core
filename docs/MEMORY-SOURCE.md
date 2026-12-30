# DDM-52 · Memory and bounded section sources (5.2.2.1)

## Use a window

MemorySource in ddm/storage.hpp provides random access without a cursor.
The source length is known at creation. All request offsets start at
zero within the current window. Only origin() and diagnostic offsets use
the absolute coordinate system supplied by the caller.

```cpp
#include <ddm/storage.hpp>
#include <array>

bool read_window() {
    using namespace ddm;
    using B = std::byte;
    auto bytes = std::make_shared<const std::vector<B>>(
        std::initializer_list<B>{B{1}, B{2}, B{3}, B{4}});
    auto root = std::get<MemorySource>(MemorySource::from_shared(bytes, 100));
    auto child = std::get<MemorySource>(root.section(1, 2));
    std::array<B, 1> out{};
    return child.origin() == 101 && child.size() == 2 &&
           !child.read_at(1, out) && out[0] == B{3};
}
```

The example uses known valid dimensions. For untrusted inputs inspect
DocumentResult for DocumentError before accessing the success alternative.
A request for two bytes at child offset one fails at absolute offset 103
even though the root still contains a byte there.

## Ownership and limits

- from_shared retains a shared immutable byte vector. A null pointer or
  a pointer with no ownership group gives invalid_structure at the
  requested origin. An allocated empty vector is valid. The caller must
  ensure the ownership group keeps the vector alive and every alias
  leaves both its contents and allocation unchanged.
- from_view retains an existing ByteView. Supply its absolute origin
  explicitly when preserving external coordinates. The default is zero.
  Both factories reject an unrepresentable exclusive end with
  invalid_structure at the origin. A moved-from source has zero size
  and retains its original numeric origin.
- section returns another source. view_at returns a retained ByteView.
  Either can outlive its parent. Keep a view alive while using its
  bytes() span. A tiny slice can keep the entire original allocation or
  existing mapping lease alive. Release all owners to release that storage.
- read_at requires a writable span disjoint from the backing bytes.
  Success fills it exactly. Failure leaves it unchanged. An empty request
  succeeds through the exclusive end, including on an empty source.
  Past-end starts and overruns give truncated_input at the current
  exclusive end, even if adding the requested offset would overflow.

src/memory_source.cpp checks the relative start before subtracting it
from the available length. Only a validated start can be added to the
origin. Slices use ByteView::subview and share the original owner directly.
Creation, slicing and view lookup cost constant time and space. Exact
reads take linear time in the destination length and constant extra
space. These operations never allocate a new payload or grow a chain
of parent sources. Callers control aggregate work across repeated reads.

This raw interface does no IO, document parsing, authentication or
decompression. Use validated document APIs for semantic access. The
file, mapping, stream and integration work in 5.2.2 remains separate.

## Verification

The tested core revision was
`451446a633f52854b65e2c57be7ecaa389f4ec1330e1634a0cf51c6909eb1a6d`.
On Linux x86-64, tests/memory_source.cpp passed make test-memory-source
and a second run with CXXFLAGS="-O0 -g0 -fsanitize=address,undefined
-fno-omit-frame-pointer" and UBSAN_OPTIONS=halt_on_error=1. GCC 14 and
Clang 19 compiled the client and implementation with C++20, -Wall,
-Wextra, -Wconversion and -Werror. The focused Clang check was compile only.

The direct indexing oracle tests 21 sections of a five-byte window
against all 49 pairs of start and length from zero through six.
126 valid requests and 903 failures checked both view and copy behavior,
including guard bytes. Separate cases cover UINT64_MAX, empty storage,
retained pointers, moved sources and release of the final view.

The 77 bytes embedded in container_window match ddm-conformance
fixtures/container-encrypted.md at
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.
Section 7 occupies [23, 77). The test reads the stored range [43, 61)
twice after releasing the enclosing sources. This checks byte isolation
only. The authenticated section grammar remains as specified in
ddm-spec FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.

The example compiled and ran. CMake Release builds with OpenSSL,
Deflate, Zstd and mmap enabled together and disabled together each
passed 24 CTests and 10 installed package tests including memory-source
and installed_memory_source. At the same conformance revision,
tools/run_vectors.py --verify-providers passed 397 cases without skips
per build. Each configuration also passed 19 lazy cases, 19 mapped and
19 buffered observations (fallback with mapping disabled), and 35
large Blob cases at each of one and four workers. These exercise existing
file paths. Native source behavior is covered by the dedicated client.
