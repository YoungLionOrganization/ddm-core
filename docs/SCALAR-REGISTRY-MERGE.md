# Merging scalar registries (DDM-99, 4.1.7.2.2)

Use `merge_standard_types` to combine a complete donor type table with
a destination and optionally import selected fields. Both inputs must
be StandardDDM 1.1 field roots with at least two bytes for TYPE. Both
remain unchanged. The result holds a new document or a DocumentError.

## Example

In the first two type-registry.md fixtures, Count (local ID 300) and
Total (400) share a namespace, stable type ID, type revision and UINT
base. Field 1 already exists in the destination. Reuse type 300 and
copy the donor's field 1 into a new field 2.

```cpp
#include <ddm/writer.hpp>
#include <array>

auto import_count(std::span<const std::byte> destination,
                  std::span<const std::byte> donor,
                  ddm::TypeRegistryIdentity expected_destination,
                  ddm::TypeRegistryIdentity expected_donor,
                  ddm::TypeRegistryIdentity target) {
    constexpr std::array types{ddm::TypeIdMapping{400, 300}};
    constexpr std::array fields{ddm::ScalarFieldImport{1, 2}};
    return ddm::merge_standard_types(destination, donor,
        {expected_destination, expected_donor, target, types, fields});
}
```

The existing type keeps its display name Count. Both fields are named
c, so look them up by ID. Field 1 keeps its two-byte magnitude and
field 2 keeps the donor's one-byte magnitude. The declaration supplies
TYPE for each field. The writer copies no extra discriminator.

## Choosing mappings

- Pass the expected registry ID and revision from each snapshot.
  For an absent destination table pass `std::nullopt`. Supply a
  nonzero target ID and positive revision. An existing destination
  keeps its registry ID. The caller chooses revisions and controls
  publication. These checks cover the supplied registry metadata only.
- Specify every donor type once in increasing donor ID order. Destination
  IDs can be in any order from 256 through 65,535. A free slot receives
  the donor definition with its new local number. For an occupied slot
  the namespace, stable ID, type revision and scalar base must match.
  If a matching identity already exists, point to that exact slot.
  For example, the third fixture uses org.other with local ID 300.
  Give it a free ID when combining it with org.test's Count.
- Omit the field list for a type-only merge. Otherwise select present
  fields in increasing donor ID order and assign distinct, fresh target
  field IDs. New fields follow the old ones in request order. Names
  and value bytes survive, including empty payloads. An absent value
  fails the whole request. Keep input buffers and both mapping arrays
  stable throughout the call.
- The donor table must contain only scalar definitions with bases
  BOOLEAN through DURATION. Select only statically declared custom
  scalars. DECIMAL embeds two lengths, so copying it requires equal
  LENGTH_WIDTH. Other scalar payloads can cross length widths if the
  destination slots fit. No widths grow automatically.

## Failure and resource behavior

The writer validates both documents, including unselected values. It
indexes donor field extents when importing values and retains their
views during the edit. The donor must have a required 0x0002 table
and no opaque features. The destination keeps unrelated optional
envelopes in order. An optional destination 0x0002 blocks creation.
The shared [declaration writer](TYPE-DECLARATIONS.md) checks the
combined table and validates the entire candidate before returning it.

Stale registry metadata or an incompatible occupied type yields
`conflict`. Invalid mapping structure, duplicate definitions or field
IDs fail validation. A late failure returns no partial result. Limits
apply to both inputs and the result. The default output cap is 64 MiB.
Each validation has its own ReadLimits allowance. Supply a common
OperationContext for cumulative work, allocation and output budgets
and cancellation. Failed attempts may consume work. Only successful
output is charged and the returned vector belongs to the caller.

Mappings are call arguments. Nothing persists a mapping or establishes
inheritance, aliases or retirement. Compound donor types and schema
declarations remain outside this operation under 4.1.7.2 and
[WD-005 and WD-006](WIRE-DECISIONS-OPEN.md).

## Evidence

Core `d75e26f541e809f5423a786b9511e0efe93541482a0f2f8ef281676c2051a670`
includes the [installed API](../include/ddm/writer.hpp) and
[shared writer](../src/profile_writer.cpp) from `f377932`. The initial
C++20 test against the previous installation failed to compile because
TypeIdMapping was undeclared.

The [reviewed specification](https://github.com/YoungLionOrganization/ddm-spec/tree/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0)
covers BOOTSTRAP-DRAFT.md field framing and FORMAT-1.1.md envelopes,
DECIMAL and local type registries. The [API tests](../tests/type_merge.cpp)
use all three type-registry.md documents, feature-envelopes.md and
list-registry.md from the [independent fixtures](https://github.com/YoungLionOrganization/ddm-conformance/tree/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures).
The merge expectations and modified documents are local test data.

| Test | Observed result |
| --- | --- |
| creation, equivalent, distinct | Creating a registry reproduced the first fixture. Mapping 400 to 300 reused Count. Mapping org.other's 300 to 256 preserved both identities. Whole files matched the expected bytes. |
| batch | Reversed target order yielded a sorted table. Mixed reuse and addition kept the target names. A type-only merge preserved the original frames. |
| invalid_maps | Missing, extra, unordered and conflicting mappings, incompatible INT and UINT bases, duplicate identities and stale registry expectations failed. |
| values | Empty BYTES survived. Absent, built-in and dynamic fields, compound tables and ID overflow failed. A UINT crossed length widths. DECIMAL required equal widths. |
| metadata | Optional destination data survived creation and revision changes. Opaque donor data, an optional table collision, unknown required metadata and a list root failed. An invalid final unselected STRING blocked the import. |
| budgets | Exact output passed. One byte less, file, value, header, field, validation, work and allocation limits failed. A late field collision and cancellation left no new output charge or live temporary allocation. |

### Reproduction

GCC 14.2 syntax checks and Clang 19.1.7 object compilation passed on
Linux x86-64 with `-std=c++20 -Wall -Wextra -Wconversion -Werror -Iinclude`
for src/profile_writer.cpp and tests/type_merge.cpp. The Make target
passed in a clean archive. With DDM_ENABLE_SANITIZERS and DDM_WITH_OPENSSL
enabled, all 13 selected ASan/UBSan tests passed.

```sh
make test-type-merge DDM_WITH_OPENSSL=1 CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
ctest --test-dir "$sanitized" -R '^(type-merge|type-declaration|registry-removal|registry-edit|field-binding|typed-path|view|nested-arithmetic|document|ordered-delta|numeric|publication|revisions)$' --output-on-failure
python3 scripts/release.py readiness --corpus ../ddm-conformance/fixtures/cases.json
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
at the pinned revisions above. With mapping, OpenSSL, Deflate and Zstd
enabled together and disabled together, each build passed 37 CTests
and 23 installed consumer tests including installed_type_merge. The
example linked against each installed DDM::Core. With the first two
fixtures, both expected revisions set to 7 and target revision 8,
it returned two fields, with field 2 bound to Count at ID 300.

Both independent reports recorded 397 passes, zero failures, zero
errors and zero untested cases. Large Blob checks passed 35 cases
with one and four workers in each configuration. These runs cover
wire regressions. The local API tests exercise the merge operation.
The corpus pins ddm-spec
`54794b8c401d15a8049cd33d59e1c215915940d66041fa10e52fe4c601215eaf`.
Both cited format documents match the reviewed revision. Readiness
returned `candidate`. No release was published.
