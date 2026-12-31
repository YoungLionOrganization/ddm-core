# DDM-60 · Transactional segment publication (5.2.4.4)

Use publish_new_segment to give a new set of fields its own registry
and widths while retaining the previous container as a readable snapshot.
The new segment is a required, plaintext StandardDDM 1.1 field section.
Both the input and result are ContainerDDM 1.1. No policy ID is stored.

```cpp
#include <ddm/storage.hpp>

std::optional<ddm::DocumentError> append_fields(
    const std::filesystem::path& base, const std::filesystem::path& next,
    std::istream& fields, std::uint64_t bytes, ddm::ReadLimits limits) {
    return ddm::publish_new_segment(base, next, 256, fields, bytes,
                                    ddm::WidthGrowthPolicy::reencode,
                                    64 * 1024 * 1024, limits);
}
```

Supply a fresh section ID and destination. Keep the source file, both
directories and ancestors stable. Serialize changes to the source and
use trusted local paths. The stream need not seek. Supply a whole child
including its header. Success consumes exactly the given length. Failure
can advance the stream. Reposition or recreate it before retrying.

## What changes

The reader validates the original before copying. The planner in
src/width_plan.hpp starts with the parent's widths. With reject, a
necessary width increase returns invalid_width before reading the new
stream. With reencode the directory can widen. The new entry comes last.
Old IDs, order, flags, profiles, envelope bytes and stored payloads
survive. Absolute positions can move. Resolve references through the
new directory. An outer width change cannot extend a child REF_WIDTH.
Existing encrypted sections retain the reader's normal validation and
key requirements. Optional unknown sections remain opaque.

include/ddm/storage.hpp exposes the operation. src/storage.cpp shares
the staged writer with publish_streamed_container and replace_streamed_section.
Those existing APIs retain replacement behavior. Segment publication
uses the fresh-name path. It validates the completed container, including
reference targets, then checks the new child's version and root before
making the name visible. An existing name yields destination_exists on
an otherwise successful publication. There is no directory sync or
power-loss guarantee. See [publication assumptions](PUBLICATION.md).

Allow space for a complete staged result. The default output limit is
64 MiB. ReadLimits constrains file and header sizes, field count and
reader allocations. Directory tables scale with section count. Stored
payloads copy in pieces of up to 64 KiB. Validation has its own reader
costs. OperationContext accounts for input, work, allocation, temporary
storage and output. Output is charged before the final move, so a name
collision can consume budget. Discard failed results.

## Explicit growth choices (5.2.4)

| Requirement | Reason to select the operation | Regression client |
| --- | --- | --- |
| [5.2.4.1](FIELD-GROWTH.md) | Bound each STRING or BYTES replacement or allow growth with separate metadata policy via replace_standard_fields | tests/field_transaction.cpp growth |
| [5.2.4.2](SCHEMA-GROWTH.md) | Increase capacity in one mode 9 block via grow_schema_block or publish a new layout via grow_schema_layout | tests/schema_migration.cpp capacity_growth |
| [5.2.4.3](SCHEMA-RELOCATION.md) | Spill or relocate a mode 9 or 12 payload after verifying its placement via replace_schema_value | tests/schema_migration.cpp relocation |
| 5.2.4.4 | Introduce a separate versioned child and keep the old snapshot via publish_new_segment | tests/field_transaction.cpp segments |

These are native decisions made by the caller. [WD-009](WIRE-DECISIONS-OPEN.md)
remains open for persisted policies and general segment grammar.

## Evidence

Core `fe4dd44eda1ed664051de9c3ce881955de91aa473b0c1bb1052fd5b56b5ac6cc`.
BOOTSTRAP-DRAFT.md and FORMAT-1.1.md at ddm-spec
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
define the directory, section references and local field context.
The independent target section comes from fixtures/standard-bytes-fields.md
at ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.

The local client appended ID 256 through a forward-only stream and
retained a trailing sentinel. Parent IDs widened to two bytes. Sections
8 and 256 retained one-byte IDs and resolved their reference to section
7 after its offset moved. Field 1 remained data in the target and r in
the referring sections. The client compared all stored payloads including
the opaque section. A dangling reference failed after temporary storage
was acquired. Checks also covered truncation, duplicate ID, zero and
short input, wrong profile, list root, old version, denied widening,
invalid policy, cancellation, resource exhaustion and a destination
collision. The original and previously published snapshot stayed intact.

On Linux x86-64 GCC 14 and Clang 19 checked storage and the transaction
client with C++20 -Wall -Wextra -Wconversion -Werror. GCC checked the
example. With OpenSSL and DDM_ENABLE_SANITIZERS, field-transaction and
document passed ASan and UBSan. CMake Release with OpenSSL, Deflate,
Zstd and mmap enabled together and disabled together passed 28 tests per
build via ctest --output-on-failure. After cmake --install, tests/consumer
passed 14 tests against each prefix. Both builds ran field-transaction,
schema_migration, installed_field_transaction and installed_migration,
covering the four choices above.

Separate format regressions used the pinned corpus. Per configuration,
tools/run_vectors.py --verify-providers passed 397 cases with no skips,
lazy_cases.py passed 19 cases and mapped_cases.py recorded 19 mapped and
19 buffered observations with fallback in the disabled build. Large Blob
runs passed 35 cases with one worker and again with four workers.
