// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/binary.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {
using namespace ddm;
using Bytes = std::vector<std::byte>;
using View = std::span<const std::byte>;
using Clock = std::chrono::steady_clock;
constexpr std::size_t count = 67;
constexpr std::array distributions{"constant", "ramp", "quadratic", "extremes", "noise"};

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
        const auto value = kind == "constant" ? 7 : kind == "ramp" ? i : i * i;
        for (std::size_t j = 0; j < width; ++j) {
            auto digit = j < 2 ? (value >> (8 * j)) % 256 : 0;
            if (kind == "extremes") digit = (i % 2) * 255;
            if (kind == "noise") digit = (i * 73 + j * 47 + i * j) % 256;
            slot[j] = static_cast<std::byte>(digit);
        }
    }
    return values;
}

void hex_field(View bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::cout << ',';
    for (auto b : bytes) {
        const auto n = std::to_integer<unsigned>(b);
        std::cout << digits[n >> 4] << digits[n & 15];
    }
}

const IntegerDeltaPlan& shape(const IntegerDeltaPlan& p) { return p; }
const IntegerDeltaPlan& shape(const SecondDeltaPlan& p) { return p.shape; }

template<class Plan>
void measure(unsigned sample, std::string_view kind, View input, std::size_t width,
             FrameOrder order, std::size_t interval, auto plan_fn, auto pack, auto read) {
    constexpr bool second = std::is_same_v<Plan, SecondDeltaPlan>;
    const auto start = Clock::now();
    const auto plan = std::get<Plan>(plan_fn(input, width, order, interval));
    const auto plan_ns = elapsed(start);
    const auto& p = shape(plan);
    check(p.count == count && p.width == width && p.interval == interval && p.order == order &&
          p.bits && p.bits <= width * 8 + second, "wrong plan");
    Bytes bases(p.checkpoint_bytes), signs(p.sign_bytes), magnitudes(p.magnitude_bytes);
    const auto packing = Clock::now();
    const auto packed = pack(input, width, order, interval, bases, signs, magnitudes);
    const auto pack_ns = elapsed(packing);
    check(std::get<Plan>(packed) == plan, "pack mismatch");

    Bytes output(width), scratch(width * (second ? 2u : 1u));
    const auto scan = [&](std::size_t stride) {
        const auto reading = Clock::now();
        for (std::size_t n = 0; n < count; ++n) {
            const auto i = n * stride % count;
            check(read(bases, signs, magnitudes, plan, i, i % interval, scratch, output) ==
                  BinaryError::none && std::ranges::equal(output, input.subspan(i * width, width)),
                  "reconstruction failed");
        }
        return elapsed(reading);
    };
    const auto sequential = scan(1);
    const auto permuted = scan(29);
    const auto maximum = std::min(count, interval) - 1;
    if (maximum) {
        output.assign(width, std::byte{42});
        const auto before = output;
        check(read(bases, signs, magnitudes, plan, maximum, maximum - 1, scratch, output) ==
              BinaryError::work_limit && output == before, "short replay limit");
    }
    const Bytes sentinel(bases.size() + signs.size() + magnitudes.size() - 1, std::byte{42});
    auto storage = sentinel;
    auto spans = std::span(storage);
    const auto failure = pack(input, width, order, interval, spans.first(bases.size() - 1),
        spans.subspan(bases.size() - 1, signs.size()), spans.last(magnitudes.size()));
    check(std::get<BinaryError>(failure) == BinaryError::insufficient_output &&
          storage == sentinel, "short checkpoint output");

    std::size_t steps = 0;
    for (std::size_t i = 0; i < count; ++i) steps += i % interval;
    const auto retained = sizeof(plan) + bases.size() + signs.size() + magnitudes.size();
    std::cout << sample << ',' << kind << ',' << width << ','
              << (order == FrameOrder::unsigned_magnitude ? "unsigned" : "signed") << ','
              << (second ? 2 : 1) << ',' << interval << ',' << input.size() << ',' << p.bits
              << ',' << bases.size() << ',' << signs.size() << ',' << magnitudes.size() << ','
              << sizeof(plan) << ',' << scratch.size() << ',' << retained << ',' << maximum
              << ',' << steps << ',' << plan_ns << ',' << pack_ns << ',' << sequential << ',' << permuted;
    hex_field(bases);
    hex_field(signs);
    hex_field(magnitudes);
    std::cout << '\n';
}
}  // namespace

int main(int argc, char** argv) try {
    constexpr auto usage = "usage: ddm-bench-deltas <1..20>";
    check(argc == 2, usage);
    unsigned repetitions = 0;
    const std::string_view arg(argv[1]);
    const auto end = arg.data() + arg.size();
    const auto parsed = std::from_chars(arg.data(), end, repetitions);
    check(parsed.ec == std::errc{} && parsed.ptr == end && repetitions && repetitions <= 20, usage);
    std::cout << "sample,distribution,width,order,predictor,interval,logical,bits,checkpoints,signs,"
                 "magnitudes,plan,scratch,retained,max_steps,steps,plan_ns,pack_ns,sequential_ns,"
                 "permuted_ns,checkpoint_hex,sign_hex,magnitude_hex\n";
    for (unsigned n = 1; n <= repetitions; ++n) {
        for (auto kind : distributions) {
            for (auto width : {1u, 8u, 17u}) {
                const auto input = generate(kind, width);
                for (auto order : {FrameOrder::unsigned_magnitude, FrameOrder::twos_complement}) {
                    for (auto interval : {1u, 2u, 16u, 128u}) {
                        measure<IntegerDeltaPlan>(n, kind, input, width, order, interval,
                            plan_integer_deltas, pack_integer_deltas, read_integer_delta_at);
                        measure<SecondDeltaPlan>(n, kind, input, width, order, interval,
                            plan_second_deltas, pack_second_deltas, read_second_delta_at);
                    }
                }
            }
        }
    }
    return std::cout.flush() ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
