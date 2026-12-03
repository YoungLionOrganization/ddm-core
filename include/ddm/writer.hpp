// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "ddm/document.hpp"

#include <string_view>

namespace ddm {

struct StandardField {
    std::uint64_t id;
    std::string_view name;
    ValueType type;
    std::span<const std::byte> bytes;
};

// Encode one standalone candidate StandardDDM field root. Select minimal
// shared metadata widths while preserving the supplied payload bytes.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_standard_fields(
    std::span<const StandardField> fields, std::size_t max_output_bytes = 64 * 1024 * 1024);

struct MetadataWidths {
    std::size_t id;
    std::size_t type;
    std::size_t length;
    std::size_t reference;
    std::size_t offset;
};

// Encode a 1.1 root and retain opaque optional features in input order.
// Context-dependent payloads require the exact widths with which they were encoded.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_standard_fields_v1_1(
    std::span<const StandardField> fields, std::span<const FeatureEnvelope> features = {},
    std::size_t max_output_bytes = 64 * 1024 * 1024);

[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_standard_fields_v1_1(
    std::span<const StandardField> fields, std::span<const FeatureEnvelope> features,
    MetadataWidths widths, std::size_t max_output_bytes = 64 * 1024 * 1024);

}  // namespace ddm
