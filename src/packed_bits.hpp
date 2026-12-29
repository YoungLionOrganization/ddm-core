// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace ddm::detail {

// Both callers preflight count * bits and supply zero-filled storage.
// Shift by at most eight even for a full-width UINT.
inline void append_uint_bits(std::span<std::byte> data, std::size_t& position,
                             std::uint64_t value, std::size_t bits) noexcept {
    while (bits) {
        const auto shift = position % 8;
        const auto take = std::min(bits, 8 - shift);
        const auto mask = (1u << take) - 1u;
        data[position / 8] |= static_cast<std::byte>((value & mask) << shift);
        value >>= take;
        bits -= take;
        position += take;
    }
}

}  // namespace ddm::detail
