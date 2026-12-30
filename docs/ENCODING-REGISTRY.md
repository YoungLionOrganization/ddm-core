# DDM-51 · Shared encoding capabilities (5.1.3)

## Discover a transform

Include ddm/binary.hpp and enumerate encoding_registry() or use
find_encoding(kind). A missing kind gives a null pointer. All entries,
spans and text in the returned table have static lifetime. Access is
read-only and requires no allocation or registration step. Enumeration
covers eight kinds. Lookup scans at most eight entries, operation checks
at most four operations and domain checks at most two domains per lookup.
Preflight does a fixed number of lookups and checked arithmetic operations
with constant auxiliary space, independent of the element count.

```cpp
#include <ddm/binary.hpp>

bool can_read_example() {
    using namespace ddm;
    const auto* entry = find_encoding(EncodingKind::packed_uint);
    const EncodingParameters shape = PackedUIntShape{4, 3};
    if (!entry || entry->parameter_index != shape.index()) return false;
    const auto result = describe_encoding(shape);
    const auto* descriptor = std::get_if<EncodingDescriptor>(&result);
    return descriptor && check_encoding_for(*descriptor, EncodingDomain::unsigned_integer,
                                             EncodingOperation::get, {4, 4, 2, 0}) == BinaryError::none;
}
```

The example budgets four elements, four logical bytes, two stored bytes
and zero scratch. The binary test packs 1, 2, 7, 4 into d1 09 and reads
ordinal two as 7, matching ddm-conformance fixtures/packed-bits.md.

## Interpret a capability

All entries use revision 1. The domain describes the transform input.
Integer slots use little-endian unsigned magnitude or two's complement.
Byte strings are ordered sequences of bytes with no text validation.
Applications remain responsible for mapping logical types to these
physical domains. The parameter index selects a native variant alternative.
Shared alternatives use their order or mode to distinguish kinds.

| Kind | Parameters | Minimum count | Forward stages |
| --- | --- | ---: | --- |
| packed_uint | PackedUIntShape | 0 | Pack unsigned slots low bits first |
| frame | FrameShape | 1 | Subtract numeric minimum, pack residuals |
| delta | IntegerDeltaPlan | 1 | Difference, separate signs, pack magnitudes |
| second_delta | SecondDeltaPlan | 1 | Difference twice, separate signs, pack magnitudes |
| varint | VarintPlan | 0 | Emit minimal unsigned base-128 groups |
| zigzag_varint | VarintPlan | 0 | Fold signed values with ZigZag, emit minimal groups |
| prefix | PrefixPlan | 0 | Share longest prefix with block anchor |
| front | PrefixPlan | 0 | Share longest prefix with preceding entry |

Stages apply within each restart block. A second difference starts with
a zero prior delta. Full dictionary restarts have no borrowed prefix.
The framing and canonical strings summarize producer rules for humans.
Use context and the [descriptor layout](ENCODING-DESCRIPTORS.md) for
side buffers and byte counts. Minimum count alone cannot establish a
valid plan. Width, interval, exact dimensions and arithmetic still matter.

check_encoding_for first runs check_encoding, including layout reconstruction,
registry constraints, operation support and budgets. These errors take
precedence over a domain mismatch. A domain outside the entry or inconsistent
with the selected integer order returns invalid_width. For example, a
signed frame cannot be requested as unsigned even if all values are positive.
No operation advertises iteration. Preflight never reads payloads. Use the
codec's own validators or readers within their documented coverage.

Indices, enum values and transform stages are process-local. WD-013 stays
open. PackedDDM mode 8 retains its existing 1–64 bit restriction. Discovery
adds no persisted identifiers or general pipeline execution.

## Verification

On Linux x86-64 at
`09ad7adac21c537cbf74d47318a1aad8ded7d4195b541e9593f929c9952bcfab`,
tests/encoding_registry.cpp passed with GCC 14 C++20 and separately with
AddressSanitizer and UndefinedBehaviorSanitizer. GCC and Clang 19
(compile only for Clang) accepted the test and src/binary.cpp with
-Wall -Wextra -Wconversion -Werror. The example above compiled and ran.
The client independently enumerates the eight expected rows, all operation
choices, both integer orders, empty and singleton shapes, malformed
metadata, unknown enums, overflow, exact budgets and exhausted limits.

CMake Release with OpenSSL, Deflate, Zstd and mmap enabled together
and disabled together passed 23/23 CTests and 9/9 installed consumer
tests each, including encoding-registry and installed_encoding_registry.
The separate binary test retains the packed byte fixture.
With ddm-conformance at
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
tools/run_vectors.py --verify-providers passed 397 cases with zero
skips per build. Each build passed 19 lazy cases, 19 observations each
through mapped and buffered paths (fallback with mmap disabled), and
35 large Blob cases each at one and four workers. These cover existing
file behavior. The registry is tested by native clients. The reference
ddm-spec FORMAT-1.1.md revision was
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
