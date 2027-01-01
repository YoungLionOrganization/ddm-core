# DDM-73 · Discover overflow in one SchemaDDM block (7.1.8.4)

Use this operation when every overflowing column should move inline
and the caller can bound the resulting increase in fixed slot space.
Use [explicit selection](BATCH-BLOCK-FIT.md) to keep specific tails.

```cpp
#include <ddm/schema.hpp>

constexpr ddm::SchemaGrowthBudget budget{
    .max_capacity = 1024,
    .max_added_slot_bytes = 65536
};

auto fit(const ddm::DocumentReader& reader) {
    return ddm::fit_schema_overflows(reader, budget);
}

auto save(const std::filesystem::path& src, const std::filesystem::path& fresh) {
    return ddm::fit_schema_overflows_file(src, fresh, budget);
}
```

The memory call returns owned bytes or a diagnostic. The file call
returns an empty optional on success. Supply a stable source and a new
destination in a trusted directory. The same snapshot guarantees as
[batch fitting](BATCH-BLOCK-FIT.md) apply, including no overwrite and
the durable option. Directory sync can fail after publication with
durability_uncertain. Windows does not support durable publication.

## Budget calculation

For each column, compare the maximum stored payload length to its
current capacity. Only a positive difference consumes budget. Multiply
that difference by the number of rows, including rows with a missing
field or explicit NULL. Every row reserves the full slot. The maximum
capacity applies only to growing columns. Dynamic payloads include
their type discriminator. An absent cell contributes no payload even
when its resolved default is large.

For example, increasing capacities from 2 and 2 to 3 and 4 across two
rows costs 2 × (1 + 2) = 6 added slot bytes. The old tails occupied
14 bytes, so the final document shrinks by 8 bytes. A budget of 5
still fails. The separate max_bytes and operation context limits
continue to bound rewrite storage and output.

src/schema.cpp builds a plan directly in descriptor order. Extra
planning work and storage are linear in the field count. The existing
conversion tracks maxima as it visits stored cells. Before encoding,
the rewrite compares the row count to remaining budget divided by the
positive increase before multiplying and subtracting. Either policy
limit yields constraint_violation with the first offending field in
descriptor order. An already inline block yields constraint_violation
without a field ID. No partial result is encoded in either case.

The operation buffers converted cells and inherits the reader context
unless another context is supplied. Use reader checkpoints on large
inputs. src/schema_migration.cpp enables them by default for files.
The encoder retains the original metadata widths. A row that no longer
fits its frame can still fail. Only standalone SchemaDDM 1.1 modes 9
and 12 are supported. Persisted policy and catalog transactions remain
outside this operation. WD-009, WD-026 and WD-027 remain open.

## Evidence

- ddm-core `65173d7671c240f265284e7c959c53f11279b81fc1167136595b7b49936f624e`
- ddm-spec FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance fixtures/schema-capacity.md `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

In tests/schema_migration.cpp the batch_fit client initially failed
to compile because fit_schema_overflows was undeclared. The second
independent mode 9 example produced the exact 58 derived bytes in
memory and on disk with one 58-byte output charge. A 57-byte output
limit failed. Short policy budgets failed with zero output and no
live scratch charges. Tests also cover cancellation, invalid offsets,
unsupported layout, a prior reader, collisions and a second attempt
on the fitted block.

The wide_fit same-core control compares a mode 12 result against an
explicit writer and inspects stored and resolved states. Five rows
growing from widths 1, 1, 9 to 5, 3, 9 required 30 bytes. At 29 bytes
field 7 failed. The width 9 column remained unchanged despite a
ceiling of 5. An eight-byte dynamic default did not inflate the slot.

On Linux x86-64, GCC 14 syntax checks and Clang 19 object builds
passed for src/schema.cpp, src/schema_migration.cpp and
tests/schema_migration.cpp with -std=c++20 -Wall -Wextra -Wconversion
-Werror -Iinclude. GCC checked the example above. With
DDM_ENABLE_SANITIZERS=ON, ctest -R '^schema_migration$' passed
under ASan and UBSan. Both Makefile targets passed with

```sh
make -j4 DDM_TEST_DIR="$(mktemp -d)" test-numeric test-schema-migration \
  CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
```

Repeat the [Release and corpus commands](SCHEMA-BLOCK-FIT.md#evidence)
using the tested core revision above. With mapping, OpenSSL, Deflate
and Zstd enabled together and disabled together, each build passed
29 CTests and 15 installed consumer tests. Each independent report
recorded 397 passes with no failures, errors or untested cases.
Large Blob checks passed 35 cases with one and four workers per
configuration. These suites check regressions. The native migration
tests directly exercise the new API.
