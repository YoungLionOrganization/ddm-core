// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/binary.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace ddm {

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
