// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <bit>
#include <cstdint>

namespace ddm::detail {

// Preserve the sign, quiet bit and payload even on hosts that flush subnormals.
constexpr std::uint64_t widen_float(std::uint32_t bits) {
    const auto sign = std::uint64_t(bits >> 31) << 63;
    auto fraction = bits & 0x7fffffu;
    unsigned exponent = bits >> 23 & 255u;
    if (exponent == 0) {
        if (!fraction) return sign;
        const unsigned shift = 24u - std::bit_width(fraction);
        fraction = (fraction << shift) & 0x7fffffu;
        exponent = 897u - shift;
    } else {
        exponent = exponent == 255 ? 2047 : exponent + 896;
    }
    return sign | (std::uint64_t(exponent) << 52) | (std::uint64_t(fraction) << 29);
}

}  // namespace ddm::detail
