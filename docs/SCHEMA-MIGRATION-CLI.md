# DDM-83 · Migrate a file through a catalog (13.3.5.1)

Use `schema-migrate` to check a compatible revision change before
creating a fresh snapshot. For example, start with a SchemaDDM 1.1
file for schema 23 revision 3. Put the validated catalog entry
`schema-23-4-8-1.ddm` in a trusted directory named `catalog`.

```sh
ddm-inspect schema-migrate v3.ddm catalog 23 4 8 1 --dry-run
ddm-inspect schema-migrate v3.ddm catalog 23 4 8 1 --output v4.ddm
ddm-inspect schema v4.ddm
```

The numbers select the target logical schema ID, logical revision,
physical layout ID and physical revision in that order. Use unsigned
decimal integers. Both physical numbers must be positive. The schema
ID must match the input and the logical revision must increase.
A matching filename alone is insufficient. The reader verifies both
catalog sections and the embedded empty descriptor.

## Choosing an action

- `--dry-run` runs conversion and candidate verification in memory.
  It never stages a file. Unlike the [growth estimate](SCHEMA-INSPECTION.md),
  it checks whether the actual target representation can be built.
- `--output NEW_FILE` opens the current inputs and repeats all checks
  independently of any previous preview. It publishes through the
  fresh snapshot API. An existing path fails, even if it is the source.
  Prefix a filename beginning with two hyphens with `./`.

Keep source and catalog files stable during each call. Use a trusted
output directory. A preview reserves neither a destination nor a
particular version of the inputs. The command uses ordinary snapshot
publication without a durability guarantee. See [catalog migration](SCHEMA-MIGRATION.md)
for the supported conversions and [publication](PUBLICATION.md) for
filesystem requirements. The CLI supplies no extra constraints, keys
or external resolvers.

Append `--max-bytes N` to either action to reduce the 64 MiB migration
limit. The accepted range is 1 through 67108864. This bounds the
migration tables and candidate encoding. A small output can still
require larger intermediate tables. The catalog entry limit stays at
4 MiB. A single operation context limits charged input to 1 GiB, live
allocation to 256 MiB and work to 268435456 units. Repeated reads count.
These are operation counters, not a bound on process memory.

## Reading the result

Exit 0 emits one JSON object. The following example uses the one-row
input from the CLI test, formatted for readability.

```json
{
  "published": false,
  "source": {"id": 23, "revision": 3, "mode": 5},
  "target": {"id": 23, "revision": 4, "mode": 5, "layout_id": 8, "layout_revision": 1},
  "metadata_widths_changed": false,
  "rows": 1,
  "source_bytes": 26,
  "target_bytes": 26,
  "retained_fields": 1,
  "added_fields": 0,
  "missing_cells": 0,
  "missing_with_default": 0,
  "explicit_nulls": 0
}
```

Only a successful write reports `published: true`. Field counts refer
to descriptors. Cell counts describe stored target states across rows.
Missing cells with a default form a subset of missing cells. Explicit
nulls never take the default. Use an integer-preserving JSON reader.

Usage errors exit 2 before opening either input. Library failures exit
1 and print the diagnostic on standard error without a JSON report.
For example, a missing catalog entry yields `constraint_violation`
and an existing destination yields `destination_exists`.

## Evidence

- ddm-core `0315af7740e9c800b0632703da5ff1afb17dabb38e2cd011e8fcd859d28a881c`
- ddm-spec SCHEMA-CATALOG-1.md and FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-catalog.md and schema-defaults.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The initial tests/inspect.py preview returned usage exit 2 on the old
executable. tools/ddm-inspect.cpp now selects preview_schema_file or
migrate_schema_file in src/schema_migration.cpp once per invocation.

The first test uses the independent catalog and a derived revision 3
input. The exact 26-byte target contained UINT 42. The second uses
the independent mode 7 source with a derived revision 3 catalog.
It changes metadata widths and adds optional BOOL 9. The two target
rows contained three missing cells, one with a default, and one
explicit null. The tests compare exact bytes and JSON and check raw
and resolved values. Directory snapshots verify no writes on preview,
syntax errors, exhausted budgets, missing or mismatched keys, revision
conflicts, invalidated inputs and destination collisions.

On Linux x86-64, GCC 14 syntax checking and Clang 19 object compilation
passed for tools/ddm-inspect.cpp with -std=c++20 -Wall -Wextra
-Wconversion -Werror -Iinclude. The Makefile build from a clean
archive and the ASan/UBSan build with DDM_ENABLE_SANITIZERS=ON passed
the following checks in their respective trees.

```sh
make test-inspect CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
ctest --test-dir "$sanitized" -R '^inspect$' --output-on-failure
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
using the core revision above. With mapping, OpenSSL, Deflate and Zstd
enabled together and disabled together, each build passed 29 CTests,
15 installed consumer tests and 397 independent cases with no failures,
errors or untested cases. Large Blob checks passed 35 cases with one
and four workers in each configuration. These are regression checks.

Both installations passed python3 tests/inspect.py "$prefix/bin/ddm-inspect".
The provider-enabled installation also ran the three example commands
above. The preview matched the documented JSON, publication changed
only the published flag and inspection reported revision 4.
