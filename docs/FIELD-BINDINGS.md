# Field declarations in context (DDM-95, 4.1.5.4)

Use `DocumentReader::bind_field` to ask which field a document declares.
For example, a field may occur only in a nested RECORD or be absent
from every row. Lookup still returns the declaration. Use
[resolve_field_path](TYPED-FIELD-PATHS.md) to read a stored value.

## Example

The mixed-profile ContainerDDM example in complete-layouts.md contains
a StandardDDM child in section 1. In that child the name a identifies
field 1, an unsigned integer.

```cpp
#include <ddm/document.hpp>
#include <array>

auto bind_a(const ddm::DocumentReader& root) {
    constexpr std::array<std::uint64_t, 1> sections{1};
    return root.bind_field({ddm::PathSegmentKind::field_name, 0, "a"}, sections);
}
```

The result is a `DocumentResult<std::optional<DocumentReader::FieldBinding>>`.
Check for `DocumentError` before inspecting the optional. On a hit,
`id()` and `declared_type()` give the field ID and local logical type.
Choose `{ddm::PathSegmentKind::field_id, 1}` to bind by ID. Omit the
section span to inspect the starting reader itself.

## Which scope applies?

Each section ID selects one child of the preceding reader. The caller
supplies IDs in outermost-first order. A StandardDDM mixed root also
requires an explicit child (0 for fields, 1 for the list). Missing
sections or declarations produce an empty optional. Lookup never
searches siblings or parents and never follows references. Unknown
optional section bytes cannot be inspected as declarations and return
unsupported_feature. A selector other than field_id or field_name,
an ambiguous name or an attempt to descend through a non-container
returns invalid_structure.

| Selected scope | Available metadata |
| --- | --- |
| StandardDDM fields or a StandardDDM/PackedDDM list registry | `entry()` points to the declaration, including its exact UTF-8 name. Name matching is byte exact. `field_ids()` on the leaf reader can enumerate duplicate matches. |
| SchemaDDM or PackedDDM record descriptor | Select by ID. Name selection returns unsupported_feature. `schema_info()` reports the schema ID and revision. `column()` exposes width, flags and any declared default. No row is read or default applied. |
| Other profiles | A section directory needs an explicit route to a supported child. Blob and delta data have no applicable registry. |

For ordinary types `storage_type()` returns the declared type. For a
custom type it returns the base type. Use `custom_type()` for the namespace,
stable type ID and type revision that establish custom type identity.
`type_registry()` reports the registry identity and revision when present.
For DYNAMIC the declared type is dynamic and the storage type is absent.
An instance supplies its own discriminator. Unsupported descriptor types
fail lookup even when the caller requests a different field in that scope.

`same_declaration()` compares local field ID, the entire section route
and the starting reader state. Copies of a reader share that state.
Opening identical bytes independently creates a new origin. Starting
at an already opened child also differs from traversing to that child
from its parent. This conservative test assumes the ordinary immutable
reader contract. Cross-document field aliases, registry inheritance and
persistent field identity remain open under [WD-005 and WD-006](WIRE-DECISIONS-OPEN.md).

## Cost, safety and lifetime

Direct lookup uses parsed metadata. It can succeed when later validation
of a payload fails. Call `validate_all()` separately when the whole
document must be valid. Opening a section uses the ordinary logical
reader, including required key and authentication checks, framing and
any configured indexes. It can read and retain the complete decrypted
child. An error opening a child preserves the section route. An encrypted
boundary reports the start of the stored section.

The binding shares the leaf reader state. Its parent links retain the
route, parsed metadata and any backing resources. The binding owns no
copy of the selector or section span. Pointers and string views obtained
from it borrow from that retained state. Keep a binding alive while
using them. Borrowed input must remain valid while reading the source.
The metadata accessors work after the original reader and input are gone.

Each section hop and the final scope cost one unit of max_canonical_work.
ID lookup uses the registry index. Name lookup charges one plus the name
length per declaration and scans all entries to check uniqueness. Schema
lookup spends one per visited column. Each operation shares a reader
allocation budget across child opens. The operation context checks
cancellation, work, live allocation and recursion limits. Container depth
limits apply at each open. Comparison walks at most the route length.

## Evidence

Core `ea2013abf29bbf6556029bf613e937eee95321643bde068f547f00d3ab7c4444`
includes [document.hpp](../include/ddm/document.hpp) and
[document.cpp](../src/document.cpp) from `da7b32c`. The first public
consumer failed against the previous installation because DocumentReader
lacked bind_field.

The [specification](https://github.com/YoungLionOrganization/ddm-spec/tree/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0)
defines record descriptors in BOOTSTRAP-DRAFT.md and local registries
and dynamic declarations in FORMAT-1.1.md. The assertions below are local
to [field_binding.cpp](../tests/field_binding.cpp) and use
[independent fixture bytes](https://github.com/YoungLionOrganization/ddm-conformance/tree/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures)
and explicit variations.

| Input | Result |
| --- | --- |
| nested-values.md, list-registry.md | Nested-only u bound to UINT field 2, and s to STRING field 5. Duplicate names failed. A bad final BOOL failed full validation while declaration lookup succeeded. |
| schema-defaults.md, schema-dynamic.md | Schema 1 revision 2 kept the default UINT 42 without filling the missing row. Dynamic column 4 returned no concrete storage type. |
| type-registry.md | Local 300 resolved to UINT with namespace org.test, registry revision 7 and type revision 3. Names survived source destruction. |
| complete-layouts.md | Mixed child 0 resolved field a. The 1.0 container exposed UINT field 1 only in section 1. An opaque child failed explicitly. |
| Two nested copies with different field types | Routes [8,1] and [9,1] distinguished equal field numbers. A bad child magic at offset 145 failed with both section IDs while the other route remained usable. |
| container-encrypted.md | The empty authenticated child gave absence. Corruption failed authentication. Missing keys and unavailable providers failed before returning metadata. |
| Limits | A unique name needed seven work units and failed at six. Depth, schema scan, allocation and cancellation limits stopped lookup. Live allocation returned to baseline after release, absence and budget failure. |

### Reproduction

On Linux x86-64 GCC 14.2 syntax checks and Clang 19.1.7 object
compilation passed on src/document.cpp and tests/field_binding.cpp with
`-std=c++20 -Wall -Wextra -Wconversion -Werror -Iinclude`. The Make
test passed from a clean archive. With DDM_ENABLE_SANITIZERS and
DDM_WITH_OPENSSL enabled all nine focused ASan/UBSan tests passed.

```sh
make test-field-binding DDM_WITH_OPENSSL=1 CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
ctest --test-dir "$sanitized" -R '^(field-binding|typed-path|view|nested-arithmetic|document|ordered-delta|numeric|publication|revisions)$' --output-on-failure
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
using the revisions above. Both Release builds passed 33 CTests with
mapping, OpenSSL, Deflate and Zstd enabled together or disabled together.
The example linked against DDM::Core from each installation. Calling
bind_a on the container array from field_binding.cpp returned UINT
field 1 in both builds.

Each prefix also passed all 19 installed consumer tests, including
installed_field_binding. Provider-verified reports recorded 397 passes
per configuration with zero failures, errors or untested cases. The
manifest pins ddm-spec
`54794b8c401d15a8049cd33d59e1c215915940d66041fa10e52fe4c601215eaf`.
Both cited format documents match the reviewed spec revision. Large
Blob checks passed 35 cases with one and four workers per configuration.
These independent runs cover format regressions. The new declaration
API is exercised directly by the local controls above.
