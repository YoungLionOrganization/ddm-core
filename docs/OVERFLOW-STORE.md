# DDM-61 · Bounded overflow storage (5.2.5.1)

OverflowStore holds caller-supplied bytes in memory. Use it to stage
payloads whose size may change while a logical ID stays fixed. A handle
identifies one generation in one store. It carries no file offset.
No stored document, catalog or external file changes during these calls.

## Example

```cpp
#include <ddm/storage.hpp>
#include <array>

std::optional<ddm::DocumentError> read_replacement() {
    using namespace ddm;
    auto created = OverflowStore::create(4, 1024);
    if (auto* error = std::get_if<DocumentError>(&created)) return *error;
    auto& store = std::get<std::unique_ptr<OverflowStore>>(created);
    auto initial = store->allocate({});
    if (auto* error = std::get_if<DocumentError>(&initial)) return *error;
    const std::array payload{std::byte{65}, std::byte{66}, std::byte{67}};
    auto updated = store->replace(std::get<OverflowHandle>(initial), payload);
    if (auto* error = std::get_if<DocumentError>(&updated)) return *error;
    std::array<std::byte, 2> suffix{};
    return store->read(std::get<OverflowHandle>(updated), 1, suffix);
}
```

The example reads BC. Retain the returned handle after each successful
replacement. Copies of the prior handle immediately become stale, even
for an equal-length write. A conflict leaves the store and read destination
unchanged. A handle holds a weak owner token, so keeping one after store
destruction retains no payload. Its numeric ID and generation alone cannot
reconstruct it. Serialize access to the store and keep input and output
spans valid through return.

## Bounds and failure behavior

include/ddm/storage.hpp declares the public API. src/overflow_store.cpp
preallocates a checked table of slots and gives each new nonempty value
its own array until compaction. A positive entry limit is mandatory. A zero byte
limit permits empty entries. IDs start at one and are never reused.
The generation starts at one and cannot advance past UINT64_MAX.
A full table still permits replacement of unpinned values. Replacing with an empty value
returns its payload space to the budget and keeps its ID occupied.

size and handle validation take constant time. Reads check the offset
before subtracting it from the current length. A zero-byte read at the
end succeeds. Out-of-range reads return truncated_input at the extent
end. Successful transfers copy exactly the requested bytes. The cost
of replacement scales with the new length. The store copies into private
storage before committing the generation and remaining capacity.

The entry limit bounds table size. The byte limit bounds the sum of
committed lengths. The peak during replacement can include both the
old value and the entire new copy. Choose trusted limits and pass an
OperationContext at creation to enforce a tighter peak budget.

| Context counter | Charge |
| --- | --- |
| Live allocation | Store, owner token, slot table and staged or live byte arrays |
| Retained bytes | Payloads including transient replacement overlap |
| Work | Table entry count at creation and bytes requested for copies |
| Input and output | Write inputs and read outputs respectively |

Allocation accounting uses object sizes and payload lengths. Allocator
overhead and shared ownership control blocks are outside these figures.
Failed attempts can consume cumulative counters. Temporary leases unwind
on failure. Cancellation is cooperative at operation boundaries and
before publishing a staged payload. A read performs its last budget
check before copying to avoid returning a partially modified buffer.

## Scope and evidence

This native API does not encode a handle or change the mode 9 and 12
overflow grammar in FORMAT-1.1.md. The immutable snapshot block store
in IMMUTABLE-STORAGE.md has separate identity and persistence rules.
[WD-009](WIRE-DECISIONS-OPEN.md) remains open. See [target lifetime](OVERFLOW-LIFETIME.md)
for pins, relocation and release. See [compaction](OVERFLOW-COMPACTION.md) for packed storage and holes.

Tested core `9f1a2cfeb08f1bb327ef4032fffe04f6a888fd6ffb43896247f3e5c637fc33c0`.
Reviewed ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
and ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.
The ABC payload also appears in fixtures/schema-capacity.md. Native
handle checks in tests/overflow_store.cpp are local policy tests.

The deterministic model compared all eight entries after each of 1,024
replacement requests under a 64-byte aggregate cap. Boundary tests
covered empty entries, equal-length updates, shrinking, growth, a full
table, maximum offset, failed allocations, foreign and expired owners.
With five retained bytes available, replacing three bytes with three
failed and the old three remained readable. Replacing three with two
succeeded at a peak of five. The client checked cancellation, input,
output, work and live allocation limits and zero outstanding leases
after destruction.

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
