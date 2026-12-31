# DDM-62 · Overflow target lifetime (5.2.5.2)

An [overflow handle](OVERFLOW-STORE.md) identifies a generation that
can become stale. Hold an OverflowPin when later operations must still
see the same value. Ordinary handle copies leave the target unprotected.
Serialize operations and store destruction as in the original API.

```cpp
#include <ddm/storage.hpp>

std::optional<ddm::DocumentError> move_and_read(
    ddm::OverflowStore& store, const ddm::OverflowHandle& value,
    std::span<std::byte> destination) {
    auto result = store.pin(value);
    if (auto* error = std::get_if<ddm::DocumentError>(&result)) return *error;
    const auto& pin = std::get<ddm::OverflowPin>(result);
    if (auto error = store.relocate(value)) return error;
    return store.read(pin.handle(), 0, destination);
}
```

The pin in the example lasts until the result leaves scope. Keeping
only the handle returned by handle() does not retain protection.
Independent pins and their copies share one protection token per live
target. The last copy releases protection automatically. Destroying
the store invalidates all handles and frees the payloads even when
a caller holds a pin. A pin is local to one process and store.

## Operations

| Call | Effect on identity | While pinned |
| --- | --- | --- |
| pin | Validate owner, slot, ID and generation | Another pin can join |
| relocate | Preserve ID, generation, length and bytes | Allowed |
| replace | Keep ID and increment generation | conflict |
| release | Retire ID and recover the slot and byte capacity | conflict |

include/ddm/storage.hpp declares the API. src/overflow_store.cpp checks
the weak owner before indexing the initialized portion of the slot
table. A released slot has no live ID. Its one-based free-list link is
private. The next successful allocation consumes the free-list head
before growing the initialized portion. Each new value receives a fresh
ID even if the slot and generation match an older value. ID exhaustion
returns resource_limit. No scan or dynamic free-list allocation is
needed. Rebuild consumers after the private handle layout change.

A nonempty relocation copies the original bytes to a fresh array and
checks cancellation before exchanging storage. Budget for both arrays
in allocation and retention limits. Internal copies charge work by
length and consume no external input or output. Empty relocation needs
no array. A failed copy leaves the old generation and its pins usable.
A successful release restores logical capacity and costs one work unit
with a context. It cannot be repeated on the same handle. A shared packed
array stays allocated until its last range is removed or repacked.

Each explicit pin charges one reference step and one work unit via
OperationContext. The first live pin reserves the size of one allocation
lease. Copies share this reservation. A surviving pin retains that
metadata charge and its context until the last copy is dropped.
Control-block and allocator overhead follow the exclusions in the
[store accounting](OVERFLOW-STORE.md). Cumulative counters can advance
on failure. Cancellation does not prevent automatic pin cleanup.

No native address or pin is serialized. [WD-009](WIRE-DECISIONS-OPEN.md)
remains open. The store does not discover application references or
synchronize concurrent writers. Callers must pin targets they rely on.
See [compaction and accounting](OVERFLOW-COMPACTION.md) for 5.2.5.3.

## Evidence

Core `610cae282effa312da94a3966ca987f4e8c31eb3901a4a60e893a17521b95952`.
Reviewed ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
and ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.
The immutable block identity in IMMUTABLE-STORAGE.md and mode 9
schema-capacity.md fixture remain unchanged. The following are native
tests in tests/overflow_store.cpp.

- lifetime moved ABC while two pins were active. Peak retained bytes
  reached six and returned to three. A surviving pin held no payload
  after destruction. The final metadata charge returned to zero.
- rollback denied a second pin at a one-step limit and rejected the
  same copy under a five-byte retention limit. The old data and pin
  remained valid. Cancellation rejected pin, relocation and release.
- pin_copy_and_reuse_failure kept one pin copy after the original
  expired. A failed allocation into the vacant slot consumed no ID.
  Reusing that slot with the same generation rejected the old handle.
- reuse released and reallocated two of four entries in each of 256
  rounds. After every round all retired handles failed lookup and all
  live bytes matched the independent model. The final round checked
  512 retired handles.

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
