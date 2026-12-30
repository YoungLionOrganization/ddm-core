// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/binary.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

namespace {
using namespace ddm;
using enum BinaryError;
using Sizes = std::vector<std::size_t>;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

void literal() {
    constexpr std::array<std::size_t, 7> widths{0, 1, 2, 0, 17, 3, 0};
    constexpr std::array<std::size_t, 7> offsets{0, 0, 1, 3, 3, 20, 23};
    const WidthTableSpec spec{widths, 23, 17, 3};
    constexpr auto context = 10 * sizeof(std::size_t);
    constexpr WidthTablePlan expected{3, context, 23 + context};
    const EncodingLimits exact{7, 23, expected.stored_bytes, 0};
    check(std::get<WidthTablePlan>(plan_width_table(spec, exact)) == expected, "exact plan");
    Sizes checkpoints(4, 99);
    check(std::get<WidthTablePlan>(build_width_table(spec, exact, checkpoints)) == expected &&
          checkpoints == Sizes{0, 3, 23, 99}, "exclusive prefixes and sentinel");
    WidthTableView view;
    check(view.open(spec, std::span(checkpoints).first(3), exact) == none, "open");
    for (std::size_t i = 0; i < widths.size(); ++i)
        check(std::get<PhysicalRange>(view.locate(i, i % 3)) ==
              PhysicalRange{true, offsets[i], widths[i]}, "literal range");
}
}  // namespace

int main() {
    literal();
}
