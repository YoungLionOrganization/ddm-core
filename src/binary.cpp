// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/binary.hpp"

#include <array>
#include <cstring>

namespace ddm {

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

}  // namespace ddm
