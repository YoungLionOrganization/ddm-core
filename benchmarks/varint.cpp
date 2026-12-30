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
constexpr std::size_t count = 257;
constexpr std::array distributions{"small", "near_zero", "edges", "noise"};

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

auto elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

Bytes generate(std::string_view kind, std::size_t width) {
    Bytes values(count * width);
    for (std::size_t i = 0; i < count; ++i) {
        auto slot = std::span(values).subspan(i * width, width);
        slot.front() = static_cast<std::byte>(i % 128);
        if (kind == "near_zero") {
            slot.front() = static_cast<std::byte>((i / 2) % 128);
            if (i % 2) for (auto& b : slot) b = ~b;
        } else if (kind == "edges") {
            // Alternate powers of 128 and their predecessors, including the sign bit.
            const auto bit = std::min(7 * (1 + i / 2 % ((width * 8 + 6) / 7)), width * 8 - 1);
            const auto mask = 1u << (bit % 8);
            if (i % 2) std::fill_n(slot.begin(), bit / 8, std::byte{255});
            slot[bit / 8] = static_cast<std::byte>(mask - i % 2);
        } else if (kind == "noise") {
            for (std::size_t j = 0; j < width; ++j)
                slot[j] = static_cast<std::byte>((i * 73 + j * 47 + i * j) % 256);
        }
    }
    return values;
}

// Only called on validated immutable streams.
std::size_t next_offset(View data, std::size_t pos) {
    while (pos < data.size()) {
        if (data[pos++] < std::byte{128}) return pos;
    }
    throw std::runtime_error("missing terminator");
}

void measure(unsigned sample, std::string_view kind, std::size_t width, FrameOrder order) {
    const auto input = generate(kind, width);
    const auto start = Clock::now();
    const auto plan = std::get<VarintPlan>(plan_varints(input, width, order));
    const auto plan_ns = elapsed(start);
    check(plan.count == count && plan.width == width && plan.order == order &&
          plan.encoded_bytes >= count && plan.encoded_bytes <= count * ((width * 8 + 6) / 7),
          "invalid dimensions");
    Bytes data(plan.encoded_bytes), decoded(input.size(), std::byte{42});
    const auto packing = Clock::now();
    const auto packed = pack_varints(input, width, order, data);
    const auto pack_ns = elapsed(packing);
    check(std::get<VarintPlan>(packed) == plan, "pack mismatch");
    const auto validating = Clock::now();
    const auto status = validate_varints(data, plan, data.size());
    const auto validate_ns = elapsed(validating);
    check(status == BinaryError::none, "validation failed");
    const auto before = decoded;
    check(unpack_varints(data, plan, data.size() - 1, decoded) == BinaryError::work_limit &&
          decoded == before, "budget failure");
    check(unpack_varints(View(data).first(data.size() - 1), plan, data.size(), decoded) ==
          BinaryError::truncated_input && decoded == before, "truncation failure");
    const auto decoding = Clock::now();
    const auto result = unpack_varints(data, plan, data.size(), decoded);
    const auto decode_ns = elapsed(decoding);
    check(result == BinaryError::none && decoded == input, "bulk mismatch");

    for (std::size_t stride : {1u, 16u, 512u}) {
        const auto indexing = Clock::now();
        std::vector<std::size_t> offsets;
        offsets.reserve((count + stride - 1) / stride);
        std::size_t pos = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (i % stride == 0) offsets.push_back(pos);
            pos = next_offset(data, pos);
        }
        const auto index_ns = elapsed(indexing);
        check(pos == data.size(), "trailing bytes");
        Bytes slot(width);
        std::size_t skipped = 0;
        const auto reading = Clock::now();
        for (std::size_t n = 0; n < count; ++n) {
            const auto i = n * 53 % count;
            auto begin = offsets.at(i / stride);
            for (std::size_t j = 0; j < i % stride; ++j) begin = next_offset(data, begin);
            skipped += i % stride;
            const auto length = next_offset(data, begin) - begin;
            const auto encoded = View(data).subspan(begin, length);
            check(unpack_varints(encoded, {1, width, order, length}, length, slot) == BinaryError::none &&
                  std::ranges::equal(slot, View(decoded).subspan(i * width, width)), "lookup mismatch");
        }
        const auto lookup_ns = elapsed(reading);
        const auto index_bytes = offsets.size() * sizeof(std::size_t);
        const auto name = order == FrameOrder::unsigned_magnitude ? "unsigned" : "zigzag";
        std::cout << sample << ',' << kind << ',' << width << ',' << name << ',' << stride << ','
                  << input.size() << ',' << data.size() << ',' << sizeof(plan) << ',' << index_bytes
                  << ',' << data.size() + sizeof(plan) + index_bytes << ',' << std::min(count, stride) - 1
                  << ',' << skipped << ',' << plan_ns << ',' << pack_ns << ',' << validate_ns << ','
                  << decode_ns << ',' << index_ns << ',' << lookup_ns << '\n';
    }
}
}  // namespace

int main(int argc, char** argv) try {
    constexpr auto usage = "usage: ddm-bench-varint <1..20>";
    check(argc == 2, usage);
    unsigned repetitions = 0;
    const std::string_view arg(argv[1]);
    const auto end = arg.data() + arg.size();
    const auto parsed = std::from_chars(arg.data(), end, repetitions);
    check(parsed.ec == std::errc{} && parsed.ptr == end && repetitions && repetitions <= 20, usage);
    std::cout << "sample,distribution,width,order,stride,logical,encoded,plan,index,retained,"
                 "max_skip,skipped,plan_ns,pack_ns,validate_ns,decode_ns,index_ns,lookup_ns\n";
    for (unsigned n = 1; n <= repetitions; ++n)
        for (auto kind : distributions)
            for (auto width : {1u, 8u, 17u})
                for (auto order : {FrameOrder::unsigned_magnitude, FrameOrder::twos_complement})
                    measure(n, kind, width, order);
    return std::cout.flush() ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
