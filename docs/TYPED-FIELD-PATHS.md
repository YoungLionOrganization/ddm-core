# Reading a typed field path (DDM-94, 10.2.6.1)

Use `DocumentReader::resolve_field_path` on a StandardDDM 1.0 or 1.1
field root. A single path can inspect a target, guide an edit and inspect
the new document. The reader accepts the same `NestedPathSegment` type as
[mutate_standard_nested](NESTED-ARITHMETIC.md). Include
[document.hpp](../include/ddm/document.hpp) for lookup alone.

For example, in the first nested-values fixture the field named x holds
a LIST. Its second element is a TUPLE whose first item is STRING("A").

```cpp
#include <ddm/document.hpp>
#include <array>

auto read_letter(const ddm::DocumentReader& reader) {
    using Kind = ddm::PathSegmentKind;
    using Step = ddm::NestedPathSegment;
    constexpr std::array path{
        Step{Kind::field_name, 0, "x"},
        Step{Kind::index, 1},
        Step{Kind::index, 0}
    };
    return reader.resolve_field_path(path);
}
```

Check for `DocumentError` first. The other alternative is
`std::optional<ddm::FieldValueView>`. An empty optional means the target
is absent. A present view exposes `type` and `payload.bytes()`. Explicit
NULL and empty BYTES both have zero payload length and different types.
A view preserves the stored width, padding and local type number. Keep
the view alive while using the span. It may also hold a composite.

## Selection rules

| Segment | Meaning |
| --- | --- |
| field_id, field_name | Start the path or choose a RECORD member. IDs belong to the current registry. Name lookup scans for an exact, unique match. Ambiguity is invalid_structure. |
| index | Zero-based position in a LIST or TUPLE. The reader also accepts a SET ordinal in stored order. A SET position carries no stable identity across edits. |
| map_key | Supply a typed scalar in key. Return the corresponding value. Match the logical type and scalar identity, so UINT bytes 01 and 01 00 match while INT 01 differs. Check the supplied key even on an empty MAP. |
| union_branch | Select the single tagged value. A non-null expected_type must match its type. |
| dynamic_inner | Check the resolved type immediately after a DYNAMIC field. The reader already exposes the inner payload. Keep this step when sharing an arithmetic path with the editor. |

Keep name and key storage valid through the call. A missing field, key
or ordinal ends lookup with absence. A wrong container or descent through
a scalar returns invalid_structure. A stale type guard returns conflict.
Selector errors identify the zero-based segment in `path.logical_index`.
An empty path has no segment. Other roots are unsupported. A reference
can be read as a value. Lookup never follows it.

## Validation, work and storage

Each lookup checks root kind and depth, then calls `validate_all()` before
selecting a field. A bad tail can therefore fail a lookup for an early
value or a missing field. This costs a full validation per call, even
with field indexing. `field_view` also checks the selected root value.
The reader walks child frames directly within its span. A name scan is
linear in the registry and each ordinal or key scan visits entries up
to the match. No persistent path index is built.

`max_value_depth` bounds the number of steps after the root with a hard
cap of 256. Normal validation limits still apply to the entire document.
Selection spends `max_canonical_work` on steps, registry names, visited
entries and MAP key bytes. `max_value_bytes` bounds the root payload and
supplied keys. The operation context also checks cancellation and charges
work and applicable storage costs.

A small result can keep its entire backing allocation or mapping alive.
Borrowed input must remain stable through lookup. When direct retained
storage is unavailable the reader copies the selected field payload once
for the result, without copying each ancestor. Shared storage can be
retained directly. Use scalar streaming for incremental output when
retaining a root payload is too expensive.

This API adds no persisted path encoding or new wire behavior. Broader
object, section and schema paths (10.2.6.2) and persistent semantic
patches ([WD-012](WIRE-DECISIONS-OPEN.md)) remain open.

## Evidence

Tested Core revision `5e1a72ea617989fea270599489cb1551ef852921b417a1c73c13dab4c398045c`
includes [the implementation](../src/document.cpp) from `03c64cf`.
The initial reader-only consumer failed to compile against the preceding
installation because document.hpp did not expose the path types.

The [format rules](https://github.com/YoungLionOrganization/ddm-spec/tree/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0)
are in FORMAT-1.1.md and BOOTSTRAP-DRAFT.md. The following are local
API assertions on [independent inputs](https://github.com/YoungLionOrganization/ddm-conformance/tree/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures)
and explicit variations in [typed_path.cpp](../tests/typed_path.cpp).

| Input or control | Observed result |
| --- | --- |
| snapshot-delta.md and standard-list.md | The 1.0 base returned UINT 20. The valid list root returned unsupported_feature. |
| nested-values.md | Name and ID paths found UINT 9. The UNION yielded true. A stale expectation failed. An ambiguous name failed while the ID still worked. |
| map-set.md | A padded UINT key found A. INT missed. SET ordinal 1 kept bytes 00 01. Invalid and oversized keys failed even on an empty MAP. |
| dynamic-field.md and type-registry.md | The inner check found UINT 42 and the sibling kept AA BB. Local type 300 kept 2A 00. |
| Presence and errors | Missing, NULL, empty BYTES, zero and false remained distinct. A truncated final string preserved the validation error for both a hit and a miss. |
| Lifetime and limits | A one-byte result retained ten bytes after borrowed input destruction and released them on destruction. The shared TUPLE pointed to offset 30. Cancellation, depth, validation, work, retention and value caps rejected the operation. |

In [nested_arithmetic.cpp](../tests/nested_arithmetic.cpp) the same
two-ID path read UINT 9, directed two additions and read UINT 256 as
00 01. The entire edited document matched the expected bytes.

### Reproduction

GCC 14 syntax checks and Clang 19 object compilation passed on Linux
x86-64 for src/document.cpp, tests/typed_path.cpp and
tests/nested_arithmetic.cpp using
`-std=c++20 -Wall -Wextra -Wconversion -Werror -Iinclude`.
The Make target passed in a clean archive. With DDM_ENABLE_SANITIZERS
and DDM_WITH_OPENSSL enabled, all eight focused ASan/UBSan tests passed.

```sh
make test-typed-path DDM_WITH_OPENSSL=1 CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
ctest --test-dir "$sanitized" -R '^(typed-path|view|nested-arithmetic|document|ordered-delta|numeric|publication|revisions)$' --output-on-failure
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
using the Core and conformance revisions above. Each build passed 32
CTests with mapping, OpenSSL, Deflate and Zstd enabled together or
disabled together. Linking the example against each installed DDM::Core
and calling read_letter on the sequence array from typed_path.cpp
returned a STRING with the single byte 41 (hex) in both builds.

The provider-verified reports each recorded 397 passes with zero
failures, errors or untested cases. The corpus pins ddm-spec
`54794b8c401d15a8049cd33d59e1c215915940d66041fa10e52fe4c601215eaf`.
The two format documents above are identical at that revision and the
reviewed spec revision. Separate large Blob runs passed 35 cases each
with one and four workers in each configuration. These results cover
format regressions. The local tests above exercise typed selection.

Both Release installations passed all 18 tests in tests/consumer,
including installed_typed_path and installed_nested_arithmetic.
