// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace ddm::detail {

inline constexpr std::size_t encrypted_section_overhead = 36;

inline std::array<std::byte, 26> section_aad(std::uint64_t section, std::uint8_t profile,
                                             bool required, std::uint64_t key) {
    std::array<std::byte, 26> bytes{
        std::byte{'D'}, std::byte{'D'}, std::byte{'M'}, std::byte{'1'},
        std::byte{'S'}, std::byte{'E'}, std::byte{'C'}, std::byte{'T'},
    };
    for (unsigned i = 0; i < 8; ++i) {
        bytes[8 + i] = static_cast<std::byte>((section >> (8 * i)) & 0xff);
        bytes[18 + i] = static_cast<std::byte>((key >> (8 * i)) & 0xff);
    }
    bytes[16] = static_cast<std::byte>(profile);
    bytes[17] = static_cast<std::byte>(required ? 3 : 2);
    return bytes;
}

}  // namespace ddm::detail
