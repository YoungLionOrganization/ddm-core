# DDM-67 · Validate a forward field root and extract one scalar

Use `DocumentReader::read_verified_scalar_path` when a StandardDDM
field root is available once and the other values must also be checked.
For the MAP in fixtures/map-set.md, the following call selects the first
value, the one-byte string A. The key occupies slot zero.

```cpp
#include <ddm/document.hpp>
#include <array>

auto read_first_value(std::istream& input, std::ostream& scratch) {
    const std::array<std::uint64_t, 1> path{1};
    ddm::ReadLimits limits;
    limits.max_value_bytes = 4096;
    return ddm::DocumentReader::read_verified_scalar_path(
        input, 45, 1, path, scratch, limits);
}
```

Supply distinct binary streams at the start of the input record and
output extent. The operation does not seek, flush or close them. It
consumes exactly the supplied record size on success. There is no EOF
probe. Check the result before accepting any output.

- A populated optional gives the selected type and payload length.
  An empty scalar still has metadata. DYNAMIC tags are resolved and
  registered scalar IDs stay local to this document.
- An empty optional means the requested field or position was absent
  and the supported root passed validation. Descending through a
  scalar is invalid. A path must end at a supported scalar.
- A DocumentError invalidates **all** output, even when the complete
  selected value has already been written. The input can be partially
  consumed. Use a discardable sink and check final flush before use.

## Scope and cost

The path uses [the same component rules](NESTED-SCALAR-STREAMS.md) as
selective projection. The latter still skips unrelated payloads. This
operation instead checks every sibling using the
[bounded nested validator](NESTED-FIELD-IMPORT.md). Use validate_all
for general document features outside the streaming subset. Existing
restrictions on [registered keys](REGISTERED-STREAMS.md) apply.

src/document.cpp opens one forward cursor and calls validate_fields_impl.
Only the matching field and child receive the output stream. The
identity index uses the same transfer to retain and emit a selected
MAP key or SET member. No replay, separate document copy or temporary
file is required. Plan for work across the entire root, registry and
identity storage, validation bytes and nodes, maximum nesting depth and
a transfer buffer bounded by max_value_bytes and 64 KiB. Large collections
can still exhaust the identity budget. Only selected bytes charge output.

## Verification at 985d4e113d71950d5a65b75b5abe702ea619a11b585af070629355757e46c5da

The existing field grammar is in ddm-spec
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`,
BOOTSTRAP-DRAFT.md and FORMAT-1.1.md (nested values and MAP/SET).
Independent examples use ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.

tests/nested_stream.cpp verified_paths uses map-set.md, nested-values.md
and dynamic-field.md. Changing the last two bytes of map-set.md to
01 00 made the second SET member repeat UINT(1). Both an absent field
and the earlier MAP value request failed at byte 43, field 2. The latter
had already written A. An invalid UTF-8 sibling failed at byte 33 while
selective extraction still returned the preceding UINT. verified_limits
checks six nodes, 15 validation bytes, 29 materialized bytes and one
output byte, then short budgets, cancellation, sink and input failures.
registry_fields checks local IDs 300 and 400.

Linux x86-64 scale command from each Release build directory

```sh
./ddm-test-nested-stream scratch-67 8388608
```

The generated list contains two 8 MiB leaves in 16777266 encoded bytes.
Verified extraction emitted the second leaf in transfers up to 4096
bytes. Operation peak live charges were 6373 bytes with providers and
mapping enabled and 6357 disabled. Live charges returned to zero and
temporary storage peaked at zero. These are operation counters, not RSS.
The ordered tree writer produced 8388737 bytes from both measured and
EOF inputs. Temporary storage peaked at 8388737 and 16777345 bytes
respectively, including the EOF spool.

## Standard field-root review

The following tests cover 6.1 only. List roots remain under 6.2.

| Requirement | Implementation and evidence |
| --- | --- |
| 6.1.1–3 | src/document.cpp and src/writer.cpp, tests/document.cpp, tests/inspect.py, STD-FIELD-001 and WRITER-INDEPENDENT. A local encode_standard_fields client used Ali, UINT(20) and read, then reencode_standard_fields with widths {1,1,2,1,2}. All 61 bytes matched standard-field.md. |
| 6.1.4–7 | tests/document.cpp exercises nested record edits, explicit reencoding, automatic width growth and composite paths via test_nested_standard_edit, test_standard_width_reencoding, test_automatic_width_growth and test_standard_nested_and_list_mutations. |
| 6.1.8.1 | src/writer.cpp plans the registry, count and lengths before emission. src/storage.cpp finishes and validates private staging before create-only publication. tests/scalar_stream.cpp checks failure and cleanup. |
| 6.1.8.2.1–4 and 6.1.8.3.1–5 | [Direct fields](SCALAR-STREAMS.md), [EOF sources](EOF-SCALAR-SOURCES.md), [nested reads](NESTED-SCALAR-STREAMS.md), [import](NESTED-FIELD-IMPORT.md), [measured trees](STREAMED-TREES.md) and [EOF trees](EOF-TREES.md). |
| 6.1.8.2.5–7 and 6.1.8.3.6–7 | [Identity validation](MAP-SET-VALIDATION.md), [projection](MAP-SET-PATHS.md) and [collection publication](STREAMED-COLLECTIONS.md). |
| 6.1.8.2.8–12 and 6.1.8.3.8–12 | [Numeric](NUMERIC-STREAMS.md), [opaque and dynamic](OPAQUE-STREAMS.md), [registered reads](REGISTERED-STREAMS.md), [construction](REGISTERED-TREES.md) and [ordered envelopes](ORDERED-TREE-FEATURES.md) in tests/nested_stream.cpp. |
| 6.1.9 | tests/document.cpp test_field_index checks indexed lookup. Forward validation deliberately disables the index to inspect all fields. |

GCC 14 checked syntax and Clang 19 compiled src/document.cpp and
tests/nested_stream.cpp with C++20 -Wall -Wextra -Wconversion -Werror.
GCC checked the example. The nested stream executable passed with
131075-byte leaves under ASan and UBSan with OpenSSL enabled.
CMake Release builds with OpenSSL, Deflate, Zstd and mmap enabled
together and disabled together each passed 29 tests via ctest
--output-on-failure. After cmake --install, tests/consumer passed
15 tests per prefix including installed_nested_stream. Independent
format regressions via tools/run_vectors.py --verify-providers passed
397 cases per configuration with zero skips. The verified path
contract is exercised by the native consumer.
