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
using enum OverflowPolicy;
using Bytes = std::vector<std::byte>;
using View = std::span<const std::byte>;
using Clock = std::chrono::steady_clock;
constexpr std::size_t count = 97;
using Values = std::array<View, count>;
constexpr EncodingLimits limits{count, 65536, 131072, 0};
constexpr std::array distributions{"empty", "small", "edges", "large", "outliers"};

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::size_t length(std::string_view kind, std::size_t i) {
    constexpr std::size_t edges[]{7, 8, 9, 15, 16, 17, 31, 32, 33, 48, 49};
    if (kind == "empty") return 0;
    if (kind == "small") return i % 9;
    if (kind == "edges") return edges[i % std::size(edges)];
    if (kind == "large") return 64 + i % 65;
    return i % 43 == 0 ? 513 : i % 7;
}

struct Storage {
    std::array<CapacityRecord, count> records{};
    Bytes payload;

    explicit Storage(std::size_t size) : payload(size) {}

    CapacityTable table(CapacityPolicy policy) const {
        return {policy, records, payload};
    }
};

auto elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

auto scan(CapacityTable table, const Values& values, std::size_t stride) {
    const auto start = Clock::now();
    for (std::size_t n = 0; n < count; ++n) {
        const auto i = n * stride % count;
        const auto value = std::get<View>(read_capacity(table, i, limits));
        check(std::ranges::equal(value, values[i]), "value mismatch");
    }
    return elapsed(start);
}

void measure(unsigned sample, std::string_view kind, const Values& values,
             CapacityTable source, CapacityPolicy policy) {
    const auto unit = policy.chunk_size ? policy.chunk_size : 1;
    std::size_t logical = 0, tail = 0, overflow = 0;
    for (auto value : values) {
        logical += value.size();
        if (value.size() <= policy.capacity) continue;
        ++overflow;
        tail += (value.size() + unit - 1) / unit * unit;
    }
    constexpr auto metadata = count * sizeof(CapacityRecord);
    const auto slots = count * policy.capacity;
    const CapacityPlan expected{count, logical, slots, tail, slots + tail + metadata};
    const CapacitySource input{std::span<const View>{values}};
    const auto start = Clock::now();
    const auto plan = plan_capacity(input, policy, limits);
    const auto plan_ns = elapsed(start);
    check(std::get<CapacityPlan>(plan) == expected, "plan mismatch");
    auto tight = limits;
    tight.stored_bytes = expected.stored_bytes - 1;
    check(std::get<BinaryError>(plan_capacity(input, policy, tight)) == BinaryError::work_limit,
          "storage budget ignored");

    Storage direct(slots + tail), moved(slots + tail);
    const auto pack_start = Clock::now();
    const auto packed = pack_capacity(input, policy, limits, direct.records, direct.payload);
    const auto pack_ns = elapsed(pack_start);
    check(std::get<CapacityPlan>(packed) == expected, "pack mismatch");
    const auto table = direct.table(policy);
    const auto validate_start = Clock::now();
    const auto validated = validate_capacity(table, limits);
    const auto validate_ns = elapsed(validate_start);
    check(std::get<CapacityPlan>(validated) == expected, "validation mismatch");
    const auto sequential = scan(table, values, 1);
    const auto permuted = scan(table, values, 37);  // Coprime to 97.

    if (policy.chunk_size) {
        for (std::size_t i = 0; i < count; ++i) {
            const auto value = values[i];
            if (value.size() <= policy.capacity) continue;
            for (std::size_t j = 0; j < value.size(); j += unit) {
                const auto part = read_capacity_chunk(table, i, j / unit, limits);
                check(std::ranges::equal(std::get<View>(part),
                      value.subspan(j, std::min(unit, value.size() - j))), "chunk mismatch");
            }
        }
    }

    const auto move_start = Clock::now();
    const auto result = pack_capacity(source, policy, limits, moved.records, moved.payload);
    const auto move_ns = elapsed(move_start);
    check(std::get<CapacityPlan>(result) == expected && direct.records == moved.records &&
          direct.payload == moved.payload, "relocation mismatch");
    ++moved.records.back().offset;
    check(std::get<BinaryError>(validate_capacity(moved.table(policy), limits)) ==
          BinaryError::invalid_width, "corrupt offset accepted");

    const auto name = policy.overflow == fixed ? "fixed" : policy.chunk_size ? "chunked" : "whole";
    std::cout << sample << ',' << kind << ',' << name << ',' << policy.capacity << ','
              << policy.chunk_size << ',' << overflow << ',' << logical << ',' << slots << ','
              << tail << ',' << metadata << ',' << slots + tail - logical << ','
              << expected.stored_bytes << ',' << sizeof(table) << ',' << plan_ns << ','
              << pack_ns << ',' << validate_ns << ',' << sequential << ',' << permuted << ','
              << move_ns << '\n';
}

void run(unsigned sample, std::string_view kind) {
    std::array<Bytes, count> buffers;
    Values values{};
    std::size_t width = 1;
    for (std::size_t i = 0; i < count; ++i) {
        auto& bytes = buffers[i];
        bytes.resize(length(kind, i));
        for (std::size_t j = 0; j < bytes.size(); ++j)
            bytes[j] = static_cast<std::byte>((i * 31 + j * 17) % 256);
        values[i] = bytes;
        width = std::max(width, bytes.size());
    }
    const CapacitySource input{std::span<const View>{values}};
    if (width > 1)
        check(std::get<BinaryError>(plan_capacity(input, {width - 1, fixed}, limits)) ==
              BinaryError::invalid_width, "undersized fixed policy accepted");
    const CapacityPolicy baseline{width, fixed};
    Storage source(count * width);
    const auto original = std::get<CapacityPlan>(
        pack_capacity(input, baseline, limits, source.records, source.payload));
    const auto snapshot = source;
    const auto table = source.table(baseline);
    for (CapacityPolicy policy : {baseline, CapacityPolicy{8, whole}, CapacityPolicy{32, whole},
                                  CapacityPolicy{8, chunked, 16}, CapacityPolicy{32, chunked, 16}}) {
        measure(sample, kind, values, table, policy);
        check(source.payload == snapshot.payload && source.records == snapshot.records &&
              std::get<CapacityPlan>(validate_capacity(table, limits)) == original, "source changed");
    }
}
}  // namespace

int main(int argc, char** argv) try {
    constexpr auto usage = "usage: ddm-bench-capacity <1..20>";
    check(argc == 2, usage);
    unsigned repetitions = 0;
    const std::string_view arg(argv[1]);
    const auto end = arg.data() + arg.size();
    const auto parsed = std::from_chars(arg.data(), end, repetitions);
    check(parsed.ec == std::errc{} && parsed.ptr == end && repetitions && repetitions <= 20, usage);
    std::cout << "sample,distribution,policy,width,chunk,overflow,logical,inline,tail,records,"
                 "unused,stored,control,plan_ns,pack_ns,validate_ns,sequential_ns,permuted_ns,relocate_ns\n";
    for (unsigned n = 1; n <= repetitions; ++n)
        for (auto kind : distributions) run(n, kind);
    return std::cout.flush() ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
