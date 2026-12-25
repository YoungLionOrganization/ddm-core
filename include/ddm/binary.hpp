// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

namespace ddm {

enum class BinaryError {
    none,
    truncated_input,
    insufficient_output,
    invalid_width,
    integer_overflow,
};

template<std::unsigned_integral T>
[[nodiscard]] constexpr BinaryError checked_add(T lhs, T rhs, T& out) noexcept {
    if (rhs > std::numeric_limits<T>::max() - lhs) {
        return BinaryError::integer_overflow;
    }
    out = static_cast<T>(lhs + rhs);
    return BinaryError::none;
}

template<std::unsigned_integral T>
[[nodiscard]] constexpr BinaryError checked_sub(T lhs, T rhs, T& out) noexcept {
    if (rhs > lhs) {
        return BinaryError::integer_overflow;
    }
    out = static_cast<T>(lhs - rhs);
    return BinaryError::none;
}

template<std::unsigned_integral T>
[[nodiscard]] constexpr BinaryError checked_mul(T lhs, T rhs, T& out) noexcept {
    if (rhs != 0 && lhs > std::numeric_limits<T>::max() / rhs) {
        return BinaryError::integer_overflow;
    }
    out = static_cast<T>(lhs * rhs);
    return BinaryError::none;
}

template<std::unsigned_integral T>
[[nodiscard]] constexpr BinaryError checked_ceil_div(T numerator, T denominator, T& out) noexcept {
    if (denominator == 0) {
        return BinaryError::invalid_width;
    }
    out = static_cast<T>(numerator / denominator + static_cast<T>(numerator % denominator != 0));
    return BinaryError::none;
}

[[nodiscard]] constexpr BinaryError narrow_to_size(std::uint64_t value, std::size_t& out) noexcept {
    if constexpr (sizeof(std::size_t) < sizeof(std::uint64_t)) {
        if (value > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
            return BinaryError::integer_overflow;
        }
    }
    out = static_cast<std::size_t>(value);
    return BinaryError::none;
}

[[nodiscard]] constexpr std::size_t min_uint_width(std::uint64_t value) noexcept {
    return value == 0 ? 1 : (static_cast<std::size_t>(std::bit_width(value)) + 7) / 8;
}

[[nodiscard]] constexpr BinaryError checked_subspan(
    std::span<const std::byte> input, std::uint64_t offset, std::uint64_t length,
    std::span<const std::byte>& out) noexcept {
    std::uint64_t end = 0;
    if (checked_add(offset, length, end) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    std::size_t offset_size = 0;
    std::size_t length_size = 0;
    if (narrow_to_size(offset, offset_size) != BinaryError::none ||
        narrow_to_size(length, length_size) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    if (offset_size > input.size() || length_size > input.size() - offset_size) {
        return BinaryError::truncated_input;
    }
    out = input.subspan(offset_size, length_size);
    return BinaryError::none;
}

[[nodiscard]] constexpr BinaryError checked_subspan(
    std::span<std::byte> output, std::uint64_t offset, std::uint64_t length,
    std::span<std::byte>& out) noexcept {
    std::uint64_t end = 0;
    if (checked_add(offset, length, end) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    std::size_t offset_size = 0;
    std::size_t length_size = 0;
    if (narrow_to_size(offset, offset_size) != BinaryError::none ||
        narrow_to_size(length, length_size) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    if (offset_size > output.size() || length_size > output.size() - offset_size) {
        return BinaryError::insufficient_output;
    }
    out = output.subspan(offset_size, length_size);
    return BinaryError::none;
}

// Narrow a nonempty little-endian unsigned magnitude. Zero extension is
// allowed. A failed conversion preserves the caller's output.
[[nodiscard]] BinaryError narrow_uint_le(
    std::span<const std::byte> magnitude, std::uint64_t& value) noexcept;

// Narrow a nonempty little-endian unsigned magnitude directly to host size_t.
[[nodiscard]] BinaryError narrow_uint_le_size(
    std::span<const std::byte> magnitude, std::size_t& value) noexcept;

// Both cursors borrow their buffers. A failed operation leaves the cursor
// and its output unchanged. A read view shares the input's lifetime.
class BinaryReader {
public:
    explicit BinaryReader(std::span<const std::byte> input, std::uint64_t origin = 0) noexcept
        : input_(input), origin_(origin) {}

    [[nodiscard]] std::size_t position() const noexcept { return position_; }
    [[nodiscard]] std::size_t size() const noexcept { return input_.size(); }
    [[nodiscard]] std::size_t remaining() const noexcept { return input_.size() - position_; }
    [[nodiscard]] bool at_end() const noexcept { return position_ == input_.size(); }
    [[nodiscard]] std::uint64_t origin() const noexcept { return origin_; }
    [[nodiscard]] std::span<const std::byte> bytes() const noexcept { return input_; }
    [[nodiscard]] BinaryError checked_absolute_position(std::uint64_t& out) const noexcept;
    [[nodiscard]] std::uint64_t absolute_position() const noexcept;

    [[nodiscard]] BinaryError seek(std::size_t offset) noexcept;
    [[nodiscard]] BinaryError skip(std::size_t count) noexcept;
    [[nodiscard]] BinaryError read_bytes(
        std::size_t count, std::span<const std::byte>& value) noexcept;

    // Reads an unsigned little-endian value in 1 to 8 bytes.
    [[nodiscard]] BinaryError read_uint_le(std::size_t width, std::uint64_t& value) noexcept;
    // Internal arbitrary-width magnitude. Its width must be positive.
    [[nodiscard]] BinaryError read_uint_magnitude(
        std::size_t width, std::span<const std::byte>& value) noexcept;

    // Bounded sub-cursor preserving absolute diagnostic origin.
    [[nodiscard]] BinaryError subreader(
        std::uint64_t offset, std::uint64_t length, BinaryReader& child) const noexcept;
    [[nodiscard]] BinaryError read_subreader(
        std::uint64_t length, BinaryReader& child) noexcept;

private:
    std::span<const std::byte> input_;
    std::uint64_t origin_ = 0;
    std::size_t position_ = 0;
};

class BinaryWriter {
public:
    explicit BinaryWriter(std::span<std::byte> output) noexcept : output_(output) {}

    [[nodiscard]] std::size_t position() const noexcept { return position_; }
    [[nodiscard]] std::size_t size() const noexcept { return output_.size(); }
    [[nodiscard]] std::size_t remaining() const noexcept { return output_.size() - position_; }
    [[nodiscard]] bool at_end() const noexcept { return position_ == output_.size(); }
    [[nodiscard]] std::span<std::byte> bytes() const noexcept { return output_; }

    [[nodiscard]] BinaryError seek(std::size_t offset) noexcept;
    [[nodiscard]] BinaryError write_bytes(std::span<const std::byte> value) noexcept;
    [[nodiscard]] BinaryError write_uint_le(std::size_t width, std::uint64_t value) noexcept;
    // Copy or zero-extend an arbitrary-width magnitude without truncating bits.
    [[nodiscard]] BinaryError write_uint_magnitude(
        std::size_t width, std::span<const std::byte> value) noexcept;

    [[nodiscard]] BinaryError subwriter(
        std::uint64_t offset, std::uint64_t length, BinaryWriter& child) noexcept;

private:
    std::span<std::byte> output_;
    std::size_t position_ = 0;
};

}  // namespace ddm
