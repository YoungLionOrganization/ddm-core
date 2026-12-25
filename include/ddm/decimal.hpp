// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/integer.hpp"

#include <compare>
#include <cstddef>
#include <string>
#include <string_view>

namespace ddm {

enum class DecimalError { none, invalid_input, division_by_zero, inexact, resource_limit, cancelled };

enum class DecimalRounding {
    exact,
    toward_zero,
    away_from_zero,
    toward_negative,
    toward_positive,
    half_away_from_zero,
    half_even,
};

struct DecimalLimits {
    // Bounds the bit widths and work of individual integer operations and
    // the number of characters in a decimal text input or output.
    IntegerLimits integer{};
    // Maximum power of ten materialized for arithmetic or number of
    // fractional places emitted in fixed notation.
    std::size_t max_scale = 65'536;
};

// Represents coefficient × 10^exponent with signed arbitrary-width integers.
// Exact arithmetic preserves the operation's natural exponent (the smaller
// operand exponent for addition and subtraction, the sum for multiplication).
// Errors leave destinations unchanged. Allocation failures use the allocator.
class Decimal {
public:
    Decimal() = default;

    [[nodiscard]] static DecimalError from_parts(
        const Integer& coefficient, const Integer& exponent, Decimal& result,
        DecimalLimits limits = {});
    [[nodiscard]] const Integer& coefficient() const noexcept { return coefficient_; }
    [[nodiscard]] const Integer& exponent() const noexcept { return exponent_; }

    // Accepts ASCII digits, an optional sign and point, and an optional
    // e/E exponent. At least one coefficient digit is required.
    [[nodiscard]] static DecimalError parse(
        std::string_view text, Decimal& result, DecimalLimits limits = {});
    // Uses fixed notation for affordable negative exponents and coefficient
    // and exponent notation otherwise, preserving the represented scale.
    [[nodiscard]] DecimalError to_string(
        std::string& result, DecimalLimits limits = {}) const;

    [[nodiscard]] bool same_representation(const Decimal& other) const noexcept;
    [[nodiscard]] DecimalError compare(
        const Decimal& other, std::strong_ordering& result, DecimalLimits limits = {}) const;
    [[nodiscard]] DecimalError equal(
        const Decimal& other, bool& result, DecimalLimits limits = {}) const;
    // Removes trailing coefficient zeros and gives all zero values exponent 0.
    [[nodiscard]] DecimalError normalize(Decimal& result, DecimalLimits limits = {}) const;

    [[nodiscard]] DecimalError add(
        const Decimal& other, Decimal& result, DecimalLimits limits = {}) const;
    [[nodiscard]] DecimalError subtract(
        const Decimal& other, Decimal& result, DecimalLimits limits = {}) const;
    [[nodiscard]] DecimalError multiply(
        const Decimal& other, Decimal& result, DecimalLimits limits = {}) const;
    // Division and rescaling accept an explicit exponent and rounding mode.
    // The exact mode reports inexact if any nonzero digits would be discarded.
    [[nodiscard]] DecimalError divide(
        const Decimal& other, const Integer& target_exponent, DecimalRounding mode,
        Decimal& result, DecimalLimits limits = {}) const;
    [[nodiscard]] DecimalError rescale(
        const Integer& target_exponent, DecimalRounding mode,
        Decimal& result, DecimalLimits limits = {}) const;
    // Rounds to at most significant_digits coefficient digits, preserving
    // the existing scale when the coefficient already fits.
    [[nodiscard]] DecimalError round(
        std::size_t significant_digits, DecimalRounding mode,
        Decimal& result, DecimalLimits limits = {}) const;

private:
    Decimal(Integer coefficient, Integer exponent);
    [[nodiscard]] DecimalError combine(
        IntegerOperation operation, const Decimal& other, Decimal& result, DecimalLimits limits) const;

    Integer coefficient_;
    Integer exponent_;
};

}  // namespace ddm
