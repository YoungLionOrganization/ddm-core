# Removing unused local fields (DDM-97, 4.1.7.1.1)

Use `remove_unused_fields` when the caller knows which local IDs to
drop. For example, suppose a StandardDDM field root declares IDs 7 and
8, but neither occurs in the body.

```cpp
#include <ddm/writer.hpp>
#include <array>

auto prune(std::span<const std::byte> source, ddm::ReadLimits limits) {
    constexpr std::array<std::uint64_t, 2> ids{8, 7};
    return ddm::remove_unused_fields(source, ids, 64 * 1024 * 1024, limits);
}
```

Check the result for `DocumentError` before using the new vector.
Keep source and ID storage stable through the call. The operation
changes only the returned document. It accepts StandardDDM field roots
in 1.0 and 1.1, and StandardDDM and PackedDDM lists with local field
registries in 1.1. Schema layouts and containers are outside its scope.

## What counts as use

Names can repeat. The writer selects declarations by ID and keeps
surviving entries in their original order. A field present with a NULL
value needs its declaration. So does a member of a RECORD inside a
dynamic value or the last element of a list. A number that happens to
equal a field ID has no effect on the decision.

The writer validates the entire source first. An empty request returns
an identical copy. For a nonempty request, it marks registry slots,
rebuilds the header with the original widths and copies the entire body
unchanged. It reopens and validates that candidate with the same limits.
This uses the reader's normal resolution of each RECORD member. Removing
a live declaration leaves an unresolved ID and fails validation. Error
offsets from this second pass refer to the candidate with its smaller
header. A missing or repeated request ID also returns
`invalid_structure`. No failure returns a partial document.

The last deletion in a list removes the required 0x0001 envelope.
The writer preserves the required 0x0002 type table and its relative
order. An opaque optional feature can have unknown field dependencies,
so a nonempty request returns `unsupported_feature` in its presence.
Unsupported required features fail even for an empty request.

## Limits and scope

The output ceiling defaults to 64 MiB and may be smaller than the
source. ReadLimits must admit the source itself. The writer stages
one marker per declaration and views of surviving names. Both reader
passes can consume additional memory and work. Set a shared operation
context for cancellation and cumulative budgets. Each validation has
its own validation limits. Only a successful result consumes output
budget. Failures can still consume work.

This operation cannot establish whether a different document or an
external application still depends on a local ID. It writes no tombstone
and grants no permission to reuse an ID. Scope creation, persistent
retirement and reuse policy remain open under
[WD-005 and WD-006](WIRE-DECISIONS-OPEN.md) and 4.1.7.1.

## Evidence

Tested core `7fc26d2d7221b9f15263149f7cb18357108332944b0aaaae638d9fcbcb25a3db`
includes the [public API](../include/ddm/writer.hpp) and
[writer implementation](../src/profile_writer.cpp) from `d857770`.
Before implementation, a C++20 syntax check of the first calls with
the previous installation failed because remove_unused_fields was
undeclared.

The [format revision](https://github.com/YoungLionOrganization/ddm-spec/tree/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0)
covers BOOTSTRAP-DRAFT.md and FORMAT-1.1.md, including field and list
registries, type tables, feature envelopes and RECORD framing.
[Local API tests](../tests/registry_removal.cpp) use byte arrays from
[these independent fixtures](https://github.com/YoungLionOrganization/ddm-conformance/tree/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures).
Local variations and expected files were constructed without the writer.

| Fixture | Observed behavior |
| --- | --- |
| standard-field.md | Removing IDs 8 and 7 in reverse order restored the complete original. Dropping only 7 left the other age binding and ID 8 intact. Mixed live, duplicate and unknown IDs failed atomically. |
| list-registry.md | Removing ID 7 restored the original list. Both RECORD members blocked deletion. Validation reached the last item and rejected a corrupted final STRING even on an empty batch. |
| nested-values.md | ID 2 remained live inside both a RECORD and a dynamic RECORD. |
| complete-layouts.md | A 1.1 variation of the Packed list lost its final registry envelope and retained all frame bytes. The original 1.0 list and mixed container were rejected. |
| type-registry.md | Custom type 300 survived. Whole-file comparisons passed for field roots and for both envelope orders in a list after partial and final removal. |
| feature-envelopes.md and schema-dynamic.md | Empty edits preserved opaque data. Opaque features blocked removals. Unknown required features and schema layouts failed. A local NULL field blocked deletion where an absent value allowed it. |
| Budgets | Exact output size passed. One byte less, field count, file size, validation node, work and live allocation limits failed as expected. Cancellation, failed validation and successful output left no live temporary charge. |

### Reproduction

On Linux x86-64, check src/profile_writer.cpp and
tests/registry_removal.cpp with `-std=c++20 -Wall -Wextra -Wconversion -Werror -Iinclude`.
GCC 14.2 syntax checks and Clang 19.1.7 object compilation passed after
using unsigned literals for the test IDs. The Make target passed in a
clean archive. With DDM_ENABLE_SANITIZERS and DDM_WITH_OPENSSL enabled,
all 11 selected ASan/UBSan tests passed.

```sh
make test-registry-removal DDM_WITH_OPENSSL=1 CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
ctest --test-dir "$sanitized" -R '^(registry-removal|registry-edit|field-binding|typed-path|view|nested-arithmetic|document|ordered-delta|numeric|publication|revisions)$' --output-on-failure
python3 scripts/release.py readiness --corpus ../ddm-conformance/fixtures/cases.json
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
at the pinned revisions above. With mapping, OpenSSL, Deflate and Zstd
enabled together and disabled together, each build passed 35 CTests.
Each installation passed 21 consumer tests, including installed_registry_removal.
The example linked to each installed DDM::Core and restored the original
standard-field bytes from the extended input in registry_removal.cpp.

Each independent report recorded 397 passes with zero failures, errors
or untested cases. Large Blob checks passed 35 cases with one and four
workers in each configuration. These are wire regression checks.
The local tests exercise the new API. The corpus pins ddm-spec
`54794b8c401d15a8049cd33d59e1c215915940d66041fa10e52fe4c601215eaf`.
Both cited format files match the reviewed revision. Readiness returned
`candidate`. No release was published.
