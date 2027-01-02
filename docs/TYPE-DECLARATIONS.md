# Declaring custom types and fields together (DDM-98, 4.1.7.2.1)

Use `declare_standard_types` to add local types to an existing StandardDDM
1.1 field root. You can include the first fields using those types in
the same call. The result is a new byte vector or a `DocumentError`.
No intermediate document is returned.

## Example

Start with a field root that has no type registry, a TYPE width of at
least two bytes and no field 1. Supply a nonzero registry identity with
a positive revision and a nonzero stable type identity. This example
stores 42 as a two-byte UINT under the local type 300.

```cpp
#include <ddm/writer.hpp>
#include <array>

auto add_count(std::span<const std::byte> source,
               ddm::TypeRegistryIdentity target,
               ddm::StableTypeIdentity stable) {
    const std::array types{ddm::TypeDefinition{
        300, stable, 3, ddm::ValueType::unsigned_integer, "org.test", "Count"}};
    const std::array value{std::byte{42}, std::byte{0}};
    const std::array fields{ddm::StandardField{
        1, "c", static_cast<ddm::ValueType>(300), value}};
    return ddm::declare_standard_types(source, std::nullopt, target, types, fields);
}
```

Keep the source, names, definition arrays and payloads stable through
the call. Inspect the returned variant before switching readers. A
field payload uses the original document's widths and the registered
base type's encoding. Its frame contains ID, length and value. The
header supplies its type. The padded magnitude above survives unchanged.

## Extending a table

Pass the expected source registry identity and revision as the second
argument. For example, use the `type_registry()` result from the reader
whose declarations you inspected. Supply the same registry ID and your
chosen positive target revision as the third argument. Absence, a
different registry ID or a stale expected revision causes `conflict`
when the expectation and source disagree. This comparison covers only
the registry metadata in the supplied bytes. It cannot detect concurrent
writes to an external file or distinguish snapshots with identical
registry metadata. The caller manages revision policy and publication.

Supply one or more new definitions ordered by increasing local ID
(256 through 65,535). New IDs can precede, follow or fall between
existing ones. A local ID collision or a second occurrence of the same
namespace, stable type ID and type revision fails, even with a different
display name. The writer never chooses a replacement ID. Omit the fields
argument to add types without storing values.

Fields must have fresh IDs. The writer appends declarations and frames
in the supplied order. A new RECORD may refer to another new field that
appears later in the same call. The reader validates the complete input
before the edit, so a missing source declaration cannot be repaired by
an addition. It validates the complete candidate before returning it.

## Preservation and limits

A required 0x0002 envelope stays in its existing position. A new one
follows all other envelopes. An optional 0x0002 is opaque and blocks
creation. Other optional envelopes retain their content and order.
Unsupported required features fail. No existing field is retyped and
no width is changed. List roots, schema layouts and 1.0 files are
outside this operation.

The 64 MiB default output ceiling can be overridden. ReadLimits applies
to both documents. Validation limits apply per pass. The 65,535-byte
header ceiling and configured field and header limits bound staging.
The writer merges the ordered definition arrays, encodes one table and
copies existing frames verbatim. An OperationContext in ReadLimits
tracks cumulative work, allocation and cancellation across the call.
Failed edits can consume work. Only a successful result consumes output
budget. The caller owns the returned storage.

Schema declaration and registry merging remain open in 4.1.7.2.
This operation adds no wire rules for scope, aliasing or retirement
under [WD-005 or WD-006](WIRE-DECISIONS-OPEN.md).

## Evidence

Core `1673cf0a658c3ebd21aca91cbf6c5579d4c4b8589408ceced287c8c31ae90c0e`
contains the [API](../include/ddm/writer.hpp), [writer](../src/profile_writer.cpp)
and [shared type encoder](../src/document.cpp) from `c9ab649`.
The initial C++20 call failed to compile against the previous installed
header because declare_standard_types was undeclared.

The reviewed [specification](https://github.com/YoungLionOrganization/ddm-spec/tree/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0)
defines field framing in BOOTSTRAP-DRAFT.md and the local type table
and feature envelopes in FORMAT-1.1.md.
[Native and installed tests](../tests/type_declaration.cpp) use
[these pinned fixture bytes](https://github.com/YoungLionOrganization/ddm-conformance/tree/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures)
with local variations and hand-built expectations.

| Check | Observed result |
| --- | --- |
| create | An empty 1.1 root plus Count and field 1 reproduced the entire first type-registry.md file. The binding resolved to local ID 300 and UINT storage. |
| extend | IDs 256 and 401 surrounded 300. Revision 8 retained the old padded frame. A new RECORD resolved its BOOL member declared later in the batch. |
| metadata | A feature-envelopes.md variation retained opaque bytes before and after the table through a type-only addition. An optional 0x0002 blocked creation. |
| conflicts | Missing and stale expectations, registry replacement, duplicate IDs and identity collisions failed. A different type revision succeeded. Inputs based on list-registry.md and schema-dynamic.md failed as unsupported. |
| invalid | Invalid identities, bases, UTF-8, oversized names, duplicate fields, missing members, invalid BOOL and one-byte slot overflow all failed. |
| header_limit and limits | A 65,535-byte header passed and one more byte failed. Exact output passed. A one-byte deficit, exhausted budgets and cancellation failed. Context accounting returned to zero live bytes on success and failure. |

### Reproduction

On Linux x86-64, GCC 14.2 syntax checks and Clang 19.1.7 object
compilation passed with `-std=c++20 -Wall -Wextra -Wconversion -Werror -Iinclude`
on src/document.cpp, src/profile_writer.cpp and tests/type_declaration.cpp.
The Make target passed in a clean archive. With DDM_ENABLE_SANITIZERS
and DDM_WITH_OPENSSL enabled all 12 selected ASan/UBSan tests passed.

```sh
make test-type-declaration DDM_WITH_OPENSSL=1 CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
ctest --test-dir "$sanitized" -R '^(type-declaration|registry-removal|registry-edit|field-binding|typed-path|view|nested-arithmetic|document|ordered-delta|numeric|publication|revisions)$' --output-on-failure
python3 scripts/release.py readiness --corpus ../ddm-conformance/fixtures/cases.json
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
at the pinned revisions above. With mapping, OpenSSL, Deflate and Zstd
enabled together and disabled together, each build passed 36 CTests
and 22 installed consumer tests, including installed_type_declaration.
The example linked against each installed DDM::Core. Using blank,
catalog and identity(0) from type_declaration.cpp reproduced the
independent Count example in each configuration.

Each independent report recorded 397 passes with zero failures, errors
or untested cases. Large Blob checks passed 35 cases with one and four
workers in each configuration. These checks cover wire regressions.
The local tests exercise this API directly. The corpus pins ddm-spec
`54794b8c401d15a8049cd33d59e1c215915940d66041fa10e52fe4c601215eaf`.
Both cited format documents match the reviewed revision. Readiness
returned `candidate`. No release was published.
