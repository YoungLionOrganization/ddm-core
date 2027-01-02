# DDM-93 · Exact addition and subtraction at a nested path (10.2.6.5)

Use `mutate_standard_nested` to update a number inside a StandardDDM
field root. In the [nested RECORD example](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/nested-values.md#nested-record-and-union-vector),
field 1 contains UINT field 2 with value 9. This edit adds 247 only if
that member still equals 9. It returns a complete document containing
256, encoded as `00 01`. The unrelated UNION stays byte-identical.

```cpp
#include <ddm/writer.hpp>
#include <array>

ddm::DocumentResult<std::vector<std::byte>> update(std::span<const std::byte> source) {
    using B = std::byte;
    constexpr auto field = ddm::PathSegmentKind::field_id;
    constexpr auto number = ddm::ValueType::unsigned_integer;
    constexpr std::array path{ddm::NestedPathSegment{field, 1},
                              ddm::NestedPathSegment{field, 2}};
    constexpr std::array operand{B{247}};
    constexpr std::array expected{B{9}};
    const std::array edits{ddm::NestedMutation{
        .path = path, .kind = ddm::NestedMutationKind::add,
        .value = {number, operand}, .expected = ddm::TypedValueInput{number, expected}}};
    return ddm::mutate_standard_nested(source, edits);
}
```

## Choosing operands

Keep the input, path and all borrowed payloads stable for the call.
Use `NestedMutationKind::subtract` for target minus operand. Both operations
require an existing built-in number and the same logical type on both
sides. Use the original document's width context for every operand and
guard, even if earlier results need more space.

- INT uses nonempty little-endian two's complement. UINT uses nonempty
  little-endian magnitude. Results use the shortest representation,
  including one zero byte for zero. Negative UINT results and mismatched
  operand types return `constraint_violation`.
- DECIMAL uses two signed integers, each preceded by its own length.
  The smaller exponent becomes the result exponent. For example, adding
  0.05 to 1.2 and subtracting it again produces 1.20. No rounding occurs.
- Select a registered member by ID or unambiguous name, a LIST or TUPLE
  item by zero-based index or a MAP value by its typed key. Select a
  UNION branch with `union_branch` and a dynamic numeric leaf explicitly
  with `dynamic_inner`. Arithmetic cannot insert a missing member, change
  the selected type, mutate keys or address SET elements. FLOAT, temporal
  values, NULL and custom types are unsupported, including aliases with
  numeric storage.

## Batch behavior and cost

The nested editor parses affected roots into private nodes. Each guard
uses canonical comparison against the current state. A stale guard
returns `conflict`. Invalid paths or payloads, rejected growth, cancellation
or resource exhaustion discard the batch. The caller receives either
one final document or an error. No file is published.

`WidthGrowthPolicy::reject` allows the number of payload bytes to grow
within the current metadata widths. A required change to LEN returns
`invalid_width` on an otherwise widenable document. The default
`reencode` recalculates component, container and root lengths and rewrites
width-dependent framing across the document. The existing planner
rejects unsafe widening with opaque data. Same-width edits preserve
unknown optional envelopes.

The shared OperationContext covers parsing, integer work, decimal scale
alignment, private allocations and output. Numeric primitives retain
their default 65,536-bit magnitude and 65,536-place scale limits. The
nested editor also bounds depth, value size and output size. Private
nodes and serialized roots can coexist in memory. Widening can require
multiple sizing passes and a rewrite of untouched fields. Large exponent
differences can exhaust the arithmetic budget even for small inputs.

The implementation in `src/writer.cpp` uses the existing Integer and
Decimal operations (3.1.1–3.1.4). The public enum in `include/ddm/writer.hpp`
adds two in-memory operations. [1.0 integer framing](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/BOOTSTRAP-DRAFT.md)
and [1.1 nested and decimal framing](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
are unchanged. [WD-012](WIRE-DECISIONS-OPEN.md) and the other parts of
10.2.6 remain open.

## Evidence

Core `98e723e5be8f73c18f4e424c0fc3b4c3d8ce0764498e83e31ca3573cc19e6016`
includes the implementation in `287bd17` and the expanded controls in
`tests/nested_arithmetic.cpp`. Compiling the first consumer with the
preceding installed headers failed because the nested operation enum
had no add or subtract member.

Inputs come from [ddm-conformance fixtures](https://github.com/YoungLionOrganization/ddm-conformance/tree/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures).
The arithmetic assertions are local. They compare complete files against
expected bytes prepared independently of the Core writer.

| Control | Observed result |
| --- | --- |
| snapshot-delta.md base and nested-values.md RECORD | 1.0 UINT 20 became 21. In 1.1, 9 + 246 + 1 grew from one to two bytes and the inverse edits restored the input. A repeated stale guard failed with conflict. |
| dynamic-field.md and type-registry.md | The explicit dynamic selector changed 42 to 43 without disturbing the opaque sibling. The local type 300 with UINT storage was rejected. |
| Local LIST, TUPLE, MAP and UNION examples | Typed paths changed the selected value only. A padded key matched the original MAP key. An optional envelope survived unchanged. |
| Signed and unsigned boundaries | 127 + 1 produced 80 00, −128 − 1 produced 7F FF and adding one to eight FF bytes produced the nine-byte encoding of 2⁶⁴. Inverse operations restored the original files. |
| Metadata growth | A 252-byte UINT filled a 255-byte LIST. Adding one grew the payload to 253 bytes. Reject mode returned invalid_width. Reencoding with two-byte lengths matched the exact output cap and failed one byte below it. |
| DECIMAL growth | For 10⁶¹⁵ + 1 the coefficient needed 256 bytes. A test-only byte loop multiplied by ten 615 times to derive the expected coefficient. The next subtraction used the original operand framing and returned 10⁶¹⁵ at exponent zero. |
| Negative cases | Wrong operand types, bad paths, unknown operations, NULL, FLOAT, malformed numbers, excessive scale, UINT underflow and stale guards all failed. Depth, work, allocation, output, value and cancellation controls also failed as expected. |

### Reproduction

On Linux x86-64 GCC 14 syntax checks and Clang 19 object compilation
passed on src/writer.cpp and tests/nested_arithmetic.cpp using
`-std=c++20 -Wall -Wextra -Wconversion -Werror -Iinclude`. The focused
Make target passed from a clean archive. With DDM_ENABLE_SANITIZERS
and DDM_WITH_OPENSSL enabled, all six focused ASan/UBSan tests passed.

```sh
make test-nested-arithmetic DDM_WITH_OPENSSL=1 CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
ctest --test-dir "$sanitized" -R '^(nested-arithmetic|document|ordered-delta|numeric|publication|revisions)$' --output-on-failure
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
at the Core revision above. With mapping, OpenSSL, Deflate and Zstd
enabled together and disabled together, each configuration passed
31 CTests and 397 independent format cases with no failures, errors
or untested cases. Large Blob checks passed 35 cases with one and four
workers per configuration. The example above produced the same 42 bytes
in both installations. Keep the first 31 bytes of the fixture and append
`05 01 02 02 00 01 03 03 01 01 01` to reproduce the expected result.

Both Release prefixes also passed all 17 tests in tests/consumer,
including installed_nested_arithmetic using only the installed package.
