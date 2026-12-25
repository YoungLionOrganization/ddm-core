// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/binary.hpp"
#include "ddm/writer.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <unordered_set>

namespace ddm::detail {

inline constexpr std::array<std::byte, 4> bootstrap_magic{
    std::byte{0x44}, std::byte{0x44}, std::byte{0x4d}, std::byte{0x00}};
inline constexpr std::size_t bootstrap_size = 16;
inline constexpr std::size_t feature_envelope_header_size = 7;
inline constexpr std::size_t max_header_bytes_v1 = std::numeric_limits<std::uint16_t>::max();

[[nodiscard]] inline bool known_profile(std::uint64_t profile) noexcept {
    return (profile >= 1 && profile <= 3) || profile == 0x0d || profile == 0x10 || profile == 0x14;
}

[[nodiscard]] inline bool valid_widths(MetadataWidths widths) noexcept {
    for (const auto width : {widths.id, widths.type, widths.length, widths.reference, widths.offset}) {
        if (width == 0 || width > 8) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline bool same_widths(const DocumentInfo& info, MetadataWidths widths) noexcept {
    return widths.id == info.id_width && widths.type == info.type_width &&
           widths.length == info.length_width && widths.reference == info.ref_width &&
           widths.offset == info.offset_width;
}

struct ParsedBootstrap {
    FormatVersion version{};
    Profile profile{};
    RootKind root{};
    MetadataWidths widths{};
    std::size_t header_bytes = 0;
};

[[nodiscard]] inline DocumentResult<ParsedBootstrap> parse_bootstrap(
    std::span<const std::byte> prefix) noexcept {
    using Code = DocumentErrorCode;
    if (prefix.size() < bootstrap_size) {
        return DocumentError{Code::truncated_input, prefix.size(), std::nullopt};
    }
    if (!std::ranges::equal(bootstrap_magic, prefix.first<4>())) {
        return DocumentError{Code::invalid_magic, 0, std::nullopt};
    }
    if (prefix[4] != std::byte{1} || prefix[5] > std::byte{1}) {
        return DocumentError{Code::unsupported_feature, 4, std::nullopt};
    }
    ParsedBootstrap parsed{};
    parsed.version = FormatVersion{1, std::to_integer<std::uint8_t>(prefix[5])};
    const auto profile_code = std::to_integer<unsigned>(prefix[6]);
    if (!known_profile(profile_code) ||
        ((profile_code == 0x10u || profile_code == 0x0du) && parsed.version.minor == 0)) {
        return DocumentError{Code::unsupported_feature, 6, std::nullopt};
    }
    parsed.profile = static_cast<Profile>(profile_code);
    if (prefix[7] != std::byte{0}) {
        return DocumentError{Code::unsupported_feature, 7, std::nullopt};
    }
    const bool container = parsed.profile == Profile::container;
    if (prefix[13] > std::byte{2} || (container && prefix[13] != std::byte{0}) ||
        (!container && parsed.profile != Profile::standard && prefix[13] != std::byte{1})) {
        return DocumentError{Code::unsupported_feature, 13, std::nullopt};
    }
    for (std::size_t i = 8; i < 13; ++i) {
        if (prefix[i] == std::byte{0} || prefix[i] > std::byte{8}) {
            return DocumentError{Code::invalid_width, i, std::nullopt};
        }
    }
    parsed.widths = MetadataWidths{
        std::to_integer<std::size_t>(prefix[8]),
        std::to_integer<std::size_t>(prefix[9]),
        std::to_integer<std::size_t>(prefix[10]),
        std::to_integer<std::size_t>(prefix[11]),
        std::to_integer<std::size_t>(prefix[12]),
    };
    parsed.root = container ? RootKind::sections
                            : prefix[13] == std::byte{2} ? RootKind::mixed
                            : prefix[13] == std::byte{1} ? RootKind::list : RootKind::fields;
    parsed.header_bytes = std::to_integer<std::size_t>(prefix[14]) |
                          (std::to_integer<std::size_t>(prefix[15]) << 8);
    if (parsed.header_bytes < bootstrap_size) {
        return DocumentError{Code::invalid_structure, 14, std::nullopt};
    }
    return parsed;
}

[[nodiscard]] inline std::optional<DocumentError> write_bootstrap(
    std::span<std::byte, bootstrap_size> out, FormatVersion version, Profile profile, RootKind root,
    MetadataWidths widths, std::uint16_t header_bytes) noexcept {
    using Code = DocumentErrorCode;
    if (version.major != 1 || version.minor > 1) {
        return DocumentError{Code::unsupported_feature, 4, std::nullopt};
    }
    const auto profile_code = static_cast<unsigned>(profile);
    if (!known_profile(profile_code) ||
        ((profile_code == 0x10u || profile_code == 0x0du) && version.minor == 0)) {
        return DocumentError{Code::unsupported_feature, 6, std::nullopt};
    }
    if (!valid_widths(widths)) {
        return DocumentError{Code::invalid_width, 8, std::nullopt};
    }
    const bool container = profile == Profile::container;
    if ((container && root != RootKind::sections) ||
        (!container && root == RootKind::sections) ||
        (!container && profile != Profile::standard && root != RootKind::list)) {
        return DocumentError{Code::unsupported_feature, 13, std::nullopt};
    }
    if (header_bytes < bootstrap_size) {
        return DocumentError{Code::invalid_structure, 14, std::nullopt};
    }
    BinaryWriter writer(out);
    const std::uint8_t root_byte = root == RootKind::mixed ? 2u : root == RootKind::list ? 1u : 0u;
    if (writer.write_bytes(bootstrap_magic) != BinaryError::none ||
        writer.write_uint_le(1, version.major) != BinaryError::none ||
        writer.write_uint_le(1, version.minor) != BinaryError::none ||
        writer.write_uint_le(1, profile_code) != BinaryError::none ||
        writer.write_uint_le(1, 0) != BinaryError::none ||
        writer.write_uint_le(1, widths.id) != BinaryError::none ||
        writer.write_uint_le(1, widths.type) != BinaryError::none ||
        writer.write_uint_le(1, widths.length) != BinaryError::none ||
        writer.write_uint_le(1, widths.reference) != BinaryError::none ||
        writer.write_uint_le(1, widths.offset) != BinaryError::none ||
        writer.write_uint_le(1, root_byte) != BinaryError::none ||
        writer.write_uint_le(2, header_bytes) != BinaryError::none) {
        return DocumentError{Code::invalid_structure, writer.position(), std::nullopt};
    }
    return std::nullopt;
}

[[nodiscard]] inline DocumentResult<std::uint16_t> measure_feature_envelopes(
    std::span<const FeatureEnvelope> features, std::size_t base_header_bytes,
    std::span<const std::uint16_t> reserved_ids = {}) {
    using Code = DocumentErrorCode;
    std::size_t total = base_header_bytes;
    if (total < bootstrap_size || total > max_header_bytes_v1) {
        return DocumentError{total < bootstrap_size ? Code::invalid_structure : Code::resource_limit,
                             14, std::nullopt};
    }
    std::unordered_set<std::uint16_t> seen(reserved_ids.begin(), reserved_ids.end());
    for (const auto& feature : features) {
        if (feature.id == 0 || !seen.insert(feature.id).second) {
            return DocumentError{Code::invalid_structure, total, std::nullopt};
        }
        if (feature.payload.size() > std::numeric_limits<std::uint32_t>::max()) {
            return DocumentError{Code::resource_limit, total, std::nullopt};
        }
        std::size_t envelope_bytes = 0;
        if (checked_add(feature_envelope_header_size, feature.payload.size(), envelope_bytes) != BinaryError::none ||
            checked_add(total, envelope_bytes, total) != BinaryError::none ||
            total > max_header_bytes_v1) {
            return DocumentError{Code::resource_limit, 14, std::nullopt};
        }
    }
    return static_cast<std::uint16_t>(total);
}

[[nodiscard]] inline std::optional<DocumentError> write_feature_envelopes(
    BinaryWriter& writer, std::span<const FeatureEnvelope> features) noexcept {
    for (const auto& feature : features) {
        if (writer.write_uint_le(2, feature.id) != BinaryError::none ||
            writer.write_uint_le(1, feature.required ? 1u : 0u) != BinaryError::none ||
            writer.write_uint_le(4, feature.payload.size()) != BinaryError::none ||
            writer.write_bytes(feature.payload) != BinaryError::none) {
            return DocumentError{DocumentErrorCode::resource_limit, writer.position(), std::nullopt};
        }
    }
    return std::nullopt;
}

}  // namespace ddm::detail
