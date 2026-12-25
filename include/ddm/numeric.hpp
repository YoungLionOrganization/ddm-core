// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/decimal.hpp"
#include "ddm/document.hpp"
#include "ddm/floating.hpp"

namespace ddm {

// Decode directly from retained bytes without copying the encoded payload.
[[nodiscard]] DocumentResult<FloatValue> decode_float_view(const FieldValueView& value) noexcept;
[[nodiscard]] DocumentResult<Integer> decode_integer_view(const FieldValueView& value, IntegerLimits limits = {});
[[nodiscard]] DocumentResult<Decimal> decode_decimal_view(
    const DocumentReader& context, const FieldValueView& value, DecimalLimits limits = {});

[[nodiscard]] DocumentResult<FloatValue> decode_float(const FieldValue& value) noexcept;
[[nodiscard]] DocumentResult<FieldValue> encode_float(FloatValue value);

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

}  // namespace ddm
