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
constexpr std::size_t count = 131;
using Values = std::array<View, count>;
constexpr std::array distributions{"empty", "duplicates", "namespace", "groups", "noise"};

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Bytes generate(std::string_view kind, std::size_t i) {
    if (kind == "empty" || (kind == "duplicates" && i % 9 == 0)) return {};
    Bytes bytes(32);
    for (std::size_t j = 0; j < bytes.size(); ++j) {
        auto value = j;
        if (kind == "duplicates") value = j + i / 7;
        if (kind == "namespace" && j == 31) value = i;
        if (kind == "groups") value = j == 31 ? i : i / 11;
        if (kind == "noise") value = i * 73 + j * 47 + i * j;
        bytes[j] = static_cast<std::byte>(value % 256);
    }
    return bytes;
}

auto elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

auto scan(PrefixTable table, const Values& values, Bytes& scratch, Bytes& output, std::size_t stride) {
    const auto start = Clock::now();
    for (std::size_t n = 0; n < count; ++n) {
        const auto i = n * stride % count;
        const auto result = read_prefix_at(table, i, i % table.plan.interval, scratch, output);
        check(std::get<std::size_t>(result) == values[i].size() &&
              std::ranges::equal(values[i], View(output).first(values[i].size())), "read mismatch");
    }
    return elapsed(start);
}

void measure(unsigned sample, std::string_view kind, const Values& values,
             PrefixMode mode, std::size_t interval) {
    const bool anchor = mode == PrefixMode::anchor;
    PrefixPlan expected{count, mode, interval, 0, 0, 0};
    std::array<PrefixRecord, count> oracle{};
    Bytes suffixes;
    std::size_t steps = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto value = values[i];
        const auto distance = i % interval;
        steps += distance;
        std::size_t shared = 0;
        if (distance) {
            const auto base = values[anchor ? i - distance : i - 1];
            while (shared < std::min(base.size(), value.size()) && base[shared] == value[shared])
                ++shared;
        }
        oracle[i] = {suffixes.size(), shared, value.size() - shared};
        for (auto b : value.subspan(shared)) suffixes.push_back(b);
        expected.logical_bytes += value.size();
        expected.max_length = std::max(expected.max_length, value.size());
    }
    expected.suffix_bytes = suffixes.size();
    const auto start = Clock::now();
    const auto plan = plan_prefixes(values, mode, interval);
    const auto plan_ns = elapsed(start);
    check(std::get<PrefixPlan>(plan) == expected, "plan mismatch");

    std::array<PrefixRecord, count> records{};
    Bytes packed(suffixes.size()), scratch(expected.max_length), output(expected.max_length);
    const auto pack_start = Clock::now();
    const auto result = pack_prefixes(values, mode, interval, records, packed);
    const auto pack_ns = elapsed(pack_start);
    check(std::get<PrefixPlan>(result) == expected && records == oracle && packed == suffixes,
          "packed representation mismatch");
    const PrefixTable table{expected, records, packed};
    const auto validate_start = Clock::now();
    const auto status = validate_prefixes(table, count, packed.size(), scratch);
    const auto validate_ns = elapsed(validate_start);
    check(status == BinaryError::none, "table rejected");
    const auto sequential = scan(table, values, scratch, output, 1);
    const auto permuted = scan(table, values, scratch, output, 53);

    const auto maximum = std::min(interval, count) - 1;
    if (maximum) {
        output.assign(32, std::byte{0xfe});
        const auto before = output;
        const auto error = read_prefix_at(table, maximum, maximum - 1, scratch, output);
        check(std::get<BinaryError>(error) == BinaryError::work_limit && output == before,
              "short replay budget");
    }
    if (!scratch.empty())
        check(validate_prefixes(table, count, packed.size(), std::span(scratch).first(scratch.size() - 1))
              == BinaryError::insufficient_output, "short scratch");
    ++records.back().offset;
    check(validate_prefixes(table, count, packed.size(), scratch) != BinaryError::none,
          "accepted corrupt offset");

    constexpr auto metadata = count * sizeof(PrefixRecord);
    std::cout << sample << ',' << kind << ',' << (anchor ? "anchor" : "previous") << ','
              << interval << ',' << (count + interval - 1) / interval << ',' << maximum << ','
              << steps << ',' << expected.logical_bytes << ',' << packed.size() << ',' << metadata
              << ',' << sizeof(table) << ',' << scratch.size() << ','
              << packed.size() + metadata + sizeof(table) << ',' << plan_ns << ',' << pack_ns
              << ',' << validate_ns << ',' << sequential << ',' << permuted << '\n';
}

void run(unsigned sample, std::string_view kind) {
    std::array<Bytes, count> buffers;
    Values values{};
    for (std::size_t i = 0; i < count; ++i) {
        buffers[i] = generate(kind, i);
        values[i] = buffers[i];
    }
    for (auto mode : {PrefixMode::anchor, PrefixMode::previous})
        for (auto interval : {1u, 8u, 32u, 256u}) measure(sample, kind, values, mode, interval);
}
}  // namespace

int main(int argc, char** argv) try {
    constexpr auto usage = "usage: ddm-bench-prefix <1..20>";
    check(argc == 2, usage);
    unsigned repetitions = 0;
    const std::string_view arg(argv[1]);
    const auto end = arg.data() + arg.size();
    const auto parsed = std::from_chars(arg.data(), end, repetitions);
    check(parsed.ec == std::errc{} && parsed.ptr == end && repetitions && repetitions <= 20, usage);
    std::cout << "sample,distribution,mode,interval,restarts,max_steps,steps,logical,suffix,records,"
                 "control,scratch,retained,plan_ns,pack_ns,validate_ns,sequential_ns,permuted_ns\n";
    for (unsigned n = 1; n <= repetitions; ++n)
        for (auto kind : distributions) run(n, kind);
    return std::cout.flush() ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
