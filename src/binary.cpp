// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/binary.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <functional>

namespace ddm {

namespace {

bool overlaps(std::span<const std::byte> input, std::span<std::byte> output) noexcept {
    if (input.empty() || output.empty()) return false;
    const std::less<const std::byte*> before;
    return before(input.data(), output.data() + output.size()) &&
           before(output.data(), input.data() + input.size());
}

constexpr std::size_t slot_bytes(std::size_t bits) noexcept {
    return bits / 8 + (bits % 8 != 0);
}

// Both cursors are bounded by the checked bit extent. Destination bytes
// start at zero and each iteration transfers at most one byte.
void copy_bits(std::span<const std::byte> source, std::size_t from,
               std::span<std::byte> destination, std::size_t to, std::size_t bits) noexcept {
    while (bits != 0) {
        const auto take = std::min({bits, 8 - from % 8, 8 - to % 8});
        const auto value = std::to_integer<unsigned>(source[from / 8]) >> (from % 8);
        destination[to / 8] |= static_cast<std::byte>((value & ((1u << take) - 1u)) << (to % 8));
        from += take;
        to += take;
        bits -= take;
    }
}

}  // namespace

BinaryError pack_uint_bits(std::span<const std::byte> slots, std::size_t count,
                           std::size_t bits, std::span<std::byte> output) noexcept {
    std::size_t bytes = 0;
    if (const auto error = packed_uint_size(count, bits, bytes); error != BinaryError::none) return error;
    const auto stride = slot_bytes(bits);
    std::size_t required = 0;
    if (checked_mul(count, stride, required) != BinaryError::none) return BinaryError::integer_overflow;
    if (slots.size() < required) return BinaryError::truncated_input;
    if (slots.size() != required) return BinaryError::invalid_width;
    if (output.size() < bytes) return BinaryError::insufficient_output;
    output = output.first(bytes);
    if (overlaps(slots, output)) return BinaryError::invalid_width;
    if (bits % 8 == 0) {
        std::copy(slots.begin(), slots.end(), output.begin());
        return BinaryError::none;
    }
    for (std::size_t end = 0; end < required;) {
        end += stride;
        if ((std::to_integer<unsigned>(slots[end - 1]) >> (bits % 8)) != 0) {
            return BinaryError::integer_overflow;
        }
    }
    std::fill(output.begin(), output.end(), std::byte{});
    for (std::size_t i = 0; i < count; ++i) {
        copy_bits(slots.subspan(i * stride, stride), 0, output, i * bits, bits);
    }
    return BinaryError::none;
}

BinaryError unpack_uint_bits_at(std::span<const std::byte> packed, std::size_t count,
                                std::size_t bits, std::size_t ordinal,
                                std::span<std::byte> output) noexcept {
    std::size_t bytes = 0;
    if (const auto error = packed_uint_size(count, bits, bytes); error != BinaryError::none) return error;
    if (ordinal >= count || packed.size() < bytes) return BinaryError::truncated_input;
    if (packed.size() != bytes) return BinaryError::invalid_width;
    const auto stride = slot_bytes(bits);
    if (output.size() < stride) return BinaryError::insufficient_output;
    output = output.first(stride);
    if (overlaps(packed, output)) return BinaryError::invalid_width;
    const auto tail = (count * bits) % 8;
    if (tail && (std::to_integer<unsigned>(packed.back()) >> tail) != 0) return BinaryError::invalid_width;
    std::fill(output.begin(), output.end(), std::byte{});
    copy_bits(packed, ordinal * bits, output, 0, bits);
    return BinaryError::none;
}

namespace {

bool mask_bit(std::span<const std::byte> mask, std::size_t i) noexcept {
    return (mask[i / 8] & static_cast<std::byte>(1u << (i % 8))) != std::byte{};
}

BinaryError validate_masks(UIntMasks masks, std::size_t count) noexcept {
    const auto bytes = slot_bytes(count);
    if (masks.present.size() < bytes || masks.valid.size() < bytes) return BinaryError::truncated_input;
    if (masks.present.size() != bytes || masks.valid.size() != bytes) return BinaryError::invalid_width;
    if (count % 8 && (std::to_integer<unsigned>(masks.present.back()) >> (count % 8)) != 0) {
        return BinaryError::invalid_width;
    }
    for (std::size_t i = 0; i < bytes; ++i) {
        // Also rejects dirty validity padding once presence padding is clear.
        if ((masks.valid[i] & ~masks.present[i]) != std::byte{}) return BinaryError::invalid_width;
    }
    return BinaryError::none;
}

bool zero_bits(std::span<const std::byte> data, std::size_t start, std::size_t bits) noexcept {
    while (bits) {
        const auto take = std::min(bits, 8 - start % 8);
        const auto part = std::to_integer<unsigned>(data[start / 8]) >> (start % 8);
        if ((part & ((1u << take) - 1u)) != 0) return false;
        bits -= take;
        start += take;
    }
    return true;
}

}  // namespace

BinaryError pack_optional_uint_bits(std::span<const std::byte> slots,
                                    std::size_t count, std::size_t bits,
                                    UIntMasks masks, std::span<std::byte> output) noexcept {
    std::size_t bytes = 0;
    if (const auto error = packed_uint_size(count, bits, bytes); error != BinaryError::none) return error;
    const auto stride = slot_bytes(bits);
    std::size_t required = 0;
    if (checked_mul(count, stride, required) != BinaryError::none) return BinaryError::integer_overflow;
    if (slots.size() < required) return BinaryError::truncated_input;
    if (slots.size() != required) return BinaryError::invalid_width;
    if (const auto error = validate_masks(masks, count); error != BinaryError::none) return error;
    if (output.size() < bytes) return BinaryError::insufficient_output;
    output = output.first(bytes);
    if (overlaps(masks.present, output) || overlaps(masks.valid, output)) return BinaryError::invalid_width;
    for (std::size_t i = 0; i < count; ++i) {
        if (mask_bit(masks.valid, i)) continue;
        for (auto byte : slots.subspan(i * stride, stride)) {
            if (byte != std::byte{}) return BinaryError::invalid_width;
        }
    }
    return pack_uint_bits(slots, count, bits, output);
}

BinaryError OptionalUIntView::open(std::span<const std::byte> packed, std::size_t count,
                                   std::size_t bits, UIntMasks masks) noexcept {
    std::size_t bytes = 0;
    if (const auto error = packed_uint_size(count, bits, bytes); error != BinaryError::none) return error;
    if (packed.size() < bytes) return BinaryError::truncated_input;
    if (packed.size() != bytes) return BinaryError::invalid_width;
    if (const auto error = validate_masks(masks, count); error != BinaryError::none) return error;
    const auto tail = (count * bits) % 8;
    if (tail && (std::to_integer<unsigned>(packed.back()) >> tail) != 0) return BinaryError::invalid_width;
    for (std::size_t i = 0; i < count; ++i) {
        if (!mask_bit(masks.valid, i) && !zero_bits(packed, i * bits, bits)) {
            return BinaryError::invalid_width;
        }
    }
    packed_ = packed;
    masks_ = masks;
    count_ = count;
    bits_ = bits;
    return BinaryError::none;
}

std::variant<UIntSlotState, BinaryError> OptionalUIntView::read(
    std::size_t ordinal, std::span<std::byte> output) const noexcept {
    if (ordinal >= count_) return BinaryError::truncated_input;
    if (!mask_bit(masks_.present, ordinal)) return UIntSlotState::missing;
    if (!mask_bit(masks_.valid, ordinal)) return UIntSlotState::null_value;
    const auto stride = slot_bytes(bits_);
    if (output.size() < stride) return BinaryError::insufficient_output;
    output = output.first(stride);
    if (overlaps(masks_.present, output) || overlaps(masks_.valid, output)) return BinaryError::invalid_width;
    const auto error = unpack_uint_bits_at(packed_, count_, bits_, ordinal, output);
    if (error != BinaryError::none) return error;
    return UIntSlotState::value;
}

BinaryError narrow_uint_le(std::span<const std::byte> magnitude, std::uint64_t& value) noexcept {
    if (magnitude.empty()) {
        return BinaryError::invalid_width;
    }
    if (magnitude.size() > sizeof(value)) {
        if (std::ranges::any_of(magnitude.subspan(sizeof(value)), [](auto byte) { return byte != std::byte{0}; })) {
            return BinaryError::integer_overflow;
        }
        magnitude = magnitude.first(sizeof(value));
    }
    return BinaryReader(magnitude).read_uint_le(magnitude.size(), value);
}

BinaryError narrow_uint_le_size(std::span<const std::byte> magnitude, std::size_t& value) noexcept {
    std::uint64_t wide = 0;
    if (const auto error = narrow_uint_le(magnitude, wide); error != BinaryError::none) {
        return error;
    }
    return narrow_to_size(wide, value);
}

BinaryError BinaryReader::checked_absolute_position(std::uint64_t& out) const noexcept {
    return checked_add<std::uint64_t>(origin_, static_cast<std::uint64_t>(position_), out);
}

std::uint64_t BinaryReader::absolute_position() const noexcept {
    std::uint64_t out = 0;
    if (checked_absolute_position(out) != BinaryError::none) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return out;
}

BinaryError BinaryReader::seek(std::size_t offset) noexcept {
    if (offset > input_.size()) {
        return BinaryError::truncated_input;
    }
    position_ = offset;
    return BinaryError::none;
}

BinaryError BinaryReader::skip(std::size_t count) noexcept {
    if (count > remaining()) {
        return BinaryError::truncated_input;
    }
    position_ += count;
    return BinaryError::none;
}

BinaryError BinaryReader::read_bytes(
    std::size_t count, std::span<const std::byte>& value) noexcept {
    if (count > remaining()) {
        return BinaryError::truncated_input;
    }
    value = input_.subspan(position_, count);
    position_ += count;
    return BinaryError::none;
}

BinaryError BinaryReader::read_uint_le(std::size_t width, std::uint64_t& value) noexcept {
    if (width == 0 || width > sizeof(value)) {
        return BinaryError::invalid_width;
    }
    std::span<const std::byte> bytes;
    if (const auto error = read_bytes(width, bytes); error != BinaryError::none) {
        return error;
    }
    value = 0;
    for (std::size_t i = 0; i < width; ++i) {
        value |= std::to_integer<std::uint64_t>(bytes[i]) << (8 * i);
    }
    return BinaryError::none;
}

BinaryError BinaryReader::read_uint_magnitude(
    std::size_t width, std::span<const std::byte>& value) noexcept {
    return width == 0 ? BinaryError::invalid_width : read_bytes(width, value);
}

BinaryError BinaryReader::subreader(
    std::uint64_t offset, std::uint64_t length, BinaryReader& child) const noexcept {
    std::span<const std::byte> slice;
    if (const auto error = checked_subspan(input_, offset, length, slice); error != BinaryError::none) {
        return error;
    }
    std::uint64_t child_origin = 0;
    std::uint64_t child_end = 0;
    if (checked_add(origin_, offset, child_origin) != BinaryError::none ||
        checked_add(child_origin, length, child_end) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    child = BinaryReader(slice, child_origin);
    return BinaryError::none;
}

BinaryError BinaryReader::read_subreader(std::uint64_t length, BinaryReader& child) noexcept {
    BinaryReader next(std::span<const std::byte>{});
    if (const auto error = subreader(position_, length, next); error != BinaryError::none) {
        return error;
    }
    position_ += next.size();
    child = next;
    return BinaryError::none;
}

BinaryError BinaryWriter::seek(std::size_t offset) noexcept {
    if (offset > output_.size()) {
        return BinaryError::insufficient_output;
    }
    position_ = offset;
    return BinaryError::none;
}

BinaryError BinaryWriter::write_bytes(std::span<const std::byte> value) noexcept {
    if (value.size() > remaining()) {
        return BinaryError::insufficient_output;
    }
    if (!value.empty()) {
        std::memmove(output_.subspan(position_).data(), value.data(), value.size());
    }
    position_ += value.size();
    return BinaryError::none;
}

BinaryError BinaryWriter::write_uint_le(std::size_t width, std::uint64_t value) noexcept {
    if (width == 0 || width > sizeof(value)) {
        return BinaryError::invalid_width;
    }
    if (width < sizeof(value) && (value >> (8 * width)) != 0) {
        return BinaryError::integer_overflow;
    }
    std::array<std::byte, sizeof(value)> bytes{};
    for (std::size_t i = 0; i < width; ++i) {
        bytes[i] = static_cast<std::byte>(value & 0xff);
        value >>= 8;
    }
    return write_bytes(std::span{bytes}.first(width));
}

BinaryError BinaryWriter::write_uint_magnitude(
    std::size_t width, std::span<const std::byte> value) noexcept {
    if (width == 0 || value.empty()) {
        return BinaryError::invalid_width;
    }
    if (width > remaining()) {
        return BinaryError::insufficient_output;
    }
    if (value.size() > width) {
        if (std::ranges::any_of(value.subspan(width), [](auto byte) { return byte != std::byte{0}; })) {
            return BinaryError::integer_overflow;
        }
        value = value.first(width);
    }
    const auto destination = output_.subspan(position_, width);
    std::memmove(destination.data(), value.data(), value.size());
    std::ranges::fill(destination.subspan(value.size()), std::byte{0});
    position_ += width;
    return BinaryError::none;
}

BinaryError BinaryWriter::subwriter(
    std::uint64_t offset, std::uint64_t length, BinaryWriter& child) noexcept {
    std::span<std::byte> slice;
    if (const auto error = checked_subspan(output_, offset, length, slice); error != BinaryError::none) {
        return error;
    }
    child = BinaryWriter(slice);
    return BinaryError::none;
}

}  // namespace ddm
