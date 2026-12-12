// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "ddm/decimal.hpp"
#include "ddm/document.hpp"

namespace ddm {

[[nodiscard]] DocumentResult<Integer> decode_integer(const FieldValue& value, IntegerLimits limits = {});
[[nodiscard]] DocumentResult<FieldValue> encode_integer(const Integer& value, IntegerLimits limits = {});
[[nodiscard]] DocumentResult<Decimal> decode_decimal(
    const DocumentReader& context, const FieldValue& value, DecimalLimits limits = {});
[[nodiscard]] DocumentResult<FieldValue> encode_decimal(
    const Decimal& value, std::size_t length_width, DecimalLimits limits = {});

// Compare INT, UINT and DECIMAL exactly. The reader supplies the DECIMAL
// framing widths. FLOAT and nonnumeric values return unsupported_feature.
[[nodiscard]] DocumentResult<std::strong_ordering> compare_numeric(
    const DocumentReader& context, const FieldValue& lhs, const FieldValue& rhs, DecimalLimits limits = {});

// The active alternative retains the original IEEE 754 storage width.
using FloatBits = std::variant<std::uint32_t, std::uint64_t>;
[[nodiscard]] DocumentResult<FloatBits> decode_float(const FieldValue& value);

[[nodiscard]] DocumentResult<FieldValue> encode_float(FloatBits bits);

enum class FloatClass { zero, subnormal, normal, infinity, nan };
struct FloatClassification {
    FloatClass category;
    bool negative;
};
[[nodiscard]] FloatClassification classify_float(FloatBits bits) noexcept;

}  // namespace ddm
