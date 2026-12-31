# DDM-59 · Checked overflow and relocation (5.2.4.3)

Use the native operations in include/ddm/writer.hpp for SchemaDDM 1.1
capacity records in modes 9 and 12. An edit can move a later tail value
even when that value keeps its length. Resolve its position again in
the returned document before the next write.

```cpp
#include <ddm/writer.hpp>

ddm::DocumentResult<std::vector<std::byte>> compact_text(
    std::span<const std::byte> source, std::span<const std::byte> text) {
    auto result = ddm::resolve_schema_value(source, 0, 1);
    if (auto* error = std::get_if<ddm::DocumentError>(&result)) return *error;
    return ddm::replace_schema_value(source, std::get<ddm::SchemaValueRef>(result),
        {ddm::ValueType::string, text}, ddm::SchemaOverflowPolicy::relocate);
}
```

## Placement rules

| Policy | Current placement | Requested payload |
| --- | --- | --- |
| overflow_ref | Inline or overflow | Must exceed capacity and have overflow permission |
| relocate | Overflow | May remain in the tail or move inline at or below capacity |

Pass the declared type. Dynamic values include the type discriminator.
A present empty payload has a valid zero-length extent. Missing fields,
explicit nulls and absent fields with defaults cannot be targeted. Use
replace_schema_field for ordinary changes including presence transitions.
The guarded calls leave the input untouched and return owned results.
Keep borrowed spans stable through each call.

The lookup key consists of logical schema ID, logical revision, zero-based
row ordinal and field ID. Its meaning depends on the caller keeping the
document identity and row order stable. The reference also records the
placement, absolute payload offset and encoded length. It holds no pointer.
The writer looks up the key again. A different schema identity, placement,
offset or length on a resolved target yields conflict. An unavailable
target fails lookup. Supplied offsets never drive addressing or allocation.

A reference is a placement check only. It cannot detect a same-size
replacement in the same location, a reordered row with matching framing
or a different document with matching metadata. Use snapshot ownership
or synchronization when stale content matters. There is no durable object
identity, external resource lookup or automatic publication.

## Validation and cost

src/profile_writer.cpp opens the input and fully validates it. The
record_extents path in src/document.cpp checks storage kinds, permissions,
zero padding, contiguous offsets and exact tail consumption. For a present
validated value, length greater than capacity identifies kind 1. Mode 9
uses flag bit zero for permission and mode 12 uses bit three. The writer
rebuilds one row, copies the unchanged prefix and suffix, and validates
the complete result before returning it. A relocation can change the
length of the whole file and offsets of subsequent records.

Budget for full validation and a complete output buffer, plus the row
tables. max_output_bytes defaults to 64 MiB. Pass ReadLimits with the
same OperationContext to both calls for cumulative accounting and
cancellation. Policy selection is local. [WD-009](WIRE-DECISIONS-OPEN.md)
remains open for persisted policies and general allocation.

## Evidence

Tested core `634711a0f923d8c9f2fcc8571384ed06b43db558c91f371a3153c78a6c0a94c8`.
FORMAT-1.1.md at ddm-spec
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
defines both layouts. fixtures/schema-capacity.md at ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
provides the 35-byte input and SCH-CAPACITY-COMPACT framing.

tests/schema_migration.cpp found ABC at offset 32, moved XY inline at
offset 30 and reproduced the original bytes on spill. Local policy tests
moved a sibling three bytes earlier, rejected its old reference and
resized the tail after a fresh lookup. Mode 12 distinguished a missing
defaulted value, null and present empty text. Negative cases covered
forged maximum offsets and lengths, changed revision and placement,
invalid kind, length, offset, padding, permission, policy, type, bounds,
cancellation and file, output, value, work and live allocation limits.

On Linux x86-64 GCC 14 and Clang 19 checked the client and profile writer
with C++20 -Wall -Wextra -Wconversion -Werror. GCC checked the example.
OpenSSL with DDM_ENABLE_SANITIZERS passed document and schema_migration
under ASan and UBSan. CMake Release with OpenSSL, Deflate, Zstd and mmap
enabled together and disabled together passed 28 tests per build with
ctest --output-on-failure. After cmake --install, tests/consumer passed
14 tests against each prefix including installed_migration.

Separate format regressions used the pinned corpus. Per configuration,
tools/run_vectors.py --verify-providers passed 397 cases with no skips,
lazy_cases.py passed 19 cases and mapped_cases.py recorded 19 mapped and
19 buffered observations with fallback in the disabled build. Large Blob
runs passed 35 cases with one worker and again with four workers.
