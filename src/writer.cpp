// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/writer.hpp"
#include "ddm/binary.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>

namespace ddm {
namespace {

std::size_t metadata_width(std::uint64_t value) {
    return std::max<std::size_t>(1, (static_cast<std::size_t>(std::bit_width(value)) + 7) / 8);
}

DocumentResult<std::vector<std::byte>> encode_fields(
    std::span<const StandardField> fields, std::span<const FeatureEnvelope> features,
    unsigned minor, std::size_t max_output_bytes, std::optional<MetadataWidths> requested = std::nullopt) {
    std::uint64_t max_id = 0;
    std::uint64_t max_length = fields.size();
    for (const auto& field : fields) {
        if (minor == 1 && !requested &&
            (field.type == ValueType::decimal || field.type == ValueType::record ||
             field.type == ValueType::list || field.type == ValueType::tuple ||
             field.type == ValueType::map || field.type == ValueType::set ||
             field.type == ValueType::union_value)) {
            return DocumentError{DocumentErrorCode::invalid_width, 0, field.id};
        }
        max_id = std::max(max_id, field.id);
        max_length = std::max<std::uint64_t>({max_length, field.name.size(), field.bytes.size()});
    }
    const auto natural_id = metadata_width(max_id);
    const auto natural_length = metadata_width(max_length);
    const auto widths = requested.value_or(MetadataWidths{natural_id, 1, natural_length,
                                                           natural_id, natural_length});
    const auto valid = [](std::size_t width) { return width >= 1 && width <= 8; };
    if (widths.id < natural_id || widths.length < natural_length ||
        !valid(widths.id) || !valid(widths.type) || !valid(widths.length) ||
        !valid(widths.reference) || !valid(widths.offset)) {
        return DocumentError{DocumentErrorCode::invalid_width, 8, std::nullopt};
    }
    const auto id_width = widths.id;
    const auto length_width = widths.length;
    auto total = std::size_t{0};
    const auto add = [&](std::size_t bytes) {
        if (bytes > max_output_bytes - total) {
            return false;
        }
        total += bytes;
        return true;
    };
    const auto limited = [] {
        return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
    };
    if (!add(16 + length_width)) {
        return limited();
    }
    for (const auto& field : fields) {
        if (!add(id_width + widths.type + length_width) || !add(field.name.size())) {
            return limited();
        }
    }
    for (const auto& feature : features) {
        if (!add(7) || !add(feature.payload.size())) {
            return limited();
        }
    }
    const auto header = total;
    if (header > std::numeric_limits<std::uint16_t>::max() || !add(length_width)) {
        return limited();
    }
    for (const auto& field : fields) {
        if (!add(id_width + length_width) || !add(field.bytes.size())) {
            return limited();
        }
    }

    std::vector<std::byte> output;
    if (total > output.max_size()) {
        return limited();
    }
    output.resize(total);
    BinaryWriter writer(output);
    const auto put = [&](std::size_t width, std::uint64_t value) {
        return writer.write_uint_le(width, value) == BinaryError::none;
    };
    const std::array prefix{
        std::byte{0x44}, std::byte{0x44}, std::byte{0x4d}, std::byte{0},
        std::byte{1}, static_cast<std::byte>(minor), std::byte{1}, std::byte{0},
    };
    if (writer.write_bytes(prefix) != BinaryError::none || !put(1, id_width) ||
        !put(1, widths.type) || !put(1, length_width) || !put(1, widths.reference) || !put(1, widths.offset) ||
        !put(1, 0) || !put(2, header) || !put(length_width, fields.size())) {
        return limited();
    }
    for (const auto& field : fields) {
        const auto name = std::as_bytes(std::span(field.name.data(), field.name.size()));
        if (!put(id_width, field.id) || !put(widths.type, static_cast<unsigned>(field.type)) ||
            !put(length_width, name.size()) || writer.write_bytes(name) != BinaryError::none) {
            return limited();
        }
    }
    for (const auto& feature : features) {
        if (!put(2, feature.id) || !put(1, feature.required) || !put(4, feature.payload.size()) ||
            writer.write_bytes(feature.payload) != BinaryError::none) {
            return limited();
        }
    }
    if (!put(length_width, fields.size())) {
        return limited();
    }
    for (const auto& field : fields) {
        if (!put(id_width, field.id) || !put(length_width, field.bytes.size()) ||
            writer.write_bytes(field.bytes) != BinaryError::none) {
            return limited();
        }
    }

    ReadLimits limits;
    limits.max_fields = fields.size();
    limits.max_value_bytes = max_output_bytes;
    const auto opened = DocumentReader::open_memory(output, limits);
    if (const auto* error = std::get_if<DocumentError>(&opened)) {
        return *error;
    }
    if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
        return *error;
    }
    return output;
}

}  // namespace

DocumentResult<std::vector<std::byte>> encode_standard_fields(
    std::span<const StandardField> fields, std::size_t max_output_bytes) {
    return encode_fields(fields, {}, 0, max_output_bytes);
}

DocumentResult<std::vector<std::byte>> encode_standard_fields_v1_1(
    std::span<const StandardField> fields, std::span<const FeatureEnvelope> features,
    std::size_t max_output_bytes) {
    return encode_fields(fields, features, 1, max_output_bytes);
}

DocumentResult<std::vector<std::byte>> encode_standard_fields_v1_1(
    std::span<const StandardField> fields, std::span<const FeatureEnvelope> features,
    MetadataWidths widths, std::size_t max_output_bytes) {
    return encode_fields(fields, features, 1, max_output_bytes, widths);
}

}  // namespace ddm
