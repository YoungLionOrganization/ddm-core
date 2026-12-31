# DDM-69 · Edit a list and select its final layout (6.2.7)

Use `mutate_standard_list_as` to change layout in the same operation
as a logical edit. For example, a fixed list of three-byte unsigned
integers cannot retain its stride after appending a four-byte value.

```cpp
#include <ddm/writer.hpp>
#include <array>

auto append_wide(std::span<const std::byte> source) {
    const std::array value{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};
    const std::array edits{ddm::ListMutation{ddm::ListMutationKind::append,
        0, 0, {ddm::ValueType::unsigned_integer, value}}};
    return ddm::mutate_standard_list_as(source, edits,
        ddm::SequenceLayout::variable, {4096, 1024});
}
```

Keep the input and edit spans alive through the call. The result owns
the completed document or reports a DocumentError. Atomicity covers
the returned bytes. Publishing to a file is a separate operation.

## How the target is chosen

The public declarations are in include/ddm/writer.hpp. Both bounded
paths use edit_standard_list in src/profile_writer.cpp. With an explicit
target, the engine validates the entire source, loads the logical items
once, validates incoming values and applies each guard to the result of
the preceding edit. Intermediate items may have different types. Only
the final sequence has to fit the requested layout. The engine charges
one additional work unit per final item for checking representability.
No intermediate document is encoded.

| Standard target | Final requirements |
| --- | --- |
| 0 heterogeneous | Individual types are stored. A typed empty or all-NULL list cannot lose its declaration. |
| 1 variable | One common type, lengths stored per item. |
| 2 fixed | One common type and one positive stride for nonempty input. |
| 3 adaptive | One common type and a positive stride in each block. |
| 4 offsets | One common type with validity bits where needed. Equal offsets may represent either an empty value or NULL. |

The first present item supplies the common type. If there are none,
the source declaration is used when available, otherwise NULL. NULL
alongside a non-NULL type requires mode 0 or 4. An explicit target
overrides per-edit fallback flags. For the existing source layout and
its optional fallback, continue to use mutate_standard_list or
mutate_standard_list_bounded. The new call accepts standalone Standard
sources and targets 0–4. Schema rows, mixed roots and Packed layouts
are outside this edit operation.

The first cap in the example bounds decoded FieldValue storage. The
second bounds final wire bytes. Use ReadLimits and OperationContext for
the remaining limits including work, cancellation and live allocations.
An error releases scratch storage. Cumulative charges persist. The
existing width planner preserves feature order and rejects unsafe
growth in the presence of opaque data. No wire assignments change.

## Verification at c1f4db44582a0567b6b357b12a7d63440157237490d1feb065ca29adf85aa1b2

The client initially failed to compile at the assignment revision
because mutate_standard_list_as was absent. In tests/document.cpp,
test_list_conversion_batch uses the 29-byte variable and 30-byte fixed
vectors from fixtures/standard-list.md. The batch explicitly supplies
the padded UINT 255 and replaces UINT 256 with UINT 65536. All 30 bytes
match. The conversion succeeds at two FieldValue objects plus three
decoded bytes and exactly 30 output bytes. Reducing either cap by one,
exhausting work or cancelling leaves the original bytes unchanged with
zero live allocation charges. A guarded erase can remove a temporary
STRING. A stale guard fails with conflict. Clearing a truncated fixed
list still fails.

test_ordered_list_edits derives ordered feature envelopes from
list-registry.md. The core writer generates inputs for five source
modes. Each of the 25 source/target combinations checks the requested
mode, the first 50 header bytes, two literal record bodies and full
validation. These are local integration tests. Further cases distinguish
NULL from empty STRING, retain typed empty and all-NULL declarations,
and reject unsafe width growth.

## Review of 6.2

| IDs | Implementation and evidence |
| --- | --- |
| 6.2.1–4 | src/document.cpp and src/profile_writer.cpp implement list modes 0–5 and mixed sections. fixtures/standard-writer.md covers empty, single and malformed cases with three-byte metadata. test_standard_mixed_writer checks child access. |
| 6.2.5 | test_list_checkpoints and test_list_visit cover sparse lookup and one-pass traversal. [Earlier measurements](IMPLEMENTATION-STATUS.md#standard-list-coverage-and-traversal-624-625) record access and open costs. |
| 6.2.6 | [Selected-item validation](LIST-SCALAR-PATHS.md) covers registered and dynamic nested data. WD-026 remains open. |
| 6.2.7.1–2 | [Ordered edits](ORDERED-LIST-EDITS.md) and test_list_edit_budgets cover feature handling and shifts. |
| 6.2.7.3–5 | [Expansion and comparison limits](SEQUENCE-BUDGETS.md) and [UINT conversion](BIT-PACKED-SEQUENCES.md) cover repacking. test_sequence_budgets and test_sequence_bits exercise the existing paths. |

The independent references are ddm-spec BOOTSTRAP-DRAFT.md and FORMAT-1.1.md
at `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
and ddm-conformance at
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.

## Local checks

On Linux x86-64, GCC 14.2 syntax checks and Clang 19.1.7 object
compilation passed for src/profile_writer.cpp and tests/document.cpp
with -std=c++20 -Wall -Wextra -Wconversion -Werror -Iinclude.
With DDM_ENABLE_SANITIZERS=ON, ctest -R '^document$' passed under
ASan and UBSan. Repeat the following with separate directories and
flag ON then OFF.

```sh
cmake -S . -B "$build" -DCMAKE_BUILD_TYPE=Release -DDDM_ENABLE_MMAP="$flag" \
  -DDDM_WITH_ZSTD="$flag" -DDDM_WITH_DEFLATE="$flag" -DDDM_WITH_OPENSSL="$flag"
cmake --build "$build"
ctest --test-dir "$build" --output-on-failure
cmake --install "$build" --prefix "$prefix"
cmake -S tests/consumer -B "$consumer" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix"
cmake --build "$consumer"
ctest --test-dir "$consumer" --output-on-failure
```

Both builds passed 29 CTests and 15 installed consumer tests each.
A separate client linked the example against each installed archive
and passed the fixed fixture to append_wide. Both produced a validated
mode 1 list with three elements. In ddm-conformance, build tools/adapter
against each prefix and run tools/run_vectors.py --verify-providers
with --cli pointing to ddm-inspect, --adapter to ddm-conformance-adapter
and --implementation-revision set to the tested core revision. Add
--openssl --deflate --zstd for ON. Each run passed 397 cases with zero
failures, errors or skips. Separate tools/blob_cases.py --large runs
passed 35 cases with one and four workers per configuration.
