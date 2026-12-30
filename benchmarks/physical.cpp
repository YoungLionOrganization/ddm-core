// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/binary.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace ddm;
using Bytes = std::vector<std::byte>;
using View = std::span<const std::byte>;
using Clock = std::chrono::steady_clock;
constexpr std::size_t rows = 11, columns = 13, count = rows * columns;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

auto elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

constexpr EncodingLimits limits{count, 4096, 8192, 0};

void measure(unsigned sample, std::string_view family, std::size_t width, unsigned pattern) {
    std::vector<std::size_t> context;
    std::array<PhysicalRange, count> expected{};
    Bytes source(count * width), payload;
    for (std::size_t j = 0; j < source.size(); ++j)
        source[j] = static_cast<std::byte>((j * 73 + j / width) % 256);
    const auto append = [&](std::size_t i, std::size_t length) {
        expected[i] = {true, payload.size(), length};
        const auto slot = View(source).subspan(i * width, length);
        payload.insert(payload.end(), slot.begin(), slot.end());
        payload.resize(payload.size() + width - length, std::byte{255});
    };

    PhysicalDescriptor descriptor{};
    std::size_t logical = source.size();
    if (family == "inline") {
        logical = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const std::array lengths{std::size_t{0}, width, i % (width + 1), i % 2 * width};
            context.push_back(lengths[pattern]);
            logical += context.back();
            append(i, context.back());
        }
        descriptor.parameters = SmallInlineLayout{width, context};
    } else if (family == "sparse") {
        for (std::size_t i = 0; i < count; ++i) {
            const std::array stored{false, i % 17 == 0, i / 13 % 2 == 0, true};
            if (!stored[pattern]) continue;
            context.push_back(i);
            append(i, width);
        }
        descriptor.parameters = SparseLayout{count, width, context};
    } else {
        const auto h = std::array{1u, 3u, 6u, 32u}[pattern];
        const auto w = std::array{1u, 5u, 2u, 32u}[pattern];
        descriptor.parameters = TiledLayout{rows, columns, h, w, width};
        for (std::size_t y = 0; y < rows; y += h)
            for (std::size_t x = 0; x < columns; x += w)
                for (auto r = y; r < std::min(rows, y + h); ++r)
                    for (auto c = x; c < std::min(columns, x + w); ++c)
                        append(r * columns + c, width);
    }

    const auto start = Clock::now();
    const auto size = std::get<PhysicalSize>(measure_physical(descriptor, limits));
    const auto measure_ns = elapsed(start);
    const auto metadata = context.size() * sizeof(std::size_t);
    check(size == PhysicalSize{count, logical, payload.size(), metadata, payload.size() + metadata},
          "physical size mismatch");
    std::array<PhysicalRange, count> observed{};
    const auto scan = [&](std::size_t stride) {
        const auto reading = Clock::now();
        for (std::size_t n = 0; n < count; ++n) {
            const auto i = n * stride % count;
            const auto range = std::get<PhysicalRange>(locate_physical(descriptor, payload.size(), i, limits));
            check(range == expected[i], "range mismatch");
            observed[i] = range;
            if (range.stored)
                check(std::ranges::equal(View(payload).subspan(range.offset, range.length),
                      View(source).subspan(i * width, range.length)), "value mismatch");
        }
        return elapsed(reading);
    };
    const auto sequential = scan(1);
    const auto permuted = scan(29);
    const auto reject = [&](std::size_t extent, std::size_t i, BinaryError error) {
        check(std::get<BinaryError>(locate_physical(descriptor, extent, i, limits)) == error,
              "incorrect range error");
    };
    reject(payload.size(), count, BinaryError::truncated_input);
    reject(payload.size() + 1, 0, BinaryError::invalid_width);
    if (!payload.empty()) reject(payload.size() - 1, 0, BinaryError::truncated_input);
    auto tight = limits;
    tight.count = count - 1;
    check(std::get<BinaryError>(measure_physical(descriptor, tight)) == BinaryError::work_limit,
          "count limit");
    if (size.stored_bytes) {
        tight = limits;
        tight.stored_bytes = size.stored_bytes - 1;
        check(std::get<BinaryError>(measure_physical(descriptor, tight)) == BinaryError::work_limit,
              "storage limit");
    }
    std::cout << sample << ',' << family << ',' << width << ',' << pattern << ',' << logical << ','
              << payload.size() << ',' << metadata << ',' << sizeof(descriptor) << ','
              << size.stored_bytes + sizeof(descriptor) << ',' << measure_ns << ',' << sequential
              << ',' << permuted << ',';
    for (const auto& r : observed)
        std::cout << r.stored << ':' << r.offset << ':' << r.length << '|';
    std::cout << '\n';
}
}  // namespace

int main(int argc, char** argv) try {
    constexpr auto usage = "usage: ddm-bench-physical <1..20>";
    check(argc == 2, usage);
    unsigned repetitions = 0;
    const std::string_view arg(argv[1]);
    const auto end = arg.data() + arg.size();
    const auto parsed = std::from_chars(arg.data(), end, repetitions);
    check(parsed.ec == std::errc{} && parsed.ptr == end && repetitions && repetitions <= 20, usage);
    const std::array<std::size_t, 2> bad{2, 2};
    for (PhysicalDescriptor invalid : {PhysicalDescriptor{SmallInlineLayout{1, bad}},
                                      PhysicalDescriptor{SparseLayout{count, 1, bad}},
                                      PhysicalDescriptor{TiledLayout{rows, columns, 0, 1, 1}}})
        check(std::get<BinaryError>(measure_physical(invalid, limits)) == BinaryError::invalid_width,
              "invalid descriptor");
    std::cout << "sample,family,width,pattern,logical,payload,context,descriptor,retained,"
                 "measure_ns,sequential_ns,permuted_ns,ranges\n";
    for (unsigned n = 1; n <= repetitions; ++n)
        for (auto family : {"inline", "sparse", "tiled"})
            for (auto width : {1u, 4u, 17u})
                for (unsigned pattern = 0; pattern < 4; ++pattern) measure(n, family, width, pattern);
    return std::cout.flush() ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
