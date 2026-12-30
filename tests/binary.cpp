// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/binary.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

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

void test_checked_arithmetic_and_narrowing() {
    constexpr auto u64_max = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t out64 = 77;
    check(ddm::checked_add<std::uint64_t>(u64_max - 5, 5, out64) == none && out64 == u64_max,
          "checked_add exact boundary");
    check(ddm::checked_add<std::uint64_t>(u64_max, 1, out64) == integer_overflow && out64 == u64_max,
          "checked_add count+1 overflow preserves output");

    out64 = 99;
    check(ddm::checked_sub<std::uint64_t>(10, 4, out64) == none && out64 == 6, "checked_sub");
    check(ddm::checked_sub<std::uint64_t>(4, 5, out64) == integer_overflow && out64 == 6,
          "checked_sub underflow preserves output");

    check(ddm::checked_mul<std::uint64_t>(u64_max / 3, 3, out64) == none, "checked_mul exact");
    const auto saved = out64;
    check(ddm::checked_mul<std::uint64_t>(u64_max / 3 + 1, 3, out64) == integer_overflow && out64 == saved,
          "checked_mul overflow preserves output");

    check(ddm::checked_ceil_div<std::uint64_t>(0, 8, out64) == none && out64 == 0, "ceil div zero");
    check(ddm::checked_ceil_div<std::uint64_t>(1, 8, out64) == none && out64 == 1, "ceil div 1/8");
    check(ddm::checked_ceil_div<std::uint64_t>(8, 8, out64) == none && out64 == 1, "ceil div 8/8");
    check(ddm::checked_ceil_div<std::uint64_t>(9, 8, out64) == none && out64 == 2, "ceil div 9/8");
    check(ddm::checked_ceil_div<std::uint64_t>(u64_max, 8, out64) == none &&
          out64 == u64_max / 8 + 1, "ceil div at uint64 max does not wrap");
    check(ddm::checked_ceil_div<std::uint64_t>(10, 0, out64) == invalid_width &&
          out64 == u64_max / 8 + 1, "ceil div rejects zero denominator");

    std::size_t out_sz = 13;
    check(ddm::narrow_to_size(42, out_sz) == none && out_sz == 42, "narrow_to_size valid");
    if constexpr (sizeof(std::size_t) < sizeof(std::uint64_t)) {
        check(ddm::narrow_to_size(static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()) + 1, out_sz) ==
                  integer_overflow && out_sz == 42, "narrow_to_size rejects unaddressable value");
    }

    constexpr std::array wide_overflow{B{1}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{1}};
    check(ddm::narrow_uint_le_size(wide_overflow, out_sz) == integer_overflow && out_sz == 42,
          "narrow_uint_le_size preserves output on overflow");
    constexpr std::array wide_ok{B{0x34}, B{0x12}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}};
    check(ddm::narrow_uint_le_size(wide_ok, out_sz) == none && out_sz == 0x1234,
          "narrow_uint_le_size accepts zero-extended magnitude");

    check(ddm::min_uint_width(0) == 1 && ddm::min_uint_width(255) == 1 &&
          ddm::min_uint_width(256) == 2 && ddm::min_uint_width(65535) == 2 &&
          ddm::min_uint_width(65536) == 3 && ddm::min_uint_width(u64_max) == 8,
          "min_uint_width boundaries");
}

void test_bounded_subcursors() {
    constexpr std::array frame{
        B{0xaa}, B{0x02}, B{0x10}, B{0x20}, B{0xbb}, B{0xcc},
    };
    ddm::BinaryReader root(frame, 100);
    check(root.size() == 6 && root.remaining() == 6 && !root.at_end() &&
          root.origin() == 100 && root.absolute_position() == 100, "initial root cursor metadata");
    check(root.skip(1) == none && root.absolute_position() == 101, "skip advances absolute position");
    std::uint64_t child_len = 0;
    check(root.read_uint_le(1, child_len) == none && child_len == 2, "read child length");

    ddm::BinaryReader child(std::span<const B>{});
    check(root.read_subreader(child_len, child) == none && root.position() == 4 &&
          child.origin() == 102 && child.size() == 2 && child.absolute_position() == 102,
          "read_subreader isolates child and preserves diagnostic origin");
    std::uint64_t val = 0;
    check(child.read_uint_le(2, val) == none && val == 0x2010 && child.at_end() &&
          child.absolute_position() == 104, "child decodes bounded bytes");
    check(child.read_uint_le(1, val) == truncated_input && val == 0x2010 && child.at_end(),
          "child cannot consume sibling bytes past its boundary");

    // Failed subreader / seek / skip must leave both parent and child untouched.
    ddm::BinaryReader untouched(std::span{frame}.first(1), 7);
    check(root.read_subreader(3, untouched) == truncated_input && root.position() == 4 &&
          untouched.origin() == 7 && untouched.size() == 1,
          "failed read_subreader preserves parent and output child");
    check(root.seek(10) == truncated_input && root.position() == 4, "failed seek preserves position");
    check(root.skip(10) == truncated_input && root.position() == 4, "failed skip preserves position");
    check(root.seek(2) == none && root.position() == 2, "valid seek updates position");

    ddm::BinaryReader overflow_origin(frame, std::numeric_limits<std::uint64_t>::max() - 2);
    check(overflow_origin.subreader(2, 2, untouched) == integer_overflow &&
          untouched.origin() == 7, "subreader rejects absolute diagnostic end overflow");
    std::span<const B> sub;
    check(ddm::checked_subspan(std::span<const B>{frame}, std::numeric_limits<std::uint64_t>::max(), 1, sub) ==
          integer_overflow, "checked_subspan rejects offset+length wrap");

    std::array<B, 6> writable{};
    ddm::BinaryWriter writer(writable);
    ddm::BinaryWriter child_writer(std::span<B>{});
    check(writer.subwriter(1, 3, child_writer) == none && child_writer.size() == 3,
          "create bounded subwriter");
    check(child_writer.write_uint_le(2, 0x1234) == none && child_writer.write_uint_le(1, 0x56) == none &&
          child_writer.at_end(), "subwriter fills bounded slice");
    check(child_writer.write_uint_le(1, 1) == insufficient_output && child_writer.position() == 3,
          "subwriter cannot overwrite neighboring bytes");
    check(writer.seek(10) == insufficient_output && writer.position() == 0 &&
          writable[1] == B{0x34} && writable[2] == B{0x12} && writable[3] == B{0x56} &&
          writable[4] == B{0}, "failed writer seek preserves state and subwriter respects boundaries");
}

void test_uint_bits() {
    using Bytes = std::vector<B>;
    const auto exact = [](std::size_t bits, const Bytes& slots, const Bytes& expected) {
        const auto stride = (bits + 7) / 8;
        const auto count = slots.size() / stride;
        Bytes packed(expected.size(), B{255});
        check(ddm::pack_uint_bits(slots, count, bits, packed) == none && packed == expected,
              "exact packed UINT bytes");
        for (std::size_t i = count; i-- > 0;) {
            Bytes slot(stride, B{255});
            check(ddm::unpack_uint_bits_at(expected, count, bits, i, slot) == none &&
                  std::equal(slot.begin(), slot.end(), slots.data() + i * stride), "exact UINT extraction");
        }
    };
    exact(9, {B{1},B{0},B{1},B{0},B{0},B{1},B{7},B{0}},
          {B{1},B{2},B{0},B{60},B{0}});
    // Two slots, each with its lowest and highest bit set.
    for (const auto bits : {65u, 129u, 257u}) {
        const auto stride = (bits + 7) / 8;
        Bytes slots(stride * 2);
        slots[0] = slots[stride - 1] = slots[stride] = slots.back() = B{1};
        Bytes expected(2 * stride - 1);
        expected.front() = B{1};
        expected[stride - 1] = B{3};
        expected.back() = B{2};
        exact(bits, slots, expected);
    }

    // Independent scalar oracle, one bit at a time.
    constexpr std::size_t count = 11;
    for (std::size_t bits = 1; bits <= 264; ++bits) {
        const auto stride = (bits + 7) / 8;
        Bytes slots(count * stride);
        Bytes oracle((bits * count + 7) / 8);
        for (std::size_t i = 0; i < count; ++i) {
            for (std::size_t bit = 0; bit < bits; ++bit) {
                if (i == 0 || (i > 1 && (bit * 17 + i * 23 + bits) % 31 < 15)) continue;
                slots[i * stride + bit / 8] |= static_cast<B>(1u << (bit % 8));
                const auto pos = i * bits + bit;
                oracle[pos / 8] |= static_cast<B>(1u << (pos % 8));
            }
        }
        std::size_t length = 0;
        check(ddm::packed_uint_size(count, bits, length) == none && length == oracle.size(),
              "packed UINT extent");
        exact(bits, slots, oracle);
    }
}

void test_uint_bit_limits() {
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    std::size_t size = 42;
    check(ddm::packed_uint_size(0, 0, size) == invalid_width && size == 42 &&
          ddm::packed_uint_size(2, limit, size) == integer_overflow && size == 42 &&
          ddm::packed_uint_size(1, limit, size) == none && size == limit / 8 + 1,
          "checked packed UINT sizes");
    const std::array slots{B{1}, B{7}, B{4}};
    std::array out{B{99}, B{99}, B{99}, B{99}};
    const auto saved = out;
    check(ddm::pack_uint_bits({}, 0, limit, out) == none &&
          ddm::pack_uint_bits({}, 0, 0, out) == invalid_width &&
          ddm::pack_uint_bits({}, 2, limit, out) == integer_overflow &&
          ddm::pack_uint_bits(slots, 4, 3, out) == truncated_input &&
          ddm::pack_uint_bits(slots, 2, 3, out) == invalid_width &&
          ddm::pack_uint_bits(slots, 3, 3, std::span{out}.first(1)) == insufficient_output &&
          ddm::pack_uint_bits(slots, 3, 2, out) == integer_overflow && out == saved,
          "rejected packing preserves bytes");
    check(ddm::pack_uint_bits({}, 0, 8, {}) == none &&
          ddm::pack_uint_bits(std::span{out}.first(2), 2, 8, std::span{out}.subspan(1)) == invalid_width &&
          ddm::unpack_uint_bits_at(out, 4, 8, 2, out) == invalid_width && out == saved,
          "overlapping bit buffers rejected");
    const std::array dirty{B{57}, B{3}};
    check(ddm::unpack_uint_bits_at({}, 0, 5, 0, out) == truncated_input &&
          ddm::unpack_uint_bits_at({}, limit, 2, 0, out) == integer_overflow &&
          ddm::unpack_uint_bits_at(dirty, 3, 3, limit, out) == truncated_input &&
          ddm::unpack_uint_bits_at(dirty, 3, 3, 0, out) == invalid_width &&
          ddm::unpack_uint_bits_at(dirty, 3, 7, 1, out) == truncated_input &&
          ddm::unpack_uint_bits_at(dirty, 2, 8, 1, {}) == insufficient_output && out == saved,
          "rejected extraction preserves bytes");
    check(ddm::pack_uint_bits(slots, 3, 3, std::span{out}.subspan(1)) == none &&
          out == std::array{B{99}, B{57}, B{1}, B{99}}, "packing guards");
    auto result = saved;
    check(ddm::unpack_uint_bits_at(std::span{out}.subspan(1, 2), 3, 3, 2,
                                   std::span{result}.subspan(1)) == none &&
          result == std::array{B{99}, B{4}, B{99}, B{99}}, "extraction guards");
}

void test_optional_uint_bits() {
    using State = ddm::UIntSlotState;
    using Bytes = std::vector<B>;
    ddm::OptionalUIntView view;
    const std::array slots{B{0}, B{0}, B{0}, B{1}};
    const std::array present{B{15}}, valid{B{13}};
    const ddm::UIntMasks masks{present, valid};
    std::array encoded{B{255}, B{99}};
    check(ddm::pack_optional_uint_bits(slots, 4, 1, masks, encoded) == none &&
          encoded == std::array{B{8}, B{99}}, "exact nullable UINT bytes");
    check(view.open(std::span{encoded}.first(1), 4, 1, masks) == none, "open nullable UINTs");
    std::array slot{B{99}};
    check(std::get<State>(view.read(1, slot)) == State::null_value && slot[0] == B{99} &&
          std::get<State>(view.read(0, slot)) == State::value && slot[0] == B{0} &&
          std::get<State>(view.read(2, slot)) == State::value && slot[0] == B{0} &&
          std::get<State>(view.read(3, slot)) == State::value && slot[0] == B{1},
          "explicit NULL differs from zero");

    constexpr std::size_t count = 19;
    // Missing, NULL, zero, maximum and patterned values repeat across mask bytes.
    const Bytes presence{B{222}, B{123}, B{7}}, validity{B{156}, B{115}, B{6}};
    const ddm::UIntMasks mixed{presence, validity};
    for (std::size_t bits = 1; bits <= 264; ++bits) {
        const auto stride = (bits + 7) / 8;
        Bytes raw(count * stride), expected((count * bits + 7) / 8);
        for (std::size_t i = 0; i < count; ++i) {
            for (std::size_t b = 0; b < bits; ++b) {
                if (i % 5 < 3 || (i % 5 == 4 && b % 3 == 0)) continue;
                raw[i * stride + b / 8] |= static_cast<B>(1u << (b % 8));
                const auto pos = i * bits + b;
                expected[pos / 8] |= static_cast<B>(1u << (pos % 8));
            }
        }
        Bytes packed(expected.size(), B{255});
        check(ddm::pack_optional_uint_bits(raw, count, bits, mixed, packed) == none &&
              packed == expected, "optional UINT scalar oracle");
        check(view.open(packed, count, bits, mixed) == none, "open mixed UINTs");
        for (std::size_t i = count; i-- > 0;) {
            Bytes out(stride + 1, B{99});
            const auto state = std::get<State>(view.read(i, out));
            check(state == (i % 5 == 0 ? State::missing : i % 5 == 1 ? State::null_value : State::value),
                  "optional UINT ordinal state");
            if (state == State::value) {
                check(std::equal(out.begin(), out.end() - 1, raw.data() + i * stride) &&
                      out.back() == B{99}, "optional UINT payload");
            } else {
                check(out == Bytes(stride + 1, B{99}), "nonvalue preserves destination");
            }
        }
    }
}

void test_optional_uint_errors() {
    using State = ddm::UIntSlotState;
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    std::array present{B{5}}, valid{B{1}};
    const ddm::UIntMasks masks{present, valid};
    std::array packed{B{7}, B{0}};
    const std::array slots{B{7}, B{0}, B{0}};
    std::array out{B{99}, B{99}};
    const auto saved = out;
    ddm::OptionalUIntView view;
    check(view.open({}, 0, limit, {}) == none &&
          ddm::pack_optional_uint_bits({}, 0, limit, {}, out) == none &&
          std::get<BinaryError>(view.read(0, out)) == truncated_input, "empty optional UINTs");
    check(view.open(packed, 3, 3, masks) == none &&
          std::get<State>(view.read(1, {})) == State::missing &&
          std::get<State>(view.read(2, {})) == State::null_value, "nonvalues need no storage");
    const std::array dirty{B{133}}, outside{B{3}}, dirty_valid{B{129}};
    for (auto bad : {ddm::UIntMasks{dirty, valid}, ddm::UIntMasks{present, outside},
                     ddm::UIntMasks{present, dirty_valid}, ddm::UIntMasks{packed, valid}}) {
        check(view.open(packed, 3, 3, bad) == invalid_width &&
              ddm::pack_optional_uint_bits(slots, 3, 3, bad, out) == invalid_width &&
              out == saved, "reject invalid optional masks");
    }
    for (const auto& bad : {std::array{B{15}, B{0}}, std::array{B{7}, B{1}}, std::array{B{7}, B{2}}}) {
        check(view.open(bad, 3, 3, masks) == invalid_width, "reject missing, NULL and tail garbage");
    }
    for (const auto& bad : {std::array{B{7}, B{1}, B{0}}, std::array{B{7}, B{0}, B{1}}}) {
        check(ddm::pack_optional_uint_bits(bad, 3, 3, masks, out) == invalid_width &&
              out == saved, "reject nonzero raw filler");
    }
    check(view.open({}, 3, 3, masks) == truncated_input &&
          view.open(packed, 3, 3, {}) == truncated_input &&
          view.open({}, 0, 0, {}) == invalid_width &&
          view.open({}, limit, 2, {}) == integer_overflow &&
          ddm::pack_optional_uint_bits({}, limit, 2, {}, out) == integer_overflow &&
          ddm::pack_optional_uint_bits({}, 3, 3, masks, out) == truncated_input &&
          ddm::pack_optional_uint_bits(slots, 3, 3, {}, out) == truncated_input &&
          ddm::pack_optional_uint_bits(slots, 3, 3, masks, std::span{out}.first(1)) == insufficient_output &&
          ddm::pack_optional_uint_bits(std::array{B{8}, B{0}, B{0}}, 3, 3, masks, out) == integer_overflow &&
          out == saved, "optional UINT bounds");
    std::array zeros{B{0}, B{0}, B{0}};
    check(ddm::pack_optional_uint_bits(zeros, 3, 1, masks, present) == invalid_width &&
          ddm::pack_optional_uint_bits(zeros, 3, 1, masks, valid) == invalid_width &&
          ddm::pack_optional_uint_bits(zeros, 3, 1, masks, zeros) == invalid_width &&
          std::get<BinaryError>(view.read(0, present)) == invalid_width &&
          std::get<BinaryError>(view.read(0, valid)) == invalid_width &&
          std::get<BinaryError>(view.read(0, packed)) == invalid_width &&
          present[0] == B{5} && valid[0] == B{1} && packed[0] == B{7}, "optional overlap");
    check(std::get<BinaryError>(view.read(limit, out)) == truncated_input &&
          std::get<BinaryError>(view.read(0, {})) == insufficient_output && out == saved &&
          std::get<State>(view.read(0, out)) == State::value && out[0] == B{7} && out[1] == B{99},
          "failed opens preserve optional view");
}

void test_integer_frames() {
    using Bytes = std::vector<B>;
    using enum ddm::FrameOrder;
    const auto exact = [](ddm::FrameOrder order, const Bytes& slots, const Bytes& base,
                          std::size_t bits, const Bytes& packed) {
        const auto width = base.size();
        const auto plan = std::get<ddm::IntegerFramePlan>(ddm::plan_integer_frame(slots, width, order));
        check(plan.count == slots.size() / width && plan.residual_bits == bits &&
              plan.residual_bytes == packed.size(), "integer frame plan");
        Bytes low(width + 1, B{99}), residuals(packed.size() + 1, B{99});
        const auto result = std::get<ddm::IntegerFramePlan>(
            ddm::pack_integer_frame(slots, width, order, low, residuals));
        check(result == plan && low.back() == B{99} && residuals.back() == B{99} &&
              std::equal(base.begin(), base.end(), low.begin()) &&
              std::equal(packed.begin(), packed.end(), residuals.begin()), "integer frame exact bytes");
        for (auto i = plan.count; i-- > 0;) {
            Bytes out(width + 1, B{99});
            check(ddm::read_integer_frame_at(base, packed, plan, order, i, out) == none &&
                  std::equal(out.begin(), out.end() - 1, slots.data() + i * width) &&
                  out.back() == B{99}, "integer frame reconstruction");
        }
    };
    exact(unsigned_magnitude, {B{64},B{66},B{15}, B{65},B{66},B{15},
                               B{69},B{66},B{15}, B{73},B{66},B{15}},
          {B{64},B{66},B{15}}, 4, {B{16},B{149}});
    exact(twos_complement, {B{127},B{255}, B{255},B{255}, B{0},B{0}, B{1},B{0}, B{128},B{0}},
          {B{127},B{255}}, 9, {B{0},B{0},B{5},B{18},B{20},B{16}});
    exact(twos_complement, {B{252},B{246},B{253}}, {B{246}}, 3, {B{198},B{1}});
    exact(unsigned_magnitude, {B{255}, B{255}, B{255}}, {B{255}}, 1, {B{0}});
    exact(twos_complement, {B{128}}, {B{128}}, 1, {B{0}});
    for (std::size_t width : {9u, 17u, 33u}) {
        // A one-bit difference crossing every lower byte.
        Bytes base(width, B{255}), upper(width);
        base.back() = B{1};
        upper.back() = B{2};
        Bytes slots = upper;
        slots.insert(slots.end(), base.begin(), base.end());
        exact(unsigned_magnitude, slots, base, 1, {B{1}});
        // Signed maximum followed by minimum requires every residual bit.
        base.assign(width, B{0});
        base.back() = B{128};
        slots.assign(width, B{255});
        slots.back() = B{127};
        slots.insert(slots.end(), base.begin(), base.end());
        Bytes residuals(2 * width);
        std::fill_n(residuals.begin(), width, B{255});
        exact(twos_complement, slots, base, 8 * width, residuals);
    }
}

void test_frame_limits() {
    using enum ddm::FrameOrder;
    using Plan = ddm::IntegerFramePlan;
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    constexpr auto unknown = static_cast<ddm::FrameOrder>(99);
    std::array slots{B{1}, B{2}, B{3}};
    const auto original = slots;
    std::array base{B{99}, B{99}}, packed{B{99}, B{99}};
    const auto saved = base;
    const auto rejected = [&](auto result, BinaryError error) {
        check(std::get<BinaryError>(result) == error && slots == original && base == saved &&
              packed == saved, "integer frame atomic rejection");
    };
    rejected(ddm::plan_integer_frame({}, 1, unsigned_magnitude), invalid_width);
    rejected(ddm::plan_integer_frame(slots, 0, unsigned_magnitude), invalid_width);
    rejected(ddm::plan_integer_frame(slots, 2, unsigned_magnitude), invalid_width);
    rejected(ddm::plan_integer_frame(slots, 1, unknown), invalid_width);
    rejected(ddm::pack_integer_frame(slots, 1, unsigned_magnitude, {}, packed), insufficient_output);
    rejected(ddm::pack_integer_frame(slots, 1, unsigned_magnitude, base, {}), insufficient_output);
    rejected(ddm::pack_integer_frame(slots, 1, unsigned_magnitude, slots, packed), invalid_width);
    rejected(ddm::pack_integer_frame(slots, 1, unsigned_magnitude, base, slots), invalid_width);
    rejected(ddm::pack_integer_frame(slots, 1, unsigned_magnitude, base, base), invalid_width);

    const Plan plan{3, 2, 1};
    std::array low{B{1}}, payload{B{36}};
    const auto read = [&](Plan shape, std::span<const B> data) {
        return ddm::read_integer_frame_at(low, data, shape, unsigned_magnitude, 0, base);
    };
    check(read({limit, 2, 1}, payload) == integer_overflow &&
          read({0, 1, 0}, {}) == invalid_width && read({1, 0, 0}, {}) == invalid_width &&
          read({1, 9, 2}, packed) == invalid_width && read({3, 2, 2}, payload) == invalid_width &&
          read(plan, {}) == truncated_input && read(plan, packed) == invalid_width &&
          read(plan, std::array{B{100}}) == invalid_width && base == saved, "frame shape errors");
    check(ddm::read_integer_frame_at(low, payload, plan, unknown, 0, base) == invalid_width &&
          ddm::read_integer_frame_at(low, payload, plan, unsigned_magnitude, limit, base) == truncated_input &&
          ddm::read_integer_frame_at(low, payload, plan, unsigned_magnitude, 0, {}) == insufficient_output &&
          ddm::read_integer_frame_at(low, payload, plan, unsigned_magnitude, 1, low) == invalid_width &&
          ddm::read_integer_frame_at(low, payload, plan, unsigned_magnitude, 1, payload) == invalid_width &&
          low[0] == B{1} && payload[0] == B{36} && base == saved, "frame lookup guards");
    const std::array one{B{1}};
    for (auto order : {unsigned_magnitude, twos_complement}) {
        const std::array maximum{B{255}, order == unsigned_magnitude ? B{255} : B{127}};
        check(ddm::read_integer_frame_at(maximum, one, {1, 1, 1}, order, 0, base) == integer_overflow &&
              base == saved, "frame sum overflow preserves low byte");
    }
}

void test_integer_deltas() {
    using Bytes = std::vector<B>;
    using enum ddm::FrameOrder;
    const auto exact = [](const Bytes& slots, std::size_t width, ddm::FrameOrder order,
                          std::size_t interval, std::size_t bits, const Bytes& checkpoints,
                          const Bytes& signs, const Bytes& magnitudes) {
        const auto plan = std::get<ddm::IntegerDeltaPlan>(
            ddm::plan_integer_deltas(slots, width, order, interval));
        check(plan.count == slots.size() / width && plan.bits == bits &&
              plan.checkpoint_bytes == checkpoints.size() && plan.sign_bytes == signs.size() &&
              plan.magnitude_bytes == magnitudes.size(), "delta dimensions");
        Bytes starts(checkpoints.size() + 1, B{99}), flags(signs.size() + 1, B{99});
        Bytes data(magnitudes.size() + 1, B{99});
        const auto actual = std::get<ddm::IntegerDeltaPlan>(
            ddm::pack_integer_deltas(slots, width, order, interval, starts, flags, data));
        check(plan == actual && starts.back() == B{99} && flags.back() == B{99} && data.back() == B{99} &&
              std::equal(checkpoints.begin(), checkpoints.end(), starts.begin()) &&
              std::equal(signs.begin(), signs.end(), flags.begin()) &&
              std::equal(magnitudes.begin(), magnitudes.end(), data.begin()), "delta exact bytes");
        Bytes scratch(width);
        for (auto i = plan.count; i-- > 0;) {
            const auto steps = i % interval;
            Bytes out(width + 1, B{99});
            if (steps) {
                check(ddm::read_integer_delta_at(checkpoints, signs, magnitudes, plan, i,
                      steps - 1, scratch, out) == work_limit && out == Bytes(width + 1, B{99}),
                      "short delta replay budget");
            }
            check(ddm::read_integer_delta_at(checkpoints, signs, magnitudes, plan, i,
                  steps, scratch, out) == none && out.back() == B{99} &&
                  std::equal(out.begin(), out.end() - 1, slots.data() + i * width), "delta ordinal");
        }
    };
    exact({B{100}, B{102}, B{105}, B{109}}, 1, unsigned_magnitude, 4, 3,
          {B{100}}, {B{0}}, {B{26}, B{1}});
    exact({B{3}, B{1}, B{1}, B{255}, B{252}, B{255}, B{0}}, 1, unsigned_magnitude, 3, 2,
          {B{3}, B{255}, B{0}}, {B{5}}, {B{242}});
    exact({B{255}, B{1}, B{254}}, 1, twos_complement, 9, 2, {B{255}}, {B{2}}, {B{14}});
    exact({B{0}, B{255}}, 1, twos_complement, 1, 1, {B{0}, B{255}}, {}, {});
    exact({B{7}, B{7}, B{7}}, 1, unsigned_magnitude, 4, 1, {B{7}}, {B{0}}, {B{0}});
    for (std::size_t width : {9u, 17u, 33u}) {
        Bytes low(width), high(width, B{255});
        low.back() = B{128};
        high.back() = B{127};
        Bytes slots = high;
        slots.insert(slots.end(), low.begin(), low.end());
        slots.insert(slots.end(), high.begin(), high.end());
        exact(slots, width, twos_complement, 3, width * 8, high, {B{1}}, Bytes(2 * width, B{255}));
        low.assign(width, B{255});
        low.back() = B{0};
        high.assign(width, B{0});
        high.back() = B{1};
        slots = low;
        slots.insert(slots.end(), high.begin(), high.end());
        slots.insert(slots.end(), low.begin(), low.end());
        exact(slots, width, unsigned_magnitude, 3, 1, low, {B{2}}, {B{3}});
    }
}

void test_capacity() {
    using namespace ddm;
    using enum OverflowPolicy;
    using enum CapacityKind;
    using Bytes = std::vector<B>;
    using View = std::span<const B>;
    constexpr EncodingLimits limits{8, 64, 512, 0};
    const Bytes abc{B{65}, B{66}, B{67}}, two{B{255}, B{0}}, four(4, B{1});
    const std::array<View, 4> values{View{}, two, abc, four};
    const CapacityPolicy policy{2, chunked, 2};
    const auto plan = std::get<CapacityPlan>(plan_capacity(std::span(values), policy, limits));
    check(plan == CapacityPlan{4, 9, 8, 8, 16 + 4 * sizeof(CapacityRecord)}, "capacity plan");
    constexpr CapacityRecord sentinel{local,99,99};
    std::array<CapacityRecord, 5> records{};
    records.back() = sentinel;
    Bytes data(17, B{99});
    check(std::get<CapacityPlan>(pack_capacity(std::span(values), policy, limits, records, data)) == plan &&
          records == std::array{CapacityRecord{local,0,0}, CapacityRecord{local,2,0},
                                CapacityRecord{chunks,3,0}, CapacityRecord{chunks,4,4}, sentinel} &&
          data == Bytes({B{0},B{0},B{255},B{0},B{0},B{0},B{0},B{0},
                         B{65},B{66},B{67},B{0},B{1},B{1},B{1},B{1},B{99}}), "capacity bytes");
    const CapacityTable source{policy, std::span(records).first(4), View(data).first(16)};
    const auto matches = [&](CapacityTable table) {
        for (std::size_t i = 0; i < values.size(); ++i) {
            check(std::ranges::equal(std::get<View>(read_capacity(table, i, limits)), values[i]), "capacity read");
        }
    };
    matches(source);
    check(std::ranges::equal(std::get<View>(read_capacity_chunk(source, 2, 1, limits)), View(abc).last(1)),
          "short final chunk");
    std::array<CapacityRecord, 4> moved{};
    Bytes target(16, B{99});
    for (auto next : {CapacityPolicy{1, whole}, CapacityPolicy{4, fixed}, CapacityPolicy{2, whole}}) {
        const auto estimate = std::get<CapacityPlan>(plan_capacity(source, next, limits));
        check(std::get<CapacityPlan>(pack_capacity(source, next, limits, moved, target)) == estimate,
              "relocation plan");
        matches({next, moved, View(target).first(estimate.inline_bytes + estimate.tail_bytes)});
    }
    check(moved[2] == CapacityRecord{external,3,0} && moved[3] == CapacityRecord{external,4,3} &&
          target[4] == B{0} && target[5] == B{0} && std::ranges::equal(View(target).subspan(8,3), abc),
          "schema capacity example");
}

void test_capacity_limits() {
    using namespace ddm;
    using enum OverflowPolicy;
    using enum CapacityKind;
    using View = std::span<const B>;
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    constexpr EncodingLimits all{limit,limit,limit,0};
    constexpr auto stored = 10 + 2 * sizeof(CapacityRecord);
    constexpr EncodingLimits exact{2,5,stored,0};
    constexpr CapacityPolicy policy{1,chunked,4};
    std::array<CapacityRecord, 2> records{CapacityRecord{chunks,2,0}, CapacityRecord{chunks,3,4}};
    std::array<B, 10> data{B{0},B{0},B{1},B{2},B{0},B{0},B{3},B{4},B{5},B{0}};
    const CapacityTable source{policy, records, data};
    check(std::get<CapacityPlan>(validate_capacity(source, exact)).stored_bytes == stored &&
          std::get<View>(read_capacity_chunk(source, 0, 0, exact)).size() == 2 &&
          std::get<BinaryError>(read_capacity_chunk(source, 0, limit, exact)) == truncated_input &&
          std::get<BinaryError>(read_capacity(source, 2, exact)) == truncated_input, "exact capacity bounds");
    for (const auto small : {EncodingLimits{1,5,stored,0}, EncodingLimits{2,4,stored,0},
                             EncodingLimits{2,5,stored-1,0}}) {
        check(std::get<BinaryError>(validate_capacity(source, small)) == work_limit, "capacity budget");
    }
    const auto original = records;
    const auto saved = data;
    auto index = records;
    auto out = data;
    out.fill(B{99});
    const auto sentinel = out;
    const auto reject = [&](auto result, BinaryError expected = invalid_width) {
        check(std::get<BinaryError>(result) == expected && index == original && out == sentinel,
              "capacity failure preserves destination");
    };
    for (auto bad : {CapacityPolicy{0,whole}, CapacityPolicy{1,chunked}, CapacityPolicy{1,fixed,2},
                     CapacityPolicy{1,static_cast<OverflowPolicy>(99)}, CapacityPolicy{2,fixed}}) {
        reject(pack_capacity(source, bad, all, index, out));
    }
    reject(pack_capacity(source, {limit,whole}, all, index, out), integer_overflow);
    reject(pack_capacity(source, {1,chunked,limit}, all, index, out), integer_overflow);
    reject(pack_capacity(source, policy, all, index, std::span(out).first(9)), insufficient_output);
    reject(pack_capacity(source, policy, all, {}, out), insufficient_output);
    reject(pack_capacity(source, policy, all, records, out));
    reject(pack_capacity(source, policy, all, index, data));
    reject(pack_capacity(source, policy, all, index, std::as_writable_bytes(std::span(index))));
    std::array<View, 2> raw{View(data).first(2), View(out).first(3)};
    reject(pack_capacity(std::span(raw), policy, all, index, out));
    reject(pack_capacity(std::span(raw), policy, all, index, std::as_writable_bytes(std::span(raw))));
    check(records == original && data == saved, "capacity alias protection");
    for (auto bad : {CapacityRecord{chunks,3,3}, CapacityRecord{chunks,3,5}, CapacityRecord{chunks,3,limit},
                     CapacityRecord{external,3,4}, CapacityRecord{static_cast<CapacityKind>(99),3,4}}) {
        records[1] = bad;
        reject(read_capacity(source, 0, all));
        reject(pack_capacity(source, policy, all, index, out));
    }
    records = original;
    records[1].length = limit;
    reject(validate_capacity(source, all), integer_overflow);
    records = original;
    for (auto i : {0u, 1u, 4u, 9u}) {
        data[i] = B{1};
        reject(pack_capacity(source, policy, all, index, out));
        data[i] = B{0};
    }
    reject(validate_capacity({policy, records, View(data).first(9)}, all), truncated_input);
    reject(validate_capacity({policy, std::span(records).first(1), data}, all));
    records[0] = {local,0,0};
    const CapacityTable empty_slot{{1,fixed}, std::span(records).first(1), View(data).first(1)};
    reject(read_capacity_chunk(empty_slot, 0, 0, all));
    data[0] = B{1};
    reject(validate_capacity(empty_slot, all));
    check(std::get<CapacityPlan>(pack_capacity(std::span<const View>{}, policy, {}, {}, {})) ==
          CapacityPlan{}, "empty capacity table");
}

void test_physical_layouts() {
    using namespace ddm;
    constexpr EncodingLimits limits{20, 100, 256, 0};
    const auto size = [&](PhysicalDescriptor d) {
        return std::get<PhysicalSize>(measure_physical(d, limits));
    };
    const auto at = [&](PhysicalDescriptor d, std::size_t bytes, std::size_t i) {
        return std::get<PhysicalRange>(locate_physical(d, bytes, i, limits));
    };
    const std::array<std::size_t, 3> lengths{0, 3, 1};
    const PhysicalDescriptor small{SmallInlineLayout{3, lengths}};
    const auto side = lengths.size() * sizeof(std::size_t);
    check(size(small) == PhysicalSize{3, 4, 9, side, 9 + side} &&
          at(small, 9, 0) == PhysicalRange{true, 0, 0} &&
          at(small, 9, 1) == PhysicalRange{true, 3, 3} &&
          at(small, 9, 2) == PhysicalRange{true, 6, 1}, "inline lengths");
    const std::array<std::size_t, 3> indices{0, 2, 6};
    const PhysicalDescriptor sparse{SparseLayout{7, 2, indices}};
    check(size(sparse) == PhysicalSize{7, 14, 6, side, 6 + side} &&
          at(sparse, 6, 1) == PhysicalRange{false, 0, 0} &&
          at(sparse, 6, 6) == PhysicalRange{true, 4, 2}, "sparse gap and last index");
    const PhysicalDescriptor grid{TiledLayout{3, 5, 2, 3, 2}};
    check(size(grid) == PhysicalSize{15, 30, 30, 0, 30}, "compact grid");
    constexpr std::array<std::size_t, 15> order{0,1,2,5,6,7,3,4,8,9,10,11,12,13,14};
    for (std::size_t i = 0; i < order.size(); ++i) {
        check(at(grid, 30, order[i]) == PhysicalRange{true, 2 * i, 2}, "clipped tile");
    }
    for (auto d : {PhysicalDescriptor{SmallInlineLayout{2, {}}}, PhysicalDescriptor{SparseLayout{0, 2, {}}},
                   PhysicalDescriptor{TiledLayout{0, 5, 2, 2, 1}}, PhysicalDescriptor{TiledLayout{4, 0, 2, 2, 1}}}) {
        check(size(d) == PhysicalSize{} &&
              std::get<BinaryError>(locate_physical(d, 0, 0, limits)) == truncated_input, "empty layout");
    }
}

void test_physical_limits() {
    using namespace ddm;
    constexpr auto max_size = std::numeric_limits<std::size_t>::max();
    constexpr EncodingLimits all{max_size, max_size, max_size, 0};
    const auto reject = [&](PhysicalDescriptor d, BinaryError expected) {
        check(std::get<BinaryError>(measure_physical(d, all)) == expected &&
              std::get<BinaryError>(locate_physical(d, 0, 0, all)) == expected, "physical preflight");
    };
    std::array<std::size_t, 2> metadata{1, 4};
    reject({SmallInlineLayout{0, {}}}, invalid_width);
    reject({SmallInlineLayout{3, metadata}}, invalid_width);
    reject({SmallInlineLayout{max_size, metadata}}, integer_overflow);
    reject({SmallInlineLayout{max_size, std::span(metadata).first(1)}}, integer_overflow);
    reject({SparseLayout{5, 0, metadata}}, invalid_width);
    reject({SparseLayout{4, 1, metadata}}, invalid_width);
    reject({SparseLayout{max_size, 2, {}}}, integer_overflow);
    reject({SparseLayout{5, 1, metadata}, 2}, invalid_width);
    reject({TiledLayout{1, 1, 0, 1, 1}}, invalid_width);
    reject({TiledLayout{1, 1, 1, 0, 1}}, invalid_width);
    reject({TiledLayout{1, 1, 1, 1, 0}}, invalid_width);
    reject({TiledLayout{max_size, 2, 1, 1, 1}}, integer_overflow);
    reject({TiledLayout{max_size, 1, 1, 1, 2}}, integer_overflow);
    const PhysicalDescriptor huge{TiledLayout{1, max_size, max_size, max_size, 1}};
    check(std::get<PhysicalRange>(locate_physical(huge, max_size, max_size - 1, all)) ==
          PhysicalRange{true, max_size - 1, 1}, "largest compact extent");
    const PhysicalDescriptor d{SparseLayout{5, 2, metadata}};
    constexpr auto stored = 4 + 2 * sizeof(std::size_t);
    check(std::get<PhysicalRange>(locate_physical(d, 4, 1, {5,10,stored,0})) == PhysicalRange{true,0,2} &&
          std::get<BinaryError>(locate_physical(d, 3, 1, all)) == truncated_input &&
          std::get<BinaryError>(locate_physical(d, 5, 1, all)) == invalid_width &&
          std::get<BinaryError>(locate_physical(d, 4, 5, all)) == truncated_input, "exact payload extent");
    for (auto small : {EncodingLimits{4,10,stored,0}, EncodingLimits{5,9,stored,0},
                       EncodingLimits{5,10,stored-1,0}}) {
        check(std::get<BinaryError>(locate_physical(d, 4, 1, small)) == work_limit, "physical limits");
    }
    check(std::get<BinaryError>(measure_physical({SmallInlineLayout{4, metadata}}, {2,4,100,0})) == work_limit &&
          std::get<BinaryError>(measure_physical({TiledLayout{2,2,1,1,2}}, {4,7,8,0})) == work_limit,
          "logical byte limits");
    metadata[1] = 1;
    reject(d, invalid_width);
    metadata[1] = 0;
    reject(d, invalid_width);
    check(std::get<BinaryError>(locate_physical(d, 4, 1, all)) == invalid_width &&
          std::get<BinaryError>(measure_physical(d, {4,10,stored,0})) == work_limit,
          "check budget before scan and last index before lookup");
    for (std::size_t h = 1; h <= 8; ++h) {
        for (std::size_t w = 1; w <= 9; ++w) {
            const PhysicalDescriptor grid{TiledLayout{7, 8, h, w, 3}};
            std::array<bool, 56> seen{};
            for (std::size_t i = 0; i < seen.size(); ++i) {
                const auto r = std::get<PhysicalRange>(locate_physical(grid, 168, i, all));
                check(r.stored && r.length == 3 && r.offset < 168 && r.offset % 3 == 0 &&
                      !seen[r.offset / 3], "compact tile permutation");
                seen[r.offset / 3] = true;
            }
        }
    }
}

void test_descriptors() {
    using namespace ddm;
    using enum EncodingKind;
    using enum EncodingContext;
    using enum FrameOrder;
    const auto verify = [](EncodingParameters parameters, EncodingLayout layout) {
        const auto d = std::get<EncodingDescriptor>(describe_encoding(parameters));
        check(d.parameters == parameters && d.layout == layout, "encoding layout");
    };
    std::array slots{B{1}, B{2}, B{7}, B{4}};
    std::array<B, 2> payload{};
    std::array<B, 1> base{}, signs{}, out{};
    check(pack_uint_bits(slots, 4, 3, payload) == BinaryError::none &&
          payload == std::array{B{209}, B{9}} &&
          unpack_uint_bits_at(payload, 4, 3, 2, out) == BinaryError::none && out[0] == B{7}, "packed fixture");
    verify(PackedUIntShape{4, 3}, {packed_uint, 1, 4, 4, 2, absent, 0, 0, 2, 0});
    const auto f = std::get<IntegerFramePlan>(pack_integer_frame(slots, 1, unsigned_magnitude, base, payload));
    verify(FrameShape{f, 1, unsigned_magnitude}, {frame, 1, 4, 4, 2, frame_base, 1, 0, 3, 0});
    check(read_integer_frame_at(base, payload, f, unsigned_magnitude, 3, out) == BinaryError::none &&
          out[0] == B{4}, "frame context");
    const auto d = std::get<IntegerDeltaPlan>(
        pack_integer_deltas(slots, 1, unsigned_magnitude, 4, base, signs, payload));
    verify(d, {delta, 1, 4, 4, 2, checkpoints_and_signs, 1, 1, 4, 1});
    std::array<B, 2> scratch{};
    check(read_integer_delta_at(base, signs, payload, d, 3, 3, scratch, out) == BinaryError::none &&
          out[0] == B{4}, "delta context");
    const auto s = std::get<SecondDeltaPlan>(
        pack_second_deltas(slots, 1, unsigned_magnitude, 4, base, signs, payload));
    verify(s, {second_delta, 1, 4, 4, 2, checkpoints_and_signs, 1, 1, 4, 2});
    check(read_second_delta_at(base, signs, payload, s, 3, 3, scratch, out) == BinaryError::none &&
          out[0] == B{4}, "second context");
    for (auto order : {unsigned_magnitude, twos_complement}) {
        std::array<B, 4> encoded{}, decoded{};
        const auto v = std::get<VarintPlan>(pack_varints(slots, 1, order, encoded));
        verify(v, {order == unsigned_magnitude ? varint : zigzag_varint, 1, 4, 4, 4, absent, 0, 0, 4, 0});
        check(unpack_varints(encoded, v, 4, decoded) == BinaryError::none && decoded == slots, "varint decode");
    }
    for (auto mode : {PrefixMode::anchor, PrefixMode::previous}) {
        const std::array<std::span<const B>, 2> inputs{payload, payload};
        std::array<PrefixRecord, 2> records{};
        std::array<B, 2> suffixes{};
        const auto p = std::get<PrefixPlan>(pack_prefixes(inputs, mode, 2, records, suffixes));
        verify(p, {mode == PrefixMode::anchor ? prefix : front, 1, 2, 4, 2, prefix_records,
                   sizeof(records), 0, sizeof(records) + 2, 2});
        check(validate_prefixes({p, records, suffixes}, 2, 2, scratch) == BinaryError::none, "prefix context");
    }
}

void test_encoding_checks() {
    using namespace ddm;
    using enum EncodingKind;
    using enum EncodingOperation;
    using enum FrameOrder;
    const std::array kinds{packed_uint, frame, delta, second_delta, varint, zigzag_varint, prefix, front};
    const std::array operations{estimate, encode, decode, validate, get, iterate};
    constexpr std::array<unsigned, 8> masks{19, 19, 19, 19, 15, 15, 27, 27};
    for (std::size_t i = 0; i < kinds.size(); ++i) {
        for (std::size_t j = 0; j < operations.size(); ++j) {
            check(supports_encoding(kinds[i], operations[j]) == ((masks[i] & (1u << j)) != 0),
                  "encoding operation matrix");
        }
    }
    check(!supports_encoding(static_cast<EncodingKind>(99), encode) &&
          !supports_encoding(frame, static_cast<EncodingOperation>(99)), "unknown operation or kind");
    const auto reject = [](EncodingParameters p, BinaryError expected = invalid_width) {
        check(std::get<BinaryError>(describe_encoding(p)) == expected, "invalid encoding parameters");
    };
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    reject(PackedUIntShape{0, 0});
    reject(PackedUIntShape{limit, 2}, integer_overflow);
    reject(FrameShape{{2, 1, 2}, 1, unsigned_magnitude});
    reject(FrameShape{{1, 9, 2}, 1, unsigned_magnitude});
    reject(FrameShape{{1, 1, 1}, 1, static_cast<FrameOrder>(99)});
    reject(FrameShape{{limit, 1, limit / 8 + 1}, 2, unsigned_magnitude}, integer_overflow);
    reject(IntegerDeltaPlan{4, 1, unsigned_magnitude, 0, 3, 1, 1, 2});
    reject(IntegerDeltaPlan{4, 1, unsigned_magnitude, 3, 3, 1, 1, 2});
    const SecondDeltaPlan shape{{4, 1, unsigned_magnitude, 3, 3, 2, 1, 1}};
    reject(SecondDeltaPlan{shape.shape, 2});
    reject(VarintPlan{2, 1, unsigned_magnitude, 1});
    reject(VarintPlan{2, 1, unsigned_magnitude, 5});
    reject(VarintPlan{2, 1, unsigned_magnitude, 3, 2});
    reject(VarintPlan{limit, 2, unsigned_magnitude, limit}, integer_overflow);
    reject(PrefixPlan{2, PrefixMode::anchor, 1, 3, 5, 3});
    reject(PrefixPlan{2, PrefixMode::previous, 2, 2, 5, 3});
    reject(PrefixPlan{1, PrefixMode::anchor, 1, limit, limit, limit}, integer_overflow);
    reject(PrefixPlan{limit, PrefixMode::anchor, 1, 0, 0, 0}, integer_overflow);
    for (const EncodingParameters& p : std::array<EncodingParameters, 3>{
             PackedUIntShape{0, 257}, VarintPlan{0, 33, twos_complement, 0},
             PrefixPlan{0, PrefixMode::previous, 1, 0, 0, 0}}) {
        check(std::get<EncodingDescriptor>(describe_encoding(p)).layout.stored_bytes == 0, "empty layout");
    }
    const auto wide = std::get<EncodingDescriptor>(describe_encoding(PackedUIntShape{2, 257}));
    check(wide.layout.logical_bytes == 66 && wide.layout.stored_bytes == 65, "wide slots");
    const auto d = std::get<EncodingDescriptor>(describe_encoding(shape));
    const EncodingLimits limits{4, 4, 4, 2};
    check(check_encoding(d, get, limits) == none && check_encoding(d, encode, {4,4,4,0}) == none &&
          check_encoding(d, validate, limits) == invalid_width, "operation preflight");
    for (auto small : {EncodingLimits{3,4,4,2}, EncodingLimits{4,3,4,2},
                       EncodingLimits{4,4,3,2}, EncodingLimits{4,4,4,1}}) {
        check(check_encoding(d, get, small) == work_limit, "short encoding limits");
    }
    auto bad = d;
    bad.layout.kind = delta;
    check(check_encoding(bad, get, limits) == invalid_width, "forged kind");
    bad = d;
    ++bad.layout.version;
    check(check_encoding(bad, get, limits) == invalid_width, "forged version");
    bad = d;
    --bad.layout.context_bytes;
    check(check_encoding(bad, get, limits) == invalid_width, "forged context extent");
    bad = d;
    bad.layout.context = EncodingContext::absent;
    check(check_encoding(bad, get, limits) == invalid_width, "forged context");
    bad = d;
    bad.layout.stored_bytes = 0;
    check(check_encoding(bad, get, limits) == invalid_width, "forged total");
    bad.parameters = PackedUIntShape{limit, 2};
    check(check_encoding(bad, get, limits) == integer_overflow, "preflight rechecks dimensions");
}

void test_prefix_tables() {
    using Bytes = std::vector<B>;
    using enum ddm::PrefixMode;
    const auto exact = [](const std::vector<Bytes>& entries, ddm::PrefixMode mode, std::size_t interval,
                          const std::vector<ddm::PrefixRecord>& records, const Bytes& suffixes) {
        std::vector<std::span<const B>> values(entries.begin(), entries.end());
        ddm::PrefixPlan plan{values.size(), mode, interval, 0, 0, suffixes.size()};
        for (auto value : values) {
            plan.max_length = std::max(plan.max_length, value.size());
            plan.logical_bytes += value.size();
        }
        check(std::get<ddm::PrefixPlan>(ddm::plan_prefixes(values, mode, interval)) == plan, "prefix plan");
        constexpr ddm::PrefixRecord sentinel{99, 99, 99};
        std::vector<ddm::PrefixRecord> index(entries.size() + 1, sentinel);
        Bytes data(suffixes.size() + 1, B{99}), scratch(plan.max_length + 1, B{99});
        check(std::get<ddm::PrefixPlan>(ddm::pack_prefixes(values, mode, interval, index, data)) == plan &&
              index.back() == sentinel && data.back() == B{99} &&
              std::equal(records.begin(), records.end(), index.begin()) &&
              std::equal(suffixes.begin(), suffixes.end(), data.begin()), "prefix records and suffixes");
        const ddm::PrefixTable table{plan, records, suffixes};
        check(ddm::validate_prefixes(table, plan.count, plan.suffix_bytes, scratch) == none, "prefix check");
        for (auto i = entries.size(); i-- > 0;) {
            Bytes out(entries[i].size() + 1, B{99});
            const auto steps = i % interval;
            if (steps) {
                check(std::get<BinaryError>(ddm::read_prefix_at(table, i, steps - 1, scratch, out)) == work_limit &&
                      out == Bytes(out.size(), B{99}), "prefix replay limit");
            }
            check(std::get<std::size_t>(ddm::read_prefix_at(table, i, steps, scratch, out)) == entries[i].size() &&
                  std::equal(entries[i].begin(), entries[i].end(), out.begin()) &&
                  scratch.back() == B{99} && out.back() == B{99}, "prefix read");
        }
    };
    const Bytes cat{B{'c'}, B{'a'}, B{'t'}}, car{B{'c'}, B{'a'}, B{'r'}};
    const Bytes cart{B{'c'}, B{'a'}, B{'r'}, B{'t'}};
    exact({cat, car, cart}, anchor, 3, {{0,0,3}, {3,2,1}, {4,2,2}},
          {B{'c'}, B{'a'}, B{'t'}, B{'r'}, B{'r'}, B{'t'}});
    exact({cat, car, cart}, previous, 4, {{0,0,3}, {3,2,1}, {4,3,1}},
          {B{'c'}, B{'a'}, B{'t'}, B{'r'}, B{'t'}});
    exact({}, anchor, 1, {}, {});
    exact({{}, {}}, previous, 2, {{0,0,0}, {0,0,0}}, {});
    exact({{B{1}}, {B{1}}}, anchor, 1, {{0,0,1}, {1,0,1}}, {B{1}, B{1}});
    const Bytes binary{B{255}, B{0}};
    exact({binary, binary, {}, binary, {B{255}}}, previous, 3,
          {{0,0,2}, {2,2,0}, {2,0,0}, {2,0,2}, {4,1,0}}, {B{255}, B{0}, B{255}, B{0}});
}

void test_prefix_limits() {
    using enum ddm::PrefixMode;
    using R = ddm::PrefixRecord;
    using Bytes = std::vector<B>;
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    const auto bad_mode = static_cast<ddm::PrefixMode>(99);
    Bytes data{B{1}, B{2}, B{3}, B{4}}, scratch(2), out(2, B{99});
    std::array records{R{0,0,2}, R{2,1,1}, R{3,0,1}};
    const ddm::PrefixPlan plan{3, previous, 2, 2, 5, 4};
    const ddm::PrefixTable table{plan, records, data};
    const auto validate = [&](ddm::PrefixTable t) { return ddm::validate_prefixes(t, 3, 4, scratch); };
    const auto read = [&](std::size_t i) { return ddm::read_prefix_at(table, i, 1, scratch, out); };
    check(validate(table) == none && ddm::validate_prefixes(table, 2, 4, scratch) == work_limit &&
          ddm::validate_prefixes(table, 3, 3, scratch) == work_limit &&
          ddm::validate_prefixes(table, 3, 4, {}) == insufficient_output &&
          ddm::validate_prefixes(table, 3, 4, data) == invalid_width, "prefix budgets");
    auto bad = table;
    bad.plan.mode = bad_mode;
    check(validate(bad) == invalid_width, "unknown prefix mode");
    bad = table;
    bad.plan.version = 2;
    check(validate(bad) == invalid_width, "prefix revision");
    bad = table;
    bad.plan.count = limit;
    check(validate(bad) == integer_overflow, "prefix index overflow");
    bad.plan.count = 2;
    check(validate(bad) == invalid_width, "extra prefix records");
    bad.plan.count = 4;
    check(validate(bad) == truncated_input, "short prefix records");
    bad = table;
    ++bad.plan.logical_bytes;
    check(validate(bad) == invalid_width, "prefix logical total");
    bad = table;
    ++bad.plan.max_length;
    Bytes extra(3);
    check(ddm::validate_prefixes(bad, 3, 4, extra) == invalid_width, "inflated prefix maximum");
    bad = table;
    bad.suffixes = std::span(data).first(3);
    check(validate(bad) == truncated_input, "short suffix buffer");
    bad = table;
    --bad.plan.suffix_bytes;
    check(validate(bad) == invalid_width, "extra suffix buffer");
    check(std::get<BinaryError>(read(3)) == truncated_input &&
          std::get<BinaryError>(ddm::read_prefix_at(table, 1, 1, scratch, {})) == insufficient_output &&
          std::get<BinaryError>(ddm::read_prefix_at(table, 1, 1, scratch, scratch)) == invalid_width &&
          std::get<BinaryError>(ddm::read_prefix_at(table, 1, 1, scratch, data)) == invalid_width &&
          std::get<BinaryError>(ddm::read_prefix_at(table, 1, 1, {}, out)) == insufficient_output,
          "prefix read buffers");
    records[1] = R{2,1,limit};
    check(validate(table) == integer_overflow, "suffix end overflow");
    records[1] = R{2,1,3};
    check(validate(table) == truncated_input, "past suffix extent");
    records[1] = R{1,1,1};
    check(validate(table) == invalid_width, "discontinuous suffix");
    records[1] = R{2,3,0};
    check(validate(table) == invalid_width, "prefix past base");
    records[1] = R{2,1,1};
    data[2] = B{2};
    check(validate(table) == invalid_width && std::get<BinaryError>(read(1)) == invalid_width &&
          out == Bytes(2, B{99}), "nonmaximal prefix preserves output");
    check(std::get<std::size_t>(read(2)) == 1 && out == Bytes({B{4}, B{99}}), "isolated restart");
    records[2].prefix = 1;
    check(std::get<BinaryError>(read(2)) == invalid_width, "restart has no base");

    const Bytes saved = data;
    std::array<std::span<const B>, 1> entries{data};
    const auto before = records;
    const auto pack = [&](std::span<B> dest) {
        return std::get<BinaryError>(ddm::pack_prefixes(entries, anchor, 1, records, dest));
    };
    check(std::get<BinaryError>(ddm::plan_prefixes(entries, anchor, 0)) == invalid_width &&
          std::get<BinaryError>(ddm::plan_prefixes(entries, bad_mode, 1)) == invalid_width &&
          pack(out) == insufficient_output && pack(data) == invalid_width &&
          pack(std::as_writable_bytes(std::span(records))) == invalid_width &&
          pack(std::as_writable_bytes(std::span(entries))) == invalid_width &&
          data == saved && records == before && out == Bytes({B{4}, B{99}}), "prefix pack preflight");
}

void test_varints() {
    using Bytes = std::vector<B>;
    using enum ddm::FrameOrder;
    const auto exact = [](const Bytes& slots, std::size_t width, ddm::FrameOrder order, const Bytes& expected) {
        const ddm::VarintPlan plan{slots.size() / width, width, order, expected.size()};
        check(std::get<ddm::VarintPlan>(ddm::plan_varints(slots, width, order)) == plan, "varint plan");
        Bytes packed(expected.size() + 1, B{99}), out(slots.size() + 1, B{99});
        check(std::get<ddm::VarintPlan>(ddm::pack_varints(slots, width, order, packed)) == plan &&
              packed.back() == B{99} && std::equal(expected.begin(), expected.end(), packed.begin()),
              "varint bytes");
        check(ddm::validate_varints(expected, plan, expected.size()) == none &&
              ddm::unpack_varints(expected, plan, expected.size(), out) == none &&
              out.back() == B{99} && std::equal(slots.begin(), slots.end(), out.begin()), "varint slots");
    };
    exact({}, 1, unsigned_magnitude, {});
    exact({B{0}, B{0}, B{127}, B{0}, B{128}, B{0}, B{44}, B{1}, B{0}, B{64}}, 2,
          unsigned_magnitude, {B{0}, B{127}, B{128}, B{1}, B{172}, B{2}, B{128}, B{128}, B{1}});
    exact({B{0}, B{255}, B{1}, B{254}, B{64}, B{128}, B{127}}, 1, twos_complement,
          {B{0}, B{1}, B{2}, B{3}, B{128}, B{1}, B{255}, B{1}, B{254}, B{1}});
    for (auto order : {unsigned_magnitude, twos_complement}) {
        Bytes slots, encoded;
        for (unsigned i = 0; i < 256; ++i) {
            slots.push_back(static_cast<B>(i));
            const auto n = order == unsigned_magnitude ? i : (i < 128 ? 2 * i : 511 - 2 * i);
            encoded.push_back(static_cast<B>(n));
            if (n >= 128) encoded.push_back(B{1});
        }
        exact(slots, 1, order, encoded);
    }
    for (std::size_t w : {9u, 17u, 33u}) {
        Bytes low(w), high(w, B{255}), full(w * 8 / 7, B{255});
        low.back() = B{128};
        high.back() = B{127};
        full.push_back(static_cast<B>((1u << (w * 8 % 7)) - 1));
        exact(low, w, twos_complement, full);
        exact(Bytes(w, B{255}), w, unsigned_magnitude, full);
        full.front() = B{254};
        exact(high, w, twos_complement, full);
        exact(Bytes(w, B{255}), w, twos_complement, {B{1}});
    }
}

void test_varint_limits() {
    using enum ddm::FrameOrder;
    using Bytes = std::vector<B>;
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    const auto bad_order = static_cast<ddm::FrameOrder>(99);
    const auto reject = [](const Bytes& input, ddm::VarintPlan plan, BinaryError expected,
                           std::size_t budget = std::numeric_limits<std::size_t>::max()) {
        Bytes out(8, B{99});
        check(ddm::validate_varints(input, plan, budget) == expected &&
              ddm::unpack_varints(input, plan, budget, out) == expected &&
              out == Bytes(8, B{99}), "varint validation before writes");
    };
    reject({}, {0, 0, unsigned_magnitude, 0}, invalid_width);
    reject({}, {0, 1, bad_order, 0}, invalid_width);
    reject({}, {0, 1, unsigned_magnitude, 0, 2}, invalid_width);
    reject({}, {limit, 2, unsigned_magnitude, 0}, integer_overflow);
    reject({}, {0, limit, unsigned_magnitude, 0}, integer_overflow);
    reject({}, {1, 1, unsigned_magnitude, 0}, truncated_input);
    reject({B{1}}, {1, 1, unsigned_magnitude, 2}, truncated_input);
    reject({B{1}}, {1, 1, unsigned_magnitude, 0}, invalid_width);
    reject({B{1}, B{2}}, {1, 1, unsigned_magnitude, 2}, invalid_width);
    reject({B{1}, B{128}}, {2, 1, twos_complement, 2}, truncated_input);
    reject({B{1}, B{128}}, {2, 1, twos_complement, 2}, work_limit, 1);
    reject({B{1}, B{128}, B{0}}, {2, 1, unsigned_magnitude, 3}, invalid_width);
    reject({B{1}, B{129}, B{0}}, {2, 1, twos_complement, 3}, invalid_width);
    reject({B{1}, B{128}, B{2}}, {2, 1, unsigned_magnitude, 3}, integer_overflow);
    reject({B{1}, B{128}, B{128}}, {2, 1, twos_complement, 3}, integer_overflow);
    reject(Bytes(8, B{128}), {1, 7, unsigned_magnitude, 8}, integer_overflow);

    Bytes source{B{1}, B{255}, B{0}}, out(2, B{99});
    const auto saved = source;
    const auto pack = [&](std::size_t w, ddm::FrameOrder order, std::span<B> dest) {
        return std::get<BinaryError>(ddm::pack_varints(source, w, order, dest));
    };
    check(pack(0, unsigned_magnitude, out) == invalid_width &&
          pack(2, unsigned_magnitude, out) == invalid_width &&
          pack(1, bad_order, out) == invalid_width &&
          pack(1, unsigned_magnitude, out) == insufficient_output &&
          pack(1, twos_complement, source) == invalid_width &&
          source == saved && out == Bytes(2, B{99}), "varint pack preflight");
    const ddm::VarintPlan plan{1, 2, unsigned_magnitude, 1};
    const auto input = std::span(source).first(1);
    check(ddm::unpack_varints(input, plan, 1, input) == insufficient_output &&
          ddm::unpack_varints(input, plan, 1, source) == invalid_width &&
          source == saved, "varint unpack preflight");
}

void test_second_deltas() {
    using Bytes = std::vector<B>;
    using enum ddm::FrameOrder;
    const auto exact = [](const Bytes& slots, std::size_t width, ddm::FrameOrder order,
                          std::size_t interval, std::size_t bits, const Bytes& checkpoints,
                          const Bytes& signs, const Bytes& magnitudes) {
        const auto plan = std::get<ddm::SecondDeltaPlan>(
            ddm::plan_second_deltas(slots, width, order, interval));
        check(plan.version == 1 && plan.shape == ddm::IntegerDeltaPlan{
            slots.size() / width, width, order, interval, bits, checkpoints.size(),
            signs.size(), magnitudes.size()}, "second delta dimensions");
        Bytes starts(checkpoints.size() + 1, B{99}), flags(signs.size() + 1, B{99});
        Bytes data(magnitudes.size() + 1, B{99});
        check(std::get<ddm::SecondDeltaPlan>(ddm::pack_second_deltas(
            slots, width, order, interval, starts, flags, data)) == plan &&
            starts.back() == B{99} && flags.back() == B{99} && data.back() == B{99} &&
            std::equal(checkpoints.begin(), checkpoints.end(), starts.begin()) &&
            std::equal(signs.begin(), signs.end(), flags.begin()) &&
            std::equal(magnitudes.begin(), magnitudes.end(), data.begin()), "second delta bytes");
        Bytes scratch(2 * width + 1, B{99});
        for (auto i = plan.shape.count; i-- > 0;) {
            Bytes out(width + 1, B{99});
            const auto read = [&](std::size_t budget) {
                return ddm::read_second_delta_at(checkpoints, signs, magnitudes, plan, i, budget, scratch, out);
            };
            const auto steps = i % interval;
            if (steps) check(read(steps - 1) == work_limit && out == Bytes(width + 1, B{99}), "budget");
            check(read(steps) == none && out.back() == B{99} && scratch.back() == B{99} &&
                  std::equal(out.begin(), out.end() - 1, slots.data() + i * width), "second delta ordinal");
        }
    };
    exact({B{100}, B{102}, B{105}, B{109}}, 1, unsigned_magnitude, 4, 2, {B{100}}, {B{0}}, {B{22}});
    exact({B{255}, B{2}, B{253}, B{254}, B{7}, B{5}, B{2}}, 1, twos_complement, 4, 4,
          {B{255}, B{7}}, {B{26}}, {B{131}, B{38}, B{1}});
    exact({B{0}, B{255}, B{0}, B{255}}, 1, unsigned_magnitude, 5, 9,
          {B{0}}, {B{2}}, {B{255}, B{252}, B{251}, B{7}});
    exact({B{1}, B{2}, B{3}, B{4}}, 1, unsigned_magnitude, 4, 1, {B{1}}, {B{0}}, {B{1}});
    exact({B{4}, B{3}, B{8}}, 1, unsigned_magnitude, 2, 1, {B{4}, B{8}}, {B{1}}, {B{1}});
    exact({B{9}, B{9}}, 1, twos_complement, 1, 1, {B{9}, B{9}}, {}, {});
    for (std::size_t w : {9u, 17u, 33u}) {
        Bytes low(w), high(w, B{255});
        low.back() = B{128};
        high.back() = B{127};
        Bytes slots = high;
        slots.insert(slots.end(), low.begin(), low.end());
        slots.insert(slots.end(), high.begin(), high.end());
        Bytes packed(2 * w + 1, B{255});
        packed[w] = B{252};
        packed.back() = B{3};
        exact(slots, w, twos_complement, 3, w * 8 + 1, high, {B{1}}, packed);
        low.assign(w, B{255});
        low.back() = B{0};
        high.assign(w, B{0});
        high.back() = B{1};
        slots = low;
        slots.insert(slots.end(), high.begin(), high.end());
        slots.insert(slots.end(), low.begin(), low.end());
        exact(slots, w, unsigned_magnitude, 3, 2, low, {B{2}}, {B{9}});
    }
}

void test_second_limits() {
    using enum ddm::FrameOrder;
    std::array source{B{255}, B{254}, B{254}, B{8}, B{9}};
    const auto saved = source;
    std::array starts{B{99}, B{99}}, scratch{B{99}, B{99}};
    std::array flags{B{99}}, data{B{99}}, out{B{99}};
    const auto reject = [&](auto result, BinaryError expected) {
        check(std::get<BinaryError>(result) == expected && source == saved &&
              starts == scratch && flags == out && data == out, "second delta preflight");
    };
    reject(ddm::plan_second_deltas(source, 1, unsigned_magnitude, 0), invalid_width);
    reject(ddm::plan_second_deltas(source, 2, unsigned_magnitude, 3), invalid_width);
    reject(ddm::pack_second_deltas(source, 1, unsigned_magnitude, 3, starts, flags, {}), insufficient_output);
    reject(ddm::pack_second_deltas(source, 1, unsigned_magnitude, 3, source, flags, data), invalid_width);
    reject(ddm::pack_second_deltas(source, 1, unsigned_magnitude, 3, starts, flags, flags), invalid_width);

    const auto plan = std::get<ddm::SecondDeltaPlan>(
        ddm::pack_second_deltas(source, 1, unsigned_magnitude, 3, starts, flags, data));
    const auto read = [&](ddm::SecondDeltaPlan p, std::size_t i) {
        return ddm::read_second_delta_at(starts, flags, data, p, i, 2, scratch, out);
    };
    auto bad = plan;
    bad.version = 2;
    check(read(bad, 0) == invalid_width, "unknown second delta revision");
    bad = plan;
    bad.shape.bits = 10;
    check(read(bad, 0) == invalid_width, "second delta width");
    bad = plan;
    bad.shape.width = std::numeric_limits<std::size_t>::max();
    check(read(bad, 0) == integer_overflow, "second delta dimensions");
    check(read(plan, 5) == truncated_input &&
          ddm::read_second_delta_at(starts, flags, {}, plan, 2, 2, scratch, out) == truncated_input &&
          ddm::read_second_delta_at(starts, flags, starts, plan, 2, 2, scratch, out) == invalid_width &&
          ddm::read_second_delta_at(starts, flags, data, plan, 2, 2, out, out) == insufficient_output &&
          ddm::read_second_delta_at(starts, flags, data, plan, 2, 2, scratch, {}) == insufficient_output &&
          ddm::read_second_delta_at(starts, flags, data, plan, 2, 2, starts, out) == invalid_width &&
          ddm::read_second_delta_at(starts, flags, data, plan, 2, 2, scratch,
                                    std::span(scratch).last(1)) == invalid_width, "second delta buffers");
    flags[0] = B{9};
    check(read(plan, 0) == invalid_width, "second sign padding");
    flags[0] = B{3};
    data[0] = B{13};
    check(read(plan, 0) == invalid_width, "second magnitude padding");
    data[0] = B{5};
    check(read(plan, 1) == none && read(plan, 2) == invalid_width, "negative zero only on path");
    out[0] = B{99};
    bad = plan;
    bad.shape.bits = 9;
    bad.shape.magnitude_bytes = 4;
    std::array wide{B{0}, B{1}, B{0}, B{0}};
    check(ddm::read_second_delta_at(starts, flags, wide, bad, 1, 1, scratch, out) == integer_overflow,
          "first difference cannot use ninth bit");
    bad = plan;
    bad.shape.bits = 2;
    flags[0] = B{2};
    data[0] = B{25};  // +1 then -2 would return to 255 after an invalid 256.
    check(read(bad, 2) == integer_overflow && out[0] == B{99}, "intermediate overflow");
    check(read(bad, 4) == none && out[0] == B{9}, "independent restart");
    bad.shape.order = twos_complement;
    starts[0] = B{126};
    flags[0] = B{0};
    data[0] = B{1};
    check(read(bad, 2) == integer_overflow && out[0] == B{9}, "signed extrapolation overflow");
    starts[0] = B{129};
    flags[0] = B{1};
    check(read(bad, 2) == integer_overflow && out[0] == B{9}, "signed extrapolation underflow");
}

void test_delta_limits() {
    using enum ddm::FrameOrder;
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    std::array source{B{255}, B{254}, B{255}, B{8}, B{9}};
    const auto saved = source;
    std::array starts{B{99}, B{99}};
    std::array flags{B{99}}, data{B{99}};
    const auto reject = [&](auto result, BinaryError expected) {
        check(std::get<BinaryError>(result) == expected && source == saved &&
              starts == std::array{B{99}, B{99}} && flags[0] == B{99} && data[0] == B{99},
              "invalid delta writes nothing");
    };
    reject(ddm::plan_integer_deltas({}, 1, unsigned_magnitude, 1), invalid_width);
    reject(ddm::plan_integer_deltas(source, 1, unsigned_magnitude, 0), invalid_width);
    reject(ddm::plan_integer_deltas(source, 0, unsigned_magnitude, 1), invalid_width);
    reject(ddm::plan_integer_deltas(source, 2, unsigned_magnitude, 1), invalid_width);
    reject(ddm::plan_integer_deltas(source, 1, static_cast<ddm::FrameOrder>(99), 1), invalid_width);
    reject(ddm::pack_integer_deltas(source, 1, unsigned_magnitude, 3, {}, flags, data), insufficient_output);
    reject(ddm::pack_integer_deltas(source, 1, unsigned_magnitude, 3, starts, {}, data), insufficient_output);
    reject(ddm::pack_integer_deltas(source, 1, unsigned_magnitude, 3, starts, flags, {}), insufficient_output);
    reject(ddm::pack_integer_deltas(source, 1, unsigned_magnitude, 3, source, flags, data), invalid_width);
    reject(ddm::pack_integer_deltas(source, 1, unsigned_magnitude, 3, starts, flags, flags), invalid_width);

    const auto plan = std::get<ddm::IntegerDeltaPlan>(
        ddm::pack_integer_deltas(source, 1, unsigned_magnitude, 3, starts, flags, data));
    check(starts == std::array{B{255}, B{8}} && flags[0] == B{1} && data[0] == B{7},
          "delta compact stream");
    std::array out{B{99}}, scratch{B{0}};
    auto read = [&](auto shape, std::size_t i) {
        return ddm::read_integer_delta_at(starts, flags, data, shape, i, limit, scratch, out);
    };
    auto bad = plan;
    bad.interval = 0;
    check(read(bad, 0) == invalid_width, "invalid restart interval");
    bad = plan;
    bad.count = limit;
    bad.bits = 8;
    check(read(bad, 0) == integer_overflow, "overflow in packed difference count");
    bad = plan;
    ++bad.sign_bytes;
    check(read(bad, 0) == invalid_width && read(plan, limit) == truncated_input &&
          ddm::read_integer_delta_at(starts, flags, {}, plan, 2, 2, scratch, out) == truncated_input &&
          ddm::read_integer_delta_at(starts, flags, data, plan, 2, 2, {}, out) == insufficient_output &&
          ddm::read_integer_delta_at(starts, flags, data, plan, 2, 2, scratch, {}) == insufficient_output &&
          ddm::read_integer_delta_at(starts, flags, data, plan, 2, 2, out, out) == invalid_width &&
          ddm::read_integer_delta_at(starts, flags, data, plan, 2, 2, data, out) == invalid_width &&
          ddm::read_integer_delta_at(starts, flags, data, plan, 2, 2, scratch, flags) == invalid_width &&
          out[0] == B{99}, "delta lookup shapes and overlap");
    flags[0] = B{9};
    check(read(plan, 0) == invalid_width, "dirty sign padding");
    flags[0] = B{1};
    data[0] = B{15};
    check(read(plan, 0) == invalid_width, "dirty magnitude padding");
    data[0] = B{6};
    check(read(plan, 1) == invalid_width, "negative zero");
    data[0] = B{7};
    starts[0] = B{0};
    check(read(plan, 2) == integer_overflow, "underflow before later recovery");
    starts[0] = B{255};
    flags[0] = B{2};
    check(read(plan, 2) == integer_overflow && out[0] == B{99}, "intermediate overflow");
    check(read(plan, 4) == none && out[0] == B{9}, "skip damaged preceding block");
    bad = plan;
    bad.order = twos_complement;
    starts[0] = B{127};
    check(read(bad, 1) == integer_overflow && out[0] == B{9}, "signed delta overflow");
    starts[0] = B{128};
    flags[0] = B{1};
    check(read(bad, 1) == integer_overflow && out[0] == B{9}, "signed delta underflow");
}

}  // namespace

int main() {
    test_capacity_limits();
    test_capacity();
    test_physical_limits();
    test_physical_layouts();
    test_encoding_checks();
    test_descriptors();
    test_prefix_limits();
    test_prefix_tables();
    test_varint_limits();
    test_varints();
    test_second_limits();
    test_second_deltas();
    test_integer_deltas();
    test_delta_limits();
    test_integer_frames();
    test_frame_limits();
    test_optional_uint_bits();
    test_optional_uint_errors();
    test_uint_bits();
    test_uint_bit_limits();
    test_integer_widths();
    test_failures_preserve_state();
    test_overlapping_write();
    test_wide_magnitudes();
    test_checked_arithmetic_and_narrowing();
    test_bounded_subcursors();
}
