// SPDX-License-Identifier: LGPL-3.0-only
#pragma once

#include "ddm/document.hpp"

#include <algorithm>

namespace ddm { struct StreamedScalarField; struct StreamedTree; }

namespace ddm::detail {
std::optional<DocumentError> stage_tree(
    StreamedTree tree, std::ostream* output, std::uint64_t cap, const ReadLimits& limits,
    OperationContext::TempStorageLease* staging);

std::optional<DocumentError> check_scalar_plan(
    std::span<const StreamedScalarField> fields, std::uint64_t max_output_bytes,
    const std::shared_ptr<OperationContext>& context);

std::optional<DocumentError> stage_scalar_fields(
    std::span<const StreamedScalarField> fields, std::ostream& output, std::uint64_t max_output_bytes,
    const std::shared_ptr<OperationContext>& context, OperationContext::TempStorageLease& staging);


// Count remaining field bytes separately from the current chunk. This
// preserves the lead offset for a sequence truncated by the declared LEN.
class Utf8State {
    unsigned pending_ = 0, value_ = 0, minimum_ = 0;
    std::uint64_t start_ = 0;

    [[noreturn]] static void invalid(std::uint64_t offset) {
        throw DocumentError{DocumentErrorCode::invalid_utf8, offset, std::nullopt};
    }
public:
    void consume(std::span<const std::byte> bytes, std::uint64_t offset, std::uint64_t remaining) {
        for (auto byte : bytes) {
            const auto b = std::to_integer<unsigned>(byte);
            if (pending_) {
                if ((b & 0xc0) != 0x80) invalid(offset);
                value_ = (value_ << 6) | (b & 0x3f);
                if (--pending_ == 0 && (value_ < minimum_ || value_ > 0x10ffff ||
                                        (value_ >= 0xd800 && value_ <= 0xdfff))) invalid(start_);
            } else if (b >= 0x80) {
                start_ = offset;
                if (b < 0xc2 || b > 0xf4) invalid(offset);
                if (b <= 0xdf) {
                    pending_ = 1;
                    minimum_ = 0x80;
                    value_ = b & 0x1f;
                } else if (b <= 0xef) {
                    pending_ = 2;
                    minimum_ = 0x800;
                    value_ = b & 0x0f;
                } else {
                    pending_ = 3;
                    minimum_ = 0x10000;
                    value_ = b & 7;
                }
                if (pending_ >= remaining) invalid(offset);
            }
            --remaining;
            ++offset;
        }
    }
};

inline std::uint64_t minimum_payload(ValueType type, std::size_t width) {
    switch (type) {
        case ValueType::boolean:
        case ValueType::integer:
        case ValueType::unsigned_integer:
        case ValueType::timestamp:
        case ValueType::duration: return 1;
        case ValueType::floating: return 4;
        case ValueType::decimal: return width && width <= 8 ? 2 * (width + 1) : 0;
        default: return 0;
    }
}

inline ValueType scalar_type(ValueType value, std::uint64_t length, std::uint64_t offset) {
    switch (value) {
        case ValueType::opaque:
        case ValueType::string:
        case ValueType::bytes: return value;
        case ValueType::boolean: if (length == 1) return value; break;
        case ValueType::null: if (!length) return value; break;
        case ValueType::floating: if (length == 4 || length == 8) return value; break;
        case ValueType::decimal:
            if (!length) throw DocumentError{DocumentErrorCode::truncated_input, offset, std::nullopt};
            return value;
        case ValueType::timestamp:
        case ValueType::duration:
        case ValueType::integer:
        case ValueType::unsigned_integer: if (length) return value; break;
        default: throw DocumentError{DocumentErrorCode::unsupported_feature, offset, std::nullopt};
    }
    throw DocumentError{DocumentErrorCode::invalid_structure, offset, std::nullopt};
}

inline ValueType identity_type(ValueType type, std::uint64_t length, std::uint64_t offset) {
    if (type == ValueType::floating || type == ValueType::decimal || type == ValueType::opaque)
        throw DocumentError{DocumentErrorCode::unsupported_feature, offset, std::nullopt};
    return detail::scalar_type(type, length, offset);
}

inline std::span<const std::byte> identity_bytes(
    ValueType type, std::span<const std::byte> bytes, std::uint64_t offset) {
    using Byte = std::byte;
    switch (type) {
        case ValueType::unsigned_integer:
            while (bytes.size() > 1 && bytes.back() == Byte{0}) {
                bytes = bytes.first(bytes.size() - 1);
            }
            break;
        case ValueType::integer:
        case ValueType::timestamp:
        case ValueType::duration:
            while (bytes.size() > 1) {
                const auto next = std::to_integer<unsigned>(bytes[bytes.size() - 2]);
                const auto extension = (next & 0x80) != 0 ? Byte{0xff} : Byte{0};
                if (bytes.back() != extension) {
                    break;
                }
                bytes = bytes.first(bytes.size() - 1);
            }
            break;
        case ValueType::null:
        case ValueType::boolean:
        case ValueType::string:
        case ValueType::bytes:
            break;
        default:
            throw DocumentError{DocumentErrorCode::unsupported_feature, offset, std::nullopt};
    }
    return bytes;
}

// Each count can cross transfer boundaries. Consume integer payloads by
// extent without assembling them or interpreting their signed values.
struct ScalarState {
    Utf8State utf8;
    std::uint64_t length = 0;
    std::size_t count_bytes = 0;
    unsigned parts = 0;

    void decimal(std::size_t width, std::span<const std::byte> bytes,
                 std::uint64_t offset, std::uint64_t remaining) {
        using Code = DocumentErrorCode;
        if (!width || width > 8) throw DocumentError{Code::invalid_width,offset,std::nullopt};
        while (!bytes.empty()) {
            if (parts == 2) throw DocumentError{Code::invalid_structure,offset,std::nullopt};
            if (count_bytes < width) {
                if (remaining < width - count_bytes)
                    throw DocumentError{Code::truncated_input,offset-count_bytes,std::nullopt};
                length |= std::to_integer<std::uint64_t>(bytes.front()) << (8 * count_bytes);
                bytes = bytes.subspan(1);
                ++offset;
                --remaining;
                if (++count_bytes < width) continue;
                if (!length) throw DocumentError{Code::invalid_structure,offset,std::nullopt};
                if (length > remaining) throw DocumentError{Code::truncated_input,offset,std::nullopt};
            }
            const auto take = static_cast<std::size_t>(std::min<std::uint64_t>(length,bytes.size()));
            bytes = bytes.subspan(take);
            offset += take;
            remaining -= take;
            length -= take;
            if (!length) {
                count_bytes = 0;
                ++parts;
            }
        }
        if (!remaining && parts != 2) throw DocumentError{Code::truncated_input,offset,std::nullopt};
    }
};

inline void validate_chunk(ScalarState& state, ValueType type, std::size_t width, std::span<const std::byte> bytes,
                           std::uint64_t offset, std::uint64_t remaining) {
    if (type == ValueType::decimal) state.decimal(width,bytes,offset,remaining);
    if (type == ValueType::string) state.utf8.consume(bytes, offset, remaining);
    if (type == ValueType::boolean && !bytes.empty() && bytes.front() > std::byte{1})
        throw DocumentError{DocumentErrorCode::invalid_structure, offset, std::nullopt};
}
} // namespace ddm::detail
