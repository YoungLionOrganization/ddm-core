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

enum class FloatWidth { binary32, binary64 };
enum class FloatMode { exact, nearest_even };
enum class FloatError { invalid_operation, division_by_zero, overflow, inexact, resource_limit };
struct FloatOutcome {
    FloatBits bits;
    bool inexact;
};
using FloatResult = std::variant<FloatOutcome, FloatError>;

// Reject mathematical overflow before rounding. Exact mode rejects any
// precision loss, including discarded NaN payload bits.
[[nodiscard]] FloatResult convert_float(FloatBits bits, FloatWidth target, FloatMode mode);

enum class FloatOp { add, subtract, multiply, divide };
// Use the wider operand format. Signalling NaNs are invalid, otherwise
// propagate the first quiet NaN. A finite nonzero dividend over zero
// reports division_by_zero. Zero over zero reports invalid_operation.
[[nodiscard]] FloatResult calculate_float(FloatOp op, FloatBits lhs, FloatBits rhs, FloatMode mode);

// At least one operand must be FLOAT. NaNs are unordered, signed zeros
// equivalent. This does not alter canonical byte ordering or compare_numeric.
[[nodiscard]] DocumentResult<std::partial_ordering> compare_float_exact(
    const DocumentReader& reader, const FieldValue& lhs, const FieldValue& rhs, DecimalLimits limits = {});

struct FloatComparison {
    std::partial_ordering order;
    bool inexact;
};
// Round to the FLOAT operand's width (wider for two FLOATs). Validate
// operands and report conversion errors even when comparing against NaN.
[[nodiscard]] DocumentResult<FloatComparison> compare_float_rounded(
    const DocumentReader& reader, const FieldValue& lhs, const FieldValue& rhs, DecimalLimits limits = {});

}  // namespace ddm
