# Width tables and prefix checkpoints (DDM-50, 5.1.4)

Use [ddm/binary.hpp](../include/ddm/binary.hpp) for an existing
contiguous byte payload with known lengths. A WidthTableSpec borrows
one native size_t width per value. Supply the exact payload byte count,
an inclusive maximum width and a positive checkpoint interval. A zero
width denotes a stored empty value. Presence, nullability, numeric type
and byte order are independent caller concerns. These native arrays
have no file representation. WD-013 remains open.

## Usage

~~~cpp
#include <array>
#include <ddm/binary.hpp>

bool example() {
    using namespace ddm;
    const std::array<std::size_t, 7> widths{0, 1, 2, 0, 17, 3, 0};
    const WidthTableSpec spec{widths, 23, 17, 3};
    const EncodingLimits limits{7, 23, 23 + 10 * sizeof(std::size_t), 0};
    std::array<std::size_t, 3> prefixes{};
    if (!std::holds_alternative<WidthTablePlan>(build_width_table(spec, limits, prefixes)))
        return false;
    WidthTableView view;
    if (view.open(spec, prefixes, limits) != BinaryError::none) return false;
    const auto result = view.locate(5, 2);
    const auto* range = std::get_if<PhysicalRange>(&result);
    return range && *range == PhysicalRange{true, 20, 3};
}
~~~

For variable allocation, call plan_width_table first and allocate
checkpoint_count elements after checking the result. With n entries
and interval k, the count is ceil(n / k). Checkpoint j stores the sum
of widths strictly before ordinal j × k. There is no terminal sentinel.
The example stores 0, 3 and 23. Lookup of ordinal 5 starts at 3 and adds
widths 0 and 17, then returns offset 20 and length 3. Ordinal 6 is
present at offset 23 with length zero.

Context bytes equal (n + checkpoint_count) × sizeof(size_t). Stored
bytes include context and payload. The logical limit applies to the
payload. Both limits exclude the view, caller ownership and spare
capacity. No scratch, heap allocation or payload access is required.
The caller must associate the correct payload with the checked extent.

## Validation and cost

[The implementation](../src/binary.cpp) checks dimensions and budgets
before scanning widths, then checks every width and the exact sum.
Build repeats planning before emitting checkpoints. Only the written
prefix must be disjoint from the widths. Excess output is untouched.
Open requires exactly the planned checkpoint count and recomputes every
prefix. A failed build preserves output and a failed open preserves
the old view. Keep both borrowed arrays alive and immutable while
any view or copy uses them. Rebuild and reopen after changes.

Planning, construction and opening each take O(n) time. Locate checks
the ordinal and replay budget before consulting the checkpoint. It
reads one checkpoint and sums exactly i modulo k preceding widths.
The selected width supplies the length. Use a finite max_steps even
when accepting a large interval from another component. No lookup
revalidates the table. An unopened or empty view has no valid ordinal.

| Error | Examples |
| --- | --- |
| invalid_width | Zero interval, oversized value, trailing payload, extra or incorrect checkpoint, overlapping output |
| truncated_input | Payload shorter than sum, missing checkpoint, out-of-range ordinal |
| insufficient_output | Checkpoint destination too small |
| integer_overflow | Cumulative width or storage arithmetic exceeds size_t |
| work_limit | Count, logical, stored or replay budget exceeded |

## Reproduction

Run these commands at the repository root for a clean local installation.
Use the same provider flags for the project and its normal dependencies.

~~~sh
set -e
cmake -S . -B build-width -DCMAKE_BUILD_TYPE=Release -DDDM_BUILD_TESTS=ON
cmake --build build-width
ctest --test-dir build-width --output-on-failure --no-tests=error
cmake --install build-width --prefix "$PWD/build-width/install"
cmake -S tests/consumer -B build-width-client -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$PWD/build-width/install"
cmake --build build-width-client
ctest --test-dir build-width-client --output-on-failure --no-tests=error
~~~

## Evidence at 3a544159ba1510bc1ff5d45e7e5cb4eef4f683ba048e956bb3ad72ad88c7f62f

[The same test client](../tests/width_table.cpp) passed as width-table
and installed_width_table. It checked the literal example and all 257
ordinals at eight intervals, including SIZE_MAX, against independently
accumulated offsets. Negative cases cover damaged prefixes, overlap,
arithmetic overflow, work limits, exact extents and state preservation.
The example above also compiled and ran. GCC and Clang compiled the
implementation and client under C++20 with Wall, Wextra, Wconversion
and Werror. The GCC AddressSanitizer and UndefinedBehaviorSanitizer
client run passed.

Release builds with OpenSSL, Zstd, Deflate and mmap enabled together
and disabled together each passed 22 CTests and eight installed client
tests. With ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`,
tools/run_vectors.py with provider verification passed 397 cases per
build without skips. Each build covered 19 lazy cases, 19 observations
each for mapped and buffered paths (fallback when disabled), and 35
large Blob cases each at one and four workers. Those are file regression
checks. The width table uses local test vectors. No changes were made
to ddm-spec FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
