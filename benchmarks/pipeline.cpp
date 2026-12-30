// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/pipeline.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <iostream>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string_view>

namespace {
using namespace ddm;
using enum PipelineStage;
using Bytes = std::vector<std::byte>;
using Clock = std::chrono::steady_clock;
constexpr std::size_t slots = 1027, width = 8, interval = 32, probes = 8;
constexpr PipelineLimits limits{slots * width, slots * width, 65536, 65536, slots * interval};
constexpr std::array starts{opaque, frame, delta, dictionary, rle};
constexpr std::array names{"opaque", "frame_bitpack", "delta_bitpack", "dictionary", "rle"};
constexpr std::array wrappers{"plain", "zstd", "aes_gcm", "zstd_aes_gcm"};
constexpr std::array distributions{"constant", "runs", "scattered", "increasing", "noise"};

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Bytes generate(std::string_view kind) {
    std::mt19937_64 random(42);
    Bytes bytes;
    for (std::size_t i = 0; i < slots; ++i) {
        std::uint64_t value = 7;
        if (kind == "runs") value = i / 64;
        if (kind == "scattered") value = random() % 16;
        if (kind == "increasing") value = 1000000 + i;
        if (kind == "noise") value = random();
        for (std::size_t j = 0; j < width; ++j)
            bytes.push_back(static_cast<std::byte>((value >> (8 * j)) & 255));
    }
    return bytes;
}

using Order = std::array<std::size_t, slots>;

Order permutation() {
    Order order{};
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::mt19937_64 random(43);
    for (auto n = slots; n > 1; --n) std::swap(order[n - 1], order[random() % n]);
    return order;
}

bool matches(const Bytes& expected, const Bytes& actual, std::size_t i) {
    const auto begin = expected.data() + i * width;
    return actual.size() == expected.size() &&
           std::equal(begin, begin + width, actual.data() + i * width);
}

auto elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

void measure(unsigned sample, std::string_view kind, const Bytes& source, const Order& order, std::size_t index) {
    const auto first = starts[index];
    std::array<PipelineStage, 4> stages{first};
    std::size_t base = 1;
    if (first == frame || first == delta) stages[base++] = bitpack;
    std::size_t inner = 0;
    for (std::size_t w = 0; w < wrappers.size(); ++w) {
        auto length = base;
        const bool compressed = (w & 1) != 0, sealed = (w & 2) != 0;
        if (compressed) stages[length++] = zstd;
        if (sealed) stages[length++] = aes_gcm;
        const PipelineSpec spec{{stages.data(), length}, first == opaque ? 0 : width,
                                first == delta ? interval : 0};
        const Aes256Key synthetic{};
        const PipelineProtection protection{sealed ? &synthetic : nullptr};
        std::cout << sample << ',' << kind << ',' << names[index] << ',' << wrappers[w] << ',';
        const auto start = Clock::now();
        const auto result = encode_pipeline(source, spec, limits, protection);
        const auto encode_ns = elapsed(start);
        if ((compressed && !zstd_available()) || (sealed && !aes_gcm_available())) {
            check(std::get<TransformError>(result) == TransformError::provider_unavailable,
                  "wrong provider failure");
            std::cout << "unavailable,,,,,,,,,\n";
            continue;
        }
        const auto& block = std::get<PipelineBlock>(result);
        if (w == 0) inner = block.stored_bytes;
        const auto decode_start = Clock::now();
        const auto decoded = decode_pipeline(block, spec, limits, protection);
        const auto decode_ns = elapsed(decode_start);
        const auto& output = std::get<Bytes>(decoded);
        check(output == source, "sequential mismatch");
        for (auto i : order) check(matches(source, output, i), "slot mismatch");

        const auto lookup_start = Clock::now();
        for (std::size_t p = 0; p < probes; ++p) {
            const auto read = decode_pipeline(block, spec, limits, protection);
            check(matches(source, std::get<Bytes>(read), order[p]), "reconstructed slot mismatch");
        }
        const auto lookup_ns = elapsed(lookup_start);

        // The inline variant already reserves nonce and tag space.
        const auto& data = sealed ? std::get<AesGcmBlock>(block.data).ciphertext
                                  : std::get<Bytes>(block.data);
        check(data.size() == block.stored_bytes, "stored size mismatch");
        const auto control = sizeof(block) + sizeof(spec) + spec.stages.size_bytes();
        const auto slack = data.capacity() - data.size();
        std::cout << "ok," << source.size() << ',' << inner << ',' << data.size() << ','
                  << control << ',' << slack << ',' << control + data.capacity() << ','
                  << encode_ns << ',' << decode_ns << ',' << lookup_ns << '\n';
    }
}
}  // namespace

int main(int argc, char** argv) try {
    unsigned repetitions = 0;
    constexpr auto usage = "usage: ddm-bench-pipeline <1..20>";
    check(argc == 2, usage);
    const std::string_view arg(argv[1]);
    const auto end = arg.data() + arg.size();
    const auto parsed = std::from_chars(arg.data(), end, repetitions);
    check(parsed.ec == std::errc{} && parsed.ptr == end && repetitions && repetitions <= 20, usage);
    const auto order = permutation();
    auto changed = generate("constant");
    const auto original = changed;
    changed.back() ^= std::byte{1};
    check(!matches(original, changed, slots - 1), "missed changed slot");
    auto small = limits;
    small.logical_bytes = original.size() - 1;
    check(std::get<TransformError>(encode_pipeline(original, {{starts.data(), 1}}, small)) ==
              TransformError::resource_limit, "missed byte limit");

    std::cout << "sample,distribution,start,wrapper,status,logical,inner,stored,control,slack,"
                 "retained,encode_ns,decode_ns,eight_block_lookups_ns\n";
    for (unsigned n = 1; n <= repetitions; ++n) {
        for (auto kind : distributions) {
            const auto source = generate(kind);
            for (std::size_t i = 0; i < starts.size(); ++i) {
                measure(n, kind, source, order, i);
            }
        }
    }
    return std::cout.flush() ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
