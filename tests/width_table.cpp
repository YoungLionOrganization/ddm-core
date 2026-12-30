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

constexpr auto largest = std::numeric_limits<std::size_t>::max();
constexpr EncodingLimits limits{largest, largest, largest, 0};

void generated() {
    constexpr std::size_t count = 257;
    Sizes widths, offsets;
    std::size_t total = 0;
    for (std::size_t i = 0; i < count; ++i) {
        offsets.push_back(total);
        widths.push_back((i * 19 + i / 7) % 34);
        total += widths.back();
    }
    constexpr std::array<std::size_t, 8> intervals{1, 2, 3, 16, 64, count, count + 1, largest};
    for (auto interval : intervals) {
        const WidthTableSpec spec{widths, total, 33, interval};
        Sizes prefixes;
        for (std::size_t i = 0; i < count; ++i)
            if (i % interval == 0) prefixes.push_back(offsets[i]);
        Sizes built(prefixes.size(), largest);
        const auto plan = std::get<WidthTablePlan>(build_width_table(spec, limits, built));
        check(plan.checkpoint_count == prefixes.size() && built == prefixes, "generated prefixes");
        WidthTableView view;
        check(view.open(spec, prefixes, limits) == none, "generated open");
        for (std::size_t n = 0; n < count; ++n) {
            const auto i = n * 53 % count;
            const auto steps = i % interval;
            if (steps) check(std::get<BinaryError>(view.locate(i, steps - 1)) == work_limit, "replay cap");
            check(std::get<PhysicalRange>(view.locate(i, steps)) ==
                  PhysicalRange{true, offsets[i], widths[i]}, "permuted lookup");
        }
        check(std::get<BinaryError>(view.locate(count, largest)) == truncated_input, "past end");
    }
}

void failures() {
    Sizes widths{1, 0, 0, 0, 2};
    const WidthTableSpec spec{widths, 3, 2, 2};
    const Sizes prefixes{0, 1, 1};
    WidthTableView view;
    check(std::get<BinaryError>(view.locate(0, 0)) == truncated_input, "unopened");
    check(view.open(spec, prefixes, limits) == none, "repeated prefixes");
    for (std::size_t i = 0; i < prefixes.size(); ++i) {
        auto corrupt = prefixes;
        ++corrupt[i];
        check(view.open(spec, corrupt, limits) == invalid_width, "wrong prefix");
    }
    check(view.open(spec, std::span(prefixes).first(2), limits) == truncated_input, "missing prefix");
    check(view.open(spec, widths, limits) == invalid_width, "extra prefixes");
    const Sizes untouched(3, 42);
    const auto reject = [&](WidthTableSpec input, EncodingLimits budget, BinaryError error) {
        auto output = untouched;
        check(std::get<BinaryError>(build_width_table(input, budget, output)) == error &&
              output == untouched, "failed build changed output or wrong error");
        check(view.open(input, prefixes, budget) == error, "failed open");
    };
    reject({widths, 3, 2, 0}, limits, invalid_width);
    reject({widths, 3, 1, 2}, limits, invalid_width);
    reject({widths, 2, 2, 2}, limits, truncated_input);
    reject({widths, 4, 2, 2}, limits, invalid_width);
    reject(spec, {4, 3, largest, 0}, work_limit);
    reject(spec, {5, 2, largest, 0}, work_limit);
    reject(spec, {5, 3, 8 * sizeof(std::size_t) + 2, 0}, work_limit);
    const Sizes overflow{largest, 1};
    reject({overflow, 0, largest, 1}, limits, integer_overflow);
    reject({overflow, largest, largest, 1}, limits, integer_overflow);
    check(std::get<PhysicalRange>(view.locate(4, 0)) == PhysicalRange{true, 1, 2}, "failed reopen");

    auto output = untouched;
    check(std::get<BinaryError>(build_width_table(spec, limits, std::span(output).first(2))) ==
          insufficient_output && output == untouched, "short output");
    const auto original = widths;
    check(std::get<BinaryError>(build_width_table(spec, limits, std::span(widths).subspan(1))) ==
          invalid_width && widths == original, "partial overlap");
}

void empty_values() {
    const WidthTableSpec empty{{}, 0, 0, largest};
    const EncodingLimits zero{};
    WidthTableView view;
    check(std::get<WidthTablePlan>(build_width_table(empty, zero, {})) == WidthTablePlan{} &&
          view.open(empty, {}, zero) == none &&
          std::get<BinaryError>(view.locate(0, 0)) == truncated_input, "empty table");
    const Sizes widths(5, 0);
    const Sizes prefixes(3, 0);
    check(view.open({widths, 0, 0, 2}, prefixes, limits) == none &&
          std::get<PhysicalRange>(view.locate(3, 1)) == PhysicalRange{true, 0, 0}, "stored empty");
}
}  // namespace

int main() {
    literal();
    generated();
    failures();
    empty_values();
}
