// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include <cstdint>

namespace ddm::detail {

inline constexpr std::uint16_t type_registry_feature = 0x0002;
inline constexpr std::uint16_t list_registry_feature = 0x0001;
inline constexpr std::uint8_t list_registry_version = 1;

}  // namespace ddm::detail
