# DDM-05 · Catalog migration

The assignment is preserved at 1d2f566. The implementation and Linux
measurements below use ddm-core
`f7cb1ea4dfc560f6447a48a7df792012b5f3684882b862ff1db78be8aaaee094`.
The governing inputs are ddm-spec
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
(FORMAT-1.1.md and SCHEMA-CATALOG-1.md) and ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.
The wire grammar and the 397-case corpus are unchanged.

## Using an installed DDM::Core

Pass an immutable source and a trusted catalog directory containing a
published layout. The four numbers select schema 7 revision 2 and
physical layout 8 revision 1. Use a fresh destination in a trusted directory.

```cpp
#include <ddm/schema.hpp>

ddm::DocumentResult<ddm::SchemaMigrationReport> upgrade(
    const std::filesystem::path& input, const std::filesystem::path& catalog,
    const std::filesystem::path& output) {
    const ddm::SchemaCatalogKey key{{7,2},8,1};
    ddm::SchemaMigrationOptions options;
    options.limits.context = ddm::OperationContext::create();
    options.max_bytes = 4 << 20;
    auto preview = ddm::preview_schema_file(input, catalog, key, options);
    if (auto error = std::get_if<ddm::DocumentError>(&preview)) return *error;
    return ddm::migrate_schema_file(input, catalog, key, output, options);
}
```

For descriptor inspection use `open_schema_layout` and pass its reader as
the second argument of `compare_schema_layouts`. Check for an error and an
empty optional first. The file APIs report a missing key as
`constraint_violation`. Lookup checks both identities against the catalog
contents and requires an empty descriptor. A populated target is invalid.

### 4.2.7.1 · Identity

The move-only plan owns its sorted field list and allocation lease. Inspect
source and target shapes separately. An absent side indicates an addition
or removal. Compare zero-based positions, declared types, widths, optional,
nullable, default and overflow flags alongside modes and metadata widths.
A change to default encoding can preserve meaning, e.g. a wider dynamic TYPE.
Catalog 1 has no name or alias mapping. Changing an ID produces a removal
and addition. Execution refuses removal and requires the same schema ID
and a newer revision. Only conversion establishes whether the values fit.

### 4.2.7.2–3 · Conversion and cost

Both file calls open current inputs and run the same in-memory migration
in src/schema.cpp. Preview performs no staging. Its report counts rows,
fields, missing cells, missing cells with defaults and explicit nulls and
gives the exact encoded size. Execution repeats validation after preview.
Keep inputs immutable throughout each invocation. There is no lock across
calls or atomic update of multiple files.

The contextual encoder rewrites supported built-in framing and defaults.
The tests include tuple/DECIMAL, MAP, LIST, SET and dynamic values across
one- and two-byte metadata, with presence to hybrid placement. Unsafe
narrowing and incompatible defaults fail. Optional envelopes are preserved
in compatible contexts. Changing widths with opaque features is unsupported.
The standalone path rejects registries and feature-bearing target descriptors.
Registry-dependent RECORD values and REFERENCE targets needing a parent
container cannot be remapped here. WD-006, WD-009 and WD-027 remain open.

The default catalog cap is 4 MiB. The 64 MiB migration limit bounds
individual buffers and intermediate tables. Configure ReadLimits for input
and index bounds. An unset checkpoint interval becomes one for row scans.
Use a shared OperationContext for aggregate limits and cancellation.
Plans, retained conversion tables, candidate bytes and staging consume
budgets during their lifetimes. Work and output charges accumulate across
phases and calls sharing a context. Leave headroom for publication after
preview. Charged live bytes exclude allocator overhead and OS caches.
This path materializes the candidate in memory.

### 4.2.7.4 · Verification and commit

src/schema_migration.cpp reopens the candidate while converted rows are
live. It compares the ordered descriptor, defaults, features, raw cells and
resolved values. Set constraints and relations to spans valid through the
call. Rules apply to raw fields unless resolve_defaults is true. Undeclared
fields are rejected even with zero rows. Inspect DocumentError.field_id and
path.logical_index for applicable field and zero-based row diagnostics.

[DDM-04 publication](PUBLICATION.md) validates staging and creates the file
once. Existing paths, including the source, are protected. Correct a
pre-publication error before retrying. With durable enabled Windows returns
unsupported_feature. On POSIX durability_uncertain can mean a visible
commit after failed directory sync. Inspect the destination before any
recovery action. Never automatically retry or remove it.

## 4.2.8 · Reproduction and observations

[tests/schema_migration.cpp](../tests/schema_migration.cpp) pins literal
examples from complete-layouts.md, schema-revisions.md and schema-catalog.md.
The 39-byte mode 6 input becomes a 44-byte mode 7 file with reordered
fields, widened UINT and an optional addition. The zero-row descriptor
uses the first 34 target bytes with count cleared. The separate 165-byte
catalog exercises key validation. A disposable installed consumer with
only the last expected byte changed from 0 to 1 failed at
`independent revision 2 bytes` before creating its test directory.
Locally constructed negatives cover malformed data, stale preview, loss,
second-row rule failure, duplicate publication, staging limits and
cancellation. These checks leave nested registry remapping open.

On Linux x86-64 GCC 14.2 run twice with separate fresh directories, once
with ON and once with OFF.

```sh
flag=ON
root=$(mktemp -d)
cmake -S . -B "$root/build" -DCMAKE_BUILD_TYPE=Release \
  -DDDM_WITH_OPENSSL=$flag -DDDM_WITH_ZSTD=$flag -DDDM_WITH_DEFLATE=$flag -DDDM_ENABLE_MMAP=$flag
cmake --build "$root/build" -j4
ctest --test-dir "$root/build" --output-on-failure
cmake --install "$root/build" --prefix "$root/pkg"
cmake -S tests/consumer -B "$root/client" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$root/pkg"
cmake --build "$root/client" -j3
ctest --test-dir "$root/client" --output-on-failure
"$root/build/ddm-test-schema-migration" "$root/scale" 16384
```

Each configuration passed 15/15 CTests and 2/2 installed consumer tests.
The larger run used the enabled build, interval 4, 4 MiB migration cap
and 8 MiB live budget. For 16,384 rows the input occupied 114,731 bytes,
output 147,499 bytes, peak charge 1,860,843 bytes and work 286,735 units.
Feature 610 survived. Live and temporary charges returned to zero.

In the pinned conformance checkout build tools/adapter against each
install with DDM_BLOB_CASES, DDM_LAZY_CASES and DDM_MAPPED_CASES enabled.
Run tools/run_vectors.py --verify-providers with the installed ddm-inspect
and adapter, tools/lazy_cases.py and tools/mapped_cases.py with their
adapters and tools/blob_cases.py --large with the Blob adapter. Supply the
above core and corpus revisions to revisioned reports and --openssl --zstd
--deflate to provider checks for ON only. Each passed 397 scenarios with
zero skips, 19 lazy checks, 19 checks per mapped/buffered mode and 35 Blob
cases at each of one and four workers. OFF exercises buffered fallback.
