// SPDX-License-Identifier: LGPL-3.0-only
#pragma once

#include "ddm/document.hpp"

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

inline ValueType scalar_type(std::uint64_t type, std::uint64_t length, std::uint64_t offset) {
    if (type > static_cast<unsigned>(ValueType::bytes))
        throw DocumentError{DocumentErrorCode::unsupported_feature, offset, std::nullopt};
    const auto value = static_cast<ValueType>(type);
    switch (value) {
        case ValueType::string:
        case ValueType::bytes: return value;
        case ValueType::boolean: if (length == 1) return value; break;
        case ValueType::null: if (!length) return value; break;
        case ValueType::integer:
        case ValueType::unsigned_integer: if (length) return value; break;
        default: throw DocumentError{DocumentErrorCode::unsupported_feature, offset, std::nullopt};
    }
    throw DocumentError{DocumentErrorCode::invalid_structure, offset, std::nullopt};
}

inline void validate_chunk(Utf8State& utf8, ValueType type, std::span<const std::byte> bytes,
                           std::uint64_t offset, std::uint64_t remaining) {
    if (type == ValueType::string) utf8.consume(bytes, offset, remaining);
    if (type == ValueType::boolean && !bytes.empty() && bytes.front() > std::byte{1})
        throw DocumentError{DocumentErrorCode::invalid_structure, offset, std::nullopt};
}
} // namespace ddm::detail
