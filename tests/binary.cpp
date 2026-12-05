// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/binary.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {

using ddm::BinaryError;
using enum BinaryError;
using B = std::byte;

void check(bool passed, const char* message) {
    if (!passed) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

void test_integer_widths() {
    constexpr std::array expected{
        B{0x01}, B{0x23}, B{0x45}, B{0x67}, B{0x89}, B{0xab}, B{0xcd}, B{0xef},
    };
    std::uint64_t value = 0;
    for (std::size_t width = 1; width <= expected.size(); ++width) {
        value |= std::to_integer<std::uint64_t>(expected[width - 1]) << (8 * (width - 1));

        std::array<B, 8> bytes{};
        ddm::BinaryWriter writer(bytes);
        check(writer.write_uint_le(width, value) == none, "write integer");
        check(writer.position() == width, "writer position");
        for (std::size_t i = 0; i < width; ++i) {
            check(bytes[i] == expected[i], "little-endian byte order");
        }

        ddm::BinaryReader reader(std::span{expected}.first(width));
        std::uint64_t decoded = 0;
        check(reader.read_uint_le(width, decoded) == none && decoded == value, "read integer");
        check(reader.position() == width, "reader position");
    }
}

void test_failures_preserve_state() {
    std::array bytes{B{0x42}, B{0x42}};
    ddm::BinaryWriter writer(bytes);
    check(writer.write_uint_le(0, 0) == invalid_width, "zero writer width");
    check(writer.write_uint_le(9, 0) == invalid_width, "large writer width");
    check(writer.write_uint_le(1, 256) == integer_overflow, "narrow integer overflow");
    check(writer.write_uint_le(3, 0) == insufficient_output, "short output");
    check(writer.position() == 0 && bytes == std::array{B{0x42}, B{0x42}}, "preserve output");
    check(writer.write_bytes({}) == none && writer.position() == 0, "write empty span");

    ddm::BinaryReader reader(bytes);
    std::uint64_t decoded = 42;
    check(reader.read_uint_le(0, decoded) == invalid_width, "zero reader width");
    check(reader.read_uint_le(9, decoded) == invalid_width, "large reader width");
    check(reader.read_uint_le(3, decoded) == truncated_input, "short input");
    std::span<const B> view = std::span{bytes}.first(1);
    check(reader.read_bytes(std::numeric_limits<std::size_t>::max(), view) == truncated_input,
          "oversized read");
    check(reader.position() == 0 && decoded == 42 && view.size() == 1, "preserve read state");
    check(reader.read_bytes(0, view) == none && view.empty(), "read empty span");
}

void test_wide_magnitudes() {
    std::array<B, 17> bytes{};
    bytes[0] = B{0x80};
    bytes[12] = B{0x81};
    ddm::BinaryReader reader(bytes);
    std::span<const B> view;
    check(reader.read_uint_magnitude(0, view) == invalid_width, "reject a zero magnitude width");
    check(reader.read_uint_magnitude(18, view) == truncated_input && reader.position() == 0,
          "preserve position on a truncated magnitude");
    check(reader.read_uint_magnitude(17, view) == none && view.data() == bytes.data(),
          "borrow a magnitude wider than native storage");
    std::uint64_t value = 42;
    check(ddm::narrow_uint_le(view, value) == integer_overflow && value == 42,
          "narrowing never discards significant high bytes");
    bytes[12] = B{0};
    check(ddm::narrow_uint_le(view, value) == none && value == 0x80, "accept zero extension during narrowing");

    std::array<B, 18> output;
    output.fill(B{0xff});
    ddm::BinaryWriter writer(output);
    bytes[16] = B{1};
    check(writer.write_uint_magnitude(16, view) == integer_overflow && writer.position() == 0 &&
          std::ranges::all_of(output, [](auto byte) { return byte == B{0xff}; }),
          "failed wide write preserves output and cursor");
    check(writer.write_uint_magnitude(18, view) == none && writer.position() == 18 &&
          output[16] == B{1} && output[17] == B{0}, "zero extend a wide magnitude");
    ddm::BinaryWriter overlapping(output);
    check(overlapping.write_bytes(std::span{output}.first(1)) == none &&
          overlapping.write_uint_magnitude(17, std::span{output}.first(17)) == none &&
          output[0] == B{0x80} && output[1] == B{0x80} && output[17] == B{1},
          "write an overlapping wide magnitude");
}

void test_overlapping_write() {
    std::array bytes{B{1}, B{2}, B{3}, B{4}};
    ddm::BinaryWriter writer(bytes);
    check(writer.write_uint_le(1, 1) == none, "advance before overlapping write");
    check(writer.write_bytes(std::span{bytes}.first(3)) == none, "copy overlapping bytes");
    check(bytes == std::array{B{1}, B{1}, B{2}, B{3}}, "overlapping write contents");
}

}  // namespace

int main() {
    test_integer_widths();
    test_failures_preserve_state();
    test_overlapping_write();
    test_wide_magnitudes();
}
