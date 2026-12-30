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
constexpr std::size_t count = 67;
constexpr std::array distributions{"constant", "cluster", "extremes", "noise"};

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

auto elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

void hex_field(View bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::cout << ',';
    for (auto b : bytes) {
        const auto n = std::to_integer<unsigned>(b);
        std::cout << digits[n >> 4] << digits[n & 15];
    }
}

UIntSlotState state(std::size_t i) {
    if (i % 7 == 0) return UIntSlotState::missing;
    if (i % 7 == 1) return UIntSlotState::null_value;
    return UIntSlotState::value;
}

void measure(unsigned sample, std::string_view kind, std::size_t bits, std::string_view mode) {
    const auto width = (bits + 7) / 8;
    const bool masked = mode == "masked";
    const bool frame = mode == "unsigned" || mode == "signed";
    const auto order = mode == "signed" ? FrameOrder::twos_complement : FrameOrder::unsigned_magnitude;
    Bytes input(count * width), present(masked ? (count + 7) / 8 : 0), valid(present.size());
    for (std::size_t i = 0; i < count; ++i) {
        if (masked) {
            const auto bit = static_cast<std::byte>(1u << (i % 8));
            if (state(i) == UIntSlotState::missing) continue;
            present[i / 8] |= bit;
            if (state(i) == UIntSlotState::null_value) continue;
            valid[i / 8] |= bit;
            if (i % 7 == 2) continue;  // Present numeric zero.
        }
        for (std::size_t j = 0; j < width; ++j) {
            std::size_t digit = 85;
            if (kind == "cluster" && j == 0) digit = 80 + i % 13;
            if (kind == "extremes") digit = (i % 2) * 255;
            if (kind == "noise") digit = (i * 73 + j * 47 + i * j) % 256;
            if (j + 1 == width && bits % 8) digit %= 1u << (bits % 8);
            input[i * width + j] = static_cast<std::byte>(digit);
        }
    }
    const UIntMasks masks{present, valid};
    IntegerFramePlan plan{count, bits, 0};
    const auto planning = Clock::now();
    if (frame) plan = std::get<IntegerFramePlan>(plan_integer_frame(input, width, order));
    else check(packed_uint_size(count, bits, plan.residual_bytes) == BinaryError::none, "size");
    const auto plan_ns = elapsed(planning);
    check(plan.count == count && plan.residual_bits && plan.residual_bits <= width * 8 &&
          plan.residual_bytes == (count * plan.residual_bits + 7) / 8, "dimensions");
    Bytes base(frame ? width : 0), data(plan.residual_bytes);
    const auto packing = Clock::now();
    if (frame) {
        check(std::get<IntegerFramePlan>(pack_integer_frame(input, width, order, base, data)) == plan,
              "frame packing");
    } else {
        const auto error = masked ? pack_optional_uint_bits(input, count, bits, masks, data)
                                  : pack_uint_bits(input, count, bits, data);
        check(error == BinaryError::none, "packing");
    }
    const auto pack_ns = elapsed(packing);
    OptionalUIntView view;
    const auto opening = Clock::now();
    if (masked) check(view.open(data, count, bits, masks) == BinaryError::none, "open");
    const auto open_ns = masked ? elapsed(opening) : 0;

    Bytes output(width);
    const Bytes sentinel(width, std::byte{42});
    const auto scan = [&](std::size_t stride) {
        const auto start = Clock::now();
        for (std::size_t n = 0; n < count; ++n) {
            const auto i = n * stride % count;
            if (masked) {
                output = sentinel;
                const auto result = std::get<UIntSlotState>(view.read(i, output));
                check(result == state(i), "state");
                if (result != UIntSlotState::value) {
                    check(output == sentinel, "nonvalue write");
                    continue;
                }
            } else {
                const auto error = frame ? read_integer_frame_at(base, data, plan, order, i, output)
                                         : unpack_uint_bits_at(data, count, bits, i, output);
                check(error == BinaryError::none, "read");
            }
            check(std::ranges::equal(output, View(input).subspan(i * width, width)), "slot");
        }
        return elapsed(start);
    };
    const auto sequential = scan(1);
    const auto permuted = scan(29);

    output = sentinel;
    auto short_out = std::span(output).first(width - 1);
    const auto read = [&](View bytes, std::span<std::byte> dest) {
        return frame ? read_integer_frame_at(base, bytes, plan, order, 2, dest)
                     : unpack_uint_bits_at(bytes, count, bits, 2, dest);
    };
    const auto error = masked ? std::get<BinaryError>(view.read(2, short_out)) : read(data, short_out);
    check(error == BinaryError::insufficient_output && output == sentinel, "short output");
    if (count * plan.residual_bits % 8) {
        auto dirty = data;
        dirty.back() |= std::byte{128};
        OptionalUIntView invalid;
        const auto failure = masked ? invalid.open(dirty, count, bits, masks) : read(dirty, output);
        check(failure == BinaryError::invalid_width && output == sentinel, "dirty padding");
    }

    const auto control = masked ? sizeof(view) : frame ? sizeof(FrameShape) : sizeof(PackedUIntShape);
    const auto mask_bytes = present.size() + valid.size();
    std::cout << sample << ',' << kind << ',' << bits << ',' << mode << ',' << input.size() << ','
              << plan.residual_bits << ',' << data.size() << ',' << base.size() << ',' << mask_bytes
              << ',' << control << ',' << control + data.size() + base.size() + mask_bytes << ','
              << plan_ns << ',' << pack_ns << ',' << open_ns << ',' << sequential << ',' << permuted;
    hex_field(base);
    hex_field(present);
    hex_field(valid);
    hex_field(data);
    std::cout << '\n';
}
}  // namespace

int main(int argc, char** argv) try {
    constexpr auto usage = "usage: ddm-bench-bits <1..20>";
    check(argc == 2, usage);
    unsigned repetitions = 0;
    const std::string_view arg(argv[1]);
    const auto end = arg.data() + arg.size();
    const auto parsed = std::from_chars(arg.data(), end, repetitions);
    check(parsed.ec == std::errc{} && parsed.ptr == end && repetitions && repetitions <= 20, usage);
    std::cout << "sample,distribution,bits,mode,logical,packed_bits,packed,base,masks,control,"
                 "retained,plan_ns,pack_ns,open_ns,sequential_ns,permuted_ns,base_hex,present_hex,"
                 "valid_hex,packed_hex\n";
    for (unsigned n = 1; n <= repetitions; ++n)
        for (auto kind : distributions)
            for (auto bits : {1u, 7u, 8u, 9u, 63u, 64u, 65u, 129u, 136u})
                for (auto mode : {"direct", "masked", "unsigned", "signed"})
                    measure(n, kind, bits, mode);
    return std::cout.flush() ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
