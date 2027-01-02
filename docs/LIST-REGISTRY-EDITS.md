# Editing a list field registry (DDM-96, 4.1.7.3)

Use `edit_list_registry` to rename existing field IDs or append new
declarations in a StandardDDM or PackedDDM 1.1 list. A RECORD can use
these fields anywhere in the list. The writer keeps the entire list body
byte for byte, including its layout, count, offsets and payload padding.
For StandardDDM field roots use `edit_standard_fields`. Schema record
descriptors and 1.0 inputs are outside this list operation.

## Example

In the list-registry fixture, field 5 is a STRING named s and field 9
is a UINT named n. Change s to str and declare an unused BOOL field 7.

```cpp
#include <ddm/writer.hpp>
#include <array>

auto revise(std::span<const std::byte> source) {
    constexpr std::array additions{ddm::FieldDefinition{7, "b", ddm::ValueType::boolean}};
    constexpr std::array names{ddm::FieldRename{5, "str"}};
    return ddm::edit_list_registry(source, additions, names);
}
```

Check the returned variant for `DocumentError`. Success gives a new
byte vector. Open that vector and use [bind_field](FIELD-BINDINGS.md)
to inspect the new declaration. The RECORD still contains only the
original two fields. Adding a declaration never inserts a stored value.

## Preservation rules

- The source must validate before an edit. A new declaration cannot
  legitimize an undeclared field already present in a RECORD.
- The same ID can be renamed once per batch. It must exist in the
  input. Existing types, IDs and positions stay fixed. Declarations
  follow in request order. IDs must be unique, names valid UTF-8 and
  custom types present in the required local type registry.
- The writer replaces the required 0x0001 descriptor in place in the
  envelope sequence. Its length and the total header length may change.
  All other envelopes retain their order, flags and payloads. When
  0x0001 is absent, the writer appends a new required descriptor after
  existing envelopes. An optional 0x0001 is opaque and occupies that
  ID. A nonempty edit in this case returns unsupported_feature.
- An empty batch validates the source and returns an identical copy.
  Unsupported required features fail even on this path. No operation
  promotes an optional 0x0002 to a type registry.
- Widths stay fixed. A name, count, ID or type that exceeds its slot
  returns invalid_width. The header must fit both the 65,535-byte
  format ceiling and the caller's header limit.

## Cost and failure behavior

The operation validates the source, stages declaration views and rename
flags, writes the new header and copies the body once to the result.
It opens and fully validates the new document before returning it.
Validation can decode values and consume additional resources. An empty
batch skips the second validation because its bytes are unchanged.
The caller keeps source and name storage valid and unchanged through
the call. No staged data is returned on failure.

The output ceiling defaults to 64 MiB. The reader's file, header,
field and validation limits still apply. Pass an operation context in
ReadLimits for cumulative work, allocation and output accounting and
cancellation. Validation of both documents uses this context. A failed
edit can consume work, with no successful output charge. The returned
vector belongs to the caller after the operation ends.

Scope creation and retirement, aliases, schema merging and cross-document
identity remain separate under [WD-005 and WD-006](WIRE-DECISIONS-OPEN.md).
This operation uses existing wire grammar.

## Evidence

Core `13f14776d8ed423fa83c98579e83e2c533f57e2fa1c606bd6dda77017a28ae41`
includes [the public API](../include/ddm/writer.hpp) and
[shared registry encoder](../src/profile_writer.cpp) from `e2ba201`.
The initial test failed to compile with the previous installed writer
header because edit_list_registry was undeclared.

The [format documents](https://github.com/YoungLionOrganization/ddm-spec/tree/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0)
are BOOTSTRAP-DRAFT.md and FORMAT-1.1.md (feature envelopes, list-root
field registry and document-local custom types).
[registry_edit.cpp](../tests/registry_edit.cpp) contains local assertions
on [independent inputs](https://github.com/YoungLionOrganization/ddm-conformance/tree/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures)
and explicit variations. Expected complete files are prepared from
literal bytes without using a Core encoder.

| Control | Observed result |
| --- | --- |
| list-registry.md with feature-envelopes.md and an opaque 0x0002 | A rename and two additions grew the header from 51 to 61 bytes. Every byte matched. The shorter rename restored the original name. Lookup found str and field 7. |
| complete-layouts.md variable-width Packed list | The 1.0 input was rejected. In a local 1.1 variant two declarations grew the header from 17 to 34 bytes and preserved the full list. Optional 0x0001 survived an empty batch and blocked a conflicting edit. |
| type-registry.md | A local list using the original type table accepted custom ID 300 with UINT base and rejected 301. The original field-root writer preserved the inserted opaque envelope and custom type table through a rename. |
| Invalid inputs | Unknown required features, bad descriptor versions, duplicate IDs, invalid UTF-8, missing and repeated rename targets, invalid final STRING and undeclared RECORD member failed. Schema input from schema-dynamic.md was rejected. |
| Bounds | A 65,503-byte name filled a 65,535-byte header. One more byte failed. One-byte slots rejected ID 256, 256 declarations and a 256-byte name. Exact output and header limits passed, smaller limits failed. |
| Operation context | Cancellation and work, live allocation and output limits failed as expected. Successful output was charged once. Live allocation returned to zero. |

### Reproduction

On Linux x86-64 GCC 14.2 syntax checks and Clang 19.1.7 object
compilation passed with `-std=c++20 -Wall -Wextra -Wconversion -Werror -Iinclude`
on src/profile_writer.cpp and tests/registry_edit.cpp. The focused Make
target passed in a clean archive. With DDM_ENABLE_SANITIZERS and
DDM_WITH_OPENSSL enabled, all ten ASan/UBSan tests below passed.

```sh
make test-registry-edit DDM_WITH_OPENSSL=1 CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
ctest --test-dir "$sanitized" -R '^(registry-edit|field-binding|typed-path|view|nested-arithmetic|document|ordered-delta|numeric|publication|revisions)$' --output-on-failure
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
at the revisions above. Both Release builds passed 34 CTests with
mapping, OpenSSL, Deflate and Zstd enabled together or disabled together.
The example linked against each installed DDM::Core. On the registered
array from registry_edit.cpp, revise returned a valid document with a
40-byte header, field 5 named str and field 7 declared as BOOL.

Both installations passed all 20 consumer tests, including
installed_registry_edit. Provider-verified reports each recorded
397 passes, zero failures, zero errors and zero untested cases.
The corpus pins ddm-spec
`54794b8c401d15a8049cd33d59e1c215915940d66041fa10e52fe4c601215eaf`.
The two cited format documents match the reviewed spec revision.
Large Blob checks passed 35 cases with one and four workers in each
configuration. These runs cover format regressions. The new operation
is exercised by the local registry edit tests above.
