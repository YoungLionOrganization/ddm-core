// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/document.hpp"

#include <cstdint>

namespace ddm::detail {

inline constexpr std::uint16_t type_registry_feature = 0x0002;
inline constexpr std::uint16_t list_registry_feature = 0x0001;
inline constexpr std::uint8_t list_registry_version = 1;

inline constexpr std::size_t type_entry_bytes = 29;

[[nodiscard]] DocumentResult<FeatureEnvelope> stage_type_registry(
    TypeRegistryIdentity registry, std::span<const TypeDefinition> definitions,
    std::size_t max_payload_bytes, OperationContext::AllocationLease& lease);

}  // namespace ddm::detail
