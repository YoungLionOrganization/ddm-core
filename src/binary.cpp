// SPDX-License-Identifier: GPL-3.0-only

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

BinaryError BinaryReader::read_bytes(
    std::size_t count, std::span<const std::byte>& value) noexcept {
    if (count > input_.size() - position_) {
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

BinaryError BinaryWriter::write_bytes(std::span<const std::byte> value) noexcept {
    if (value.size() > output_.size() - position_) {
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
    if (width > output_.size() - position_) {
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

}  // namespace ddm
