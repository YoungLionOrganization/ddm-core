// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/binary.hpp"

#include <optional>

namespace ddm {

enum class FloatClass { zero, subnormal, normal, infinity, quiet_nan, signaling_nan };

// An IEEE payload, never loaded into a host floating-point register.
class FloatValue {
public:
    [[nodiscard]] static constexpr FloatValue from_binary32_bits(std::uint32_t bits) noexcept {
        return FloatValue(bits, 4);
    }

    [[nodiscard]] static constexpr FloatValue from_binary64_bits(std::uint64_t bits) noexcept {
        return FloatValue(bits, 8);
    }

    [[nodiscard]] static std::optional<FloatValue> from_bytes(std::span<const std::byte> bytes) noexcept {
        std::uint64_t bits = 0;
        if ((bytes.size() != 4 && bytes.size() != 8) ||
            BinaryReader(bytes).read_uint_le(bytes.size(), bits) != BinaryError::none) {
            return std::nullopt;
        }
        return FloatValue(bits, bytes.size());
    }

    [[nodiscard]] constexpr std::size_t width() const noexcept { return width_; }
    [[nodiscard]] constexpr std::uint64_t bits() const noexcept { return bits_; }
    [[nodiscard]] constexpr bool negative() const noexcept { return (bits_ >> (width_ * 8 - 1)) != 0; }

    [[nodiscard]] constexpr FloatClass classify() const noexcept {
        const unsigned shift = width_ == 4 ? 23 : 52;
        const auto exponent_mask = width_ == 4 ? 0xffu : 0x7ffu;
        const auto exponent = (bits_ >> shift) & exponent_mask;
        const auto fraction = bits_ & ((std::uint64_t{1} << shift) - 1);
        if (exponent == 0) {
            return fraction == 0 ? FloatClass::zero : FloatClass::subnormal;
        }
        if (exponent != exponent_mask) {
            return FloatClass::normal;
        }
        if (fraction == 0) {
            return FloatClass::infinity;
        }
        return (fraction >> (shift - 1)) != 0 ? FloatClass::quiet_nan : FloatClass::signaling_nan;
    }

    // DDM 1.1 canonical binary64. Integer widening also works when the host
    // floating-point environment flushes subnormals to zero.
    [[nodiscard]] constexpr std::uint64_t canonical_bits() const noexcept {
        const auto category = classify();
        if (category == FloatClass::zero) {
            return 0;
        }
        if (category == FloatClass::quiet_nan || category == FloatClass::signaling_nan) {
            return 0x7ff8000000000000ULL;
        }
        if (width_ == 8) {
            return bits_;
        }
        const auto sign = (bits_ & 0x80000000u) << 32;
        if (category == FloatClass::infinity) {
            return sign | 0x7ff0000000000000ULL;
        }
        const auto fraction = bits_ & 0x7fffffu;
        if (category == FloatClass::subnormal) {
            // fraction * 2^-149 with its highest set bit made implicit.
            const auto top = static_cast<std::uint64_t>(std::bit_width(fraction) - 1);
            const auto tail = fraction ^ (std::uint64_t{1} << top);
            return sign | ((1023 - 149 + top) << 52) | (tail << (52 - top));
        }
        const auto exponent = ((bits_ >> 23) & 0xffu) + (1023 - 127);
        return sign | (exponent << 52) | (fraction << (52 - 23));
    }

private:
    constexpr FloatValue(std::uint64_t bits, std::size_t width) noexcept : bits_(bits), width_(width) {}

    std::uint64_t bits_;
    std::size_t width_;
};

}  // namespace ddm
