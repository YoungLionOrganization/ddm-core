# DDM-63 · Overflow compaction and accounting (5.2.5.3)

Call space() to inspect the in-memory OverflowStore. Call compact()
to pack the live payloads into one contiguous array. Handles identify
slots independently of their physical ranges. Keep using existing
handles and pins after the call. Serialize all access, including reads
and destruction. No pointer into the array escapes.

```cpp
#include <ddm/storage.hpp>

ddm::DocumentResult<std::size_t> reclaim(
    ddm::OverflowStore& store, std::size_t copy_limit) {
    const auto before = store.space();
    if (!before.fragmented_bytes) return std::size_t{0};
    return store.compact(copy_limit);
}
```

The example chooses to copy only when there are holes. A caller can
also consolidate several private allocations before any holes exist.

## Reading the report

| OverflowSpace member | Meaning in bytes |
| --- | --- |
| used_bytes | Sum of live payload lengths |
| allocated_bytes | Packed array plus all private payload arrays |
| free_bytes | Logical byte limit less used_bytes |
| fragmented_bytes | Packed bytes no longer addressed by a live value |
| relocation_bytes | Bytes to copy in the next compaction, zero for a contiguous layout without holes |

The constant-time report excludes metadata, allocator overhead and
system heap fragmentation. Logical free capacity is independent of free
slot count. Allocated bytes equal used bytes plus holes and may exceed
the logical limit. For example, pack values of lengths 3, 5 and 2,
release the middle one, relocate the last one and add a new five-byte
value. The original ten-byte array still holds the first three bytes.
The other seven live bytes have private arrays. Repacking copies ten
bytes, reducing the allocation from 17 to 10. Budget for a peak of 27.

New values and replacements get private storage. Releasing, relocating
or replacing a packed value leaves a hole until compaction or removal
of the last live range in that array. The last removal frees the whole
array. Empty values occupy slots without payload storage. An empty store
and a single private extent need no copy.

## Transaction boundary

include/ddm/storage.hpp declares the API. src/overflow_store.cpp uses
a checked prefix sum in slot order to place disjoint live ranges. The
first pass checks bounds, copies the bytes and verifies the exact total.
A final cancellation check precedes the commit. The second pass repeats
the same offsets without allocating or changing IDs, generation numbers,
pin tokens or free-list links. A pin protects the logical value through
the move. Concurrent operations on the same store remain unsupported.
Rebuild C++ clients after the storage layout change.

compact returns the actual payload byte count copied. A limit below
relocation_bytes gives resource_limit. OperationContext charges two
passes over initialized slots plus one work unit per copied byte. Both
live allocation and retention limits cover the old and staged arrays at
once. Internal copies consume no external input or output. Failure can
consume cumulative budgets but leaves the prior layout usable. A repeat
call on the packed result checks cancellation and returns zero without
allocation. space remains available after cancellation.

## Verification of 5.2.5

Core `0a7ce9fce0f53d39a75b22e6e2add1e9dde9fb74bed5aa1119da180ae56f8eff`.
The public client tests/overflow_store.cpp exercises all three children
against src/overflow_store.cpp and the installed headers.

- [5.2.5.1](OVERFLOW-STORE.md) covers exact reads, allocation limits and
  stable IDs. The 1,024-step model now checks counters on every step
  and attempts compaction every seventh step, comparing all eight values.
- [5.2.5.2](OVERFLOW-LIFETIME.md) covers ownership, stale generations,
  pinned targets and reuse. The reuse test rejects all 512 retired
  handles in the final round.
- 5.2.5.3 checks exact byte counts in the example above. Tests include
  partial reads after packing, empty values, a pinned read, denied
  replacement, generation changes, slot reuse and release of the last
  packed value. A six-byte copy at an eleven-byte retention limit failed
  without losing data. A fragmented store with eight bytes allocated
  rejected six more at a twelve-byte payload allocation allowance. After
  releasing a private value a four-byte pack succeeded. Tests also
  covered cancellation, work limits and a one-byte-short copy limit.

The scope is native storage. [WD-009](WIRE-DECISIONS-OPEN.md) remains
open. The immutable storage identity and mode 9 schema-capacity.md
fixture are unchanged. Reviewed ddm-spec
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
and ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.

On Linux x86-64 make test-overflow-store passed. GCC 14 and Clang 19
checked the implementation and client with C++20 -Wall -Wextra
-Wconversion -Werror. GCC checked the example. OpenSSL with
DDM_ENABLE_SANITIZERS passed overflow-store and document under ASan and
UBSan. CMake Release with OpenSSL, Deflate, Zstd and mmap enabled
together and disabled together passed 29 tests per build via ctest
--output-on-failure. After cmake --install, tests/consumer passed 15
tests against each prefix including installed_overflow_store.

Separate format regressions used the pinned corpus. Per configuration,
tools/run_vectors.py --verify-providers passed 397 cases with no skips,
lazy_cases.py passed 19 cases and mapped_cases.py recorded 19 mapped and
19 buffered observations with fallback in the disabled build. Large Blob
runs passed 35 cases with one worker and again with four workers.
