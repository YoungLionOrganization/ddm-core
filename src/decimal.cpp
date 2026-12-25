// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/decimal.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <new>
#include <utility>

namespace ddm {

namespace {

using enum DecimalError;
using enum DecimalRounding;
using enum IntegerOperation;
constexpr auto base = IntegerBase::decimal;
constexpr auto kind = IntegerKind::signed_integer;
constexpr auto max_bits = std::numeric_limits<std::size_t>::max() / 16;

bool operation_cancelled(const IntegerLimits& limits) noexcept {
    return limits.context && limits.context->checkpoint() != OperationStatus::ok;
}

bool fits(const Integer& value, const IntegerLimits& limits) {
    const auto bits = value.bit_width();
    return limits.max_bits <= max_bits && bits <= limits.max_bits &&
        bits / 32 + (bits % 32 != 0) <= limits.max_work;
}

bool fits(const Decimal& value, const IntegerLimits& limits) {
    return fits(value.coefficient(), limits) && fits(value.exponent(), limits);
}

DecimalError from_integer(IntegerError error) {
    switch (error) {
        case IntegerError::none: return none;
        case IntegerError::cancelled: return cancelled;
        case IntegerError::resource_limit: return resource_limit;
        case IntegerError::division_by_zero: return division_by_zero;
        default: return invalid_input;
    }
}

Integer count_as_integer(std::size_t count) {
    return Integer::from_signed(static_cast<std::int64_t>(count));
}

IntegerLimits exponent_work(IntegerLimits limits) {
    // Adding or subtracting up to three bounded integers can require two
    // extra bits. These intermediates are never stored as result components.
    limits.max_bits += 2;
    return limits;
}

bool valid_mode(DecimalRounding mode) {
    switch (mode) {
        case exact:
        case toward_zero:
        case away_from_zero:
        case toward_negative:
        case toward_positive:
        case half_away_from_zero:
        case half_even:
            return true;
    }
    return false;
}

DecimalError power_of_ten(
    const Integer& exponent, Integer& result, DecimalLimits limits) {
    std::uint64_t scale = 0;
    if (exponent.to_unsigned(scale) != IntegerError::none || scale > limits.max_scale) {
        return resource_limit;
    }
    return from_integer(Integer::from_signed(10).power(exponent, result, limits.integer));
}

DecimalError scale_up(
    const Integer& value, const Integer& exponent, Integer& result, DecimalLimits limits) {
    if (value.bit_width() == 0 || exponent.bit_width() == 0) {
        result = value;
        return none;
    }
    Integer power;
    if (auto error = power_of_ten(exponent, power, limits); error != none) {
        return error;
    }
    return from_integer(value.apply(multiply, power, result, limits.integer));
}

DecimalError round_nearest(
    const Integer& quotient, const Integer& remainder, const Integer& denominator,
    DecimalRounding mode, bool& increment, IntegerLimits limits) {
    Integer distance;
    Integer remaining;
    if (const auto error = remainder.abs(distance, limits); error != IntegerError::none) {
        return from_integer(error);
    }
    if (const auto error = denominator.abs(remaining, limits); error != IntegerError::none) {
        return from_integer(error);
    }
    if (const auto error = remaining.apply(subtract, distance, remaining, limits);
        error != IntegerError::none) {
        return from_integer(error);
    }
    increment = distance > remaining;
    if (distance == remaining) {
        if (mode == half_away_from_zero) {
            increment = true;
        } else {
            Integer parity;
            if (const auto error = quotient.apply(
                    bitwise_and, Integer::from_signed(1), parity, limits);
                error != IntegerError::none) {
                return from_integer(error);
            }
            increment = parity.bit_width() != 0;
        }
    }
    return none;
}

DecimalError rounded_quotient(
    const Integer& numerator, const Integer& denominator, DecimalRounding mode,
    Integer& quotient, IntegerLimits limits) {
    if (const auto error = numerator.apply(divide, denominator, quotient, limits);
        error != IntegerError::none) {
        return from_integer(error);
    }
    if (mode == toward_zero) {
        return none;
    }
    Integer remainder;
    if (const auto error = numerator.apply(modulo, denominator, remainder, limits);
        error != IntegerError::none) {
        return from_integer(error);
    }
    if (remainder.bit_width() == 0) {
        return none;
    }
    if (mode == exact) {
        return inexact;
    }
    const bool negative = numerator.negative() != denominator.negative();
    bool increment = mode == away_from_zero ||
        (mode == toward_negative && negative) || (mode == toward_positive && !negative);
    if (mode == half_away_from_zero || mode == half_even) {
        if (const auto error = round_nearest(quotient, remainder, denominator, mode, increment, limits);
            error != none) {
            return error;
        }
    }
    if (increment) {
        return from_integer(quotient.apply(add, Integer::from_signed(negative ? -1 : 1), quotient, limits));
    }
    return none;
}

}  // namespace

Decimal::Decimal(Integer coefficient, Integer exponent)
    : coefficient_(std::move(coefficient)), exponent_(std::move(exponent)) {}

DecimalError Decimal::from_parts(
    const Integer& coefficient, const Integer& exponent, Decimal& result, DecimalLimits limits) {
    if (operation_cancelled(limits.integer)) {
        return cancelled;
    }
    try {
        if (!fits(coefficient, limits.integer) || !fits(exponent, limits.integer)) {
            return resource_limit;
        }
        Decimal value;
        if (auto error = coefficient.convert(kind, value.coefficient_); error != IntegerError::none) {
            return from_integer(error);
        }
        if (auto error = exponent.convert(kind, value.exponent_); error != IntegerError::none) {
            return from_integer(error);
        }
        result = std::move(value);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

DecimalError Decimal::parse(std::string_view text, Decimal& result, DecimalLimits limits) {
    if (operation_cancelled(limits.integer)) {
        return cancelled;
    }
    try {
        if (text.empty()) {
            return invalid_input;
        }
        if (text.size() > limits.integer.max_work || text.size() > max_bits) {
            return resource_limit;
        }
        if (limits.integer.context) {
            const auto status = limits.integer.context->charge_work(text.size());
            if (status != OperationStatus::ok) {
                return status == OperationStatus::cancelled ? cancelled : resource_limit;
            }
        }
        std::string digits;
        if (text.front() == '-' || text.front() == '+') {
            if (text.front() == '-') {
                digits.push_back('-');
            }
            text.remove_prefix(1);
        }
        const auto sign_length = digits.size();
        bool point = false;
        std::size_t fraction = 0;
        while (!text.empty() && text.front() != 'e' && text.front() != 'E') {
            const char character = text.front();
            if (character >= '0' && character <= '9') {
                digits.push_back(character);
                fraction += point;
            } else if (character == '.' && !point) {
                point = true;
            } else {
                return invalid_input;
            }
            text.remove_prefix(1);
        }
        if (digits.size() == sign_length) {
            return invalid_input;
        }
        Integer coefficient;
        Integer exponent;
        if (auto error = Integer::parse(digits, base, kind, coefficient, limits.integer);
            error != IntegerError::none) {
            return from_integer(error);
        }
        if (!text.empty()) {
            if (auto error = Integer::parse(text.substr(1), base, kind, exponent, limits.integer);
                error != IntegerError::none) {
                return from_integer(error);
            }
        }
        if (fraction != 0) {
            if (auto error = exponent.apply(IntegerOperation::subtract, count_as_integer(fraction), exponent, limits.integer);
                error != IntegerError::none) {
                return from_integer(error);
            }
        }
        result = Decimal(std::move(coefficient), std::move(exponent));
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

DecimalError Decimal::to_string(std::string& result, DecimalLimits limits) const {
    if (operation_cancelled(limits.integer)) {
        return cancelled;
    }
    try {
        if (!fits(*this, limits.integer)) {
            return resource_limit;
        }
        std::string text;
        if (const auto error = coefficient_.to_string(base, text, limits.integer); error != IntegerError::none) {
            return from_integer(error);
        }
        const auto room = std::min(limits.integer.max_work, text.max_size());
        if (text.size() > room) {
            return resource_limit;
        }
        if (exponent_.bit_width() == 0) {
            result = std::move(text);
            return none;
        }
        std::int64_t native_exponent = 0;
        if (exponent_.negative() && exponent_.to_signed(native_exponent) == IntegerError::none) {
            // Avoid negating INT64_MIN.
            const auto places = static_cast<std::uint64_t>(-(native_exponent + 1)) + 1;
            const std::size_t sign_length = coefficient_.negative() ? 1 : 0;
            if (places <= limits.max_scale) {
                if (places < text.size() - sign_length && text.size() < room) {
                    text.insert(text.size() - static_cast<std::size_t>(places), 1, '.');
                    result = std::move(text);
                    return none;
                }
                if (places >= text.size() - sign_length && places <= room && sign_length + 2 <= room - places) {
                    text.insert(sign_length, static_cast<std::size_t>(places) - (text.size() - sign_length), '0');
                    text.insert(sign_length, "0.");
                    result = std::move(text);
                    return none;
                }
            }
        }
        std::string exponent_text;
        if (const auto error = exponent_.to_string(base, exponent_text, limits.integer);
            error != IntegerError::none) {
            return from_integer(error);
        }
        const std::string_view marker = exponent_.negative() ? "e" : "e+";
        if (marker.size() > room - text.size() || exponent_text.size() > room - text.size() - marker.size()) {
            return resource_limit;
        }
        text.append(marker);
        text.append(exponent_text);
        result = std::move(text);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

bool Decimal::same_representation(const Decimal& other) const noexcept {
    return coefficient_ == other.coefficient_ && exponent_ == other.exponent_;
}

DecimalError Decimal::compare(
    const Decimal& other, std::strong_ordering& result, DecimalLimits limits) const {
    if (operation_cancelled(limits.integer)) {
        return cancelled;
    }
    try {
        if (!fits(*this, limits.integer) || !fits(other, limits.integer)) {
            return resource_limit;
        }
        if (exponent_ == other.exponent_ || coefficient_.negative() != other.coefficient_.negative() ||
            coefficient_.bit_width() == 0 || other.coefficient_.bit_width() == 0) {
            result = coefficient_ <=> other.coefficient_;
            return none;
        }
        std::string left;
        std::string right;
        if (const auto error = coefficient_.to_string(base, left, limits.integer); error != IntegerError::none) {
            return from_integer(error);
        }
        if (const auto error = other.coefficient_.to_string(base, right, limits.integer); error != IntegerError::none) {
            return from_integer(error);
        }
        const std::size_t offset = coefficient_.negative() ? 1 : 0;
        const auto work = exponent_work(limits.integer);
        Integer left_places;
        Integer right_places;
        if (const auto error = exponent_.apply(IntegerOperation::add, count_as_integer(left.size() - offset), left_places, work);
            error != IntegerError::none) {
            return from_integer(error);
        }
        if (const auto error = other.exponent_.apply(
                IntegerOperation::add, count_as_integer(right.size() - offset), right_places, work);
            error != IntegerError::none) {
            return from_integer(error);
        }
        auto order = left_places <=> right_places;
        if (order == 0) {
            for (std::size_t i = offset; i < std::max(left.size(), right.size()) && order == 0; ++i) {
                const char left_digit = i < left.size() ? left[i] : '0';
                const char right_digit = i < right.size() ? right[i] : '0';
                order = left_digit <=> right_digit;
            }
        }
        result = coefficient_.negative() ? 0 <=> order : order;
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

DecimalError Decimal::equal(const Decimal& other, bool& result, DecimalLimits limits) const {
    auto order = std::strong_ordering::equal;
    if (auto error = compare(other, order, limits); error != none) {
        return error;
    }
    result = order == 0;
    return none;
}

DecimalError Decimal::normalize(Decimal& result, DecimalLimits limits) const {
    if (operation_cancelled(limits.integer)) {
        return cancelled;
    }
    try {
        if (!fits(*this, limits.integer)) {
            return resource_limit;
        }
        if (coefficient_.bit_width() == 0) {
            result = Decimal{};
            return none;
        }
        std::string digits;
        if (const auto error = coefficient_.to_string(base, digits, limits.integer); error != IntegerError::none) {
            return from_integer(error);
        }
        const auto retained = digits.find_last_not_of('0') + 1;
        if (retained == digits.size()) {
            result = *this;
            return none;
        }
        Integer exponent;
        if (const auto error = exponent_.apply(
                IntegerOperation::add, count_as_integer(digits.size() - retained), exponent, limits.integer);
            error != IntegerError::none) {
            return from_integer(error);
        }
        Integer coefficient;
        if (const auto error = Integer::parse(
                std::string_view(digits).substr(0, retained), base, kind, coefficient, limits.integer);
            error != IntegerError::none) {
            return from_integer(error);
        }
        result = Decimal(std::move(coefficient), std::move(exponent));
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

DecimalError Decimal::add(const Decimal& other, Decimal& result, DecimalLimits limits) const {
    return combine(IntegerOperation::add, other, result, limits);
}

DecimalError Decimal::subtract(const Decimal& other, Decimal& result, DecimalLimits limits) const {
    return combine(IntegerOperation::subtract, other, result, limits);
}

DecimalError Decimal::combine(
    IntegerOperation operation, const Decimal& other, Decimal& result, DecimalLimits limits) const {
    if (operation_cancelled(limits.integer)) {
        return cancelled;
    }
    try {
        if (!fits(*this, limits.integer) || !fits(other, limits.integer)) {
            return resource_limit;
        }
        const auto& exponent = std::min(exponent_, other.exponent_);
        Decimal left;
        Decimal right;
        if (auto error = rescale(exponent, exact, left, limits); error != none) {
            return error;
        }
        if (auto error = other.rescale(exponent, exact, right, limits); error != none) {
            return error;
        }
        Integer coefficient;
        if (auto error = left.coefficient_.apply(operation, right.coefficient_, coefficient, limits.integer);
            error != IntegerError::none) {
            return from_integer(error);
        }
        result = Decimal(std::move(coefficient), exponent);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

DecimalError Decimal::multiply(const Decimal& other, Decimal& result, DecimalLimits limits) const {
    if (operation_cancelled(limits.integer)) {
        return cancelled;
    }
    try {
        Integer coefficient;
        Integer exponent;
        if (auto error = coefficient_.apply(IntegerOperation::multiply, other.coefficient_, coefficient, limits.integer);
            error != IntegerError::none) {
            return from_integer(error);
        }
        if (auto error = exponent_.apply(IntegerOperation::add, other.exponent_, exponent, limits.integer);
            error != IntegerError::none) {
            return from_integer(error);
        }
        result = Decimal(std::move(coefficient), std::move(exponent));
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

DecimalError Decimal::divide(
    const Decimal& other, const Integer& target_exponent, DecimalRounding mode,
    Decimal& result, DecimalLimits limits) const {
    if (operation_cancelled(limits.integer)) {
        return cancelled;
    }
    try {
        if (!valid_mode(mode)) {
            return invalid_input;
        }
        if (!fits(*this, limits.integer) || !fits(other, limits.integer) || !fits(target_exponent, limits.integer)) {
            return resource_limit;
        }
        if (other.coefficient_.bit_width() == 0) {
            return division_by_zero;
        }
        Integer target;
        if (auto error = target_exponent.convert(kind, target); error != IntegerError::none) {
            return from_integer(error);
        }
        if (coefficient_.bit_width() == 0) {
            result = Decimal(Integer{}, std::move(target));
            return none;
        }
        Integer delta;
        const auto work = exponent_work(limits.integer);
        if (const auto error = exponent_.apply(IntegerOperation::subtract, other.exponent_, delta, work);
            error != IntegerError::none) {
            return from_integer(error);
        }
        if (const auto error = delta.apply(IntegerOperation::subtract, target, delta, work);
            error != IntegerError::none) {
            return from_integer(error);
        }
        Integer scaled;
        const Integer* numerator = &coefficient_;
        const Integer* denominator = &other.coefficient_;
        if (delta.negative()) {
            if (const auto error = delta.abs(delta, work); error != IntegerError::none) {
                return from_integer(error);
            }
            if (const auto error = scale_up(*denominator, delta, scaled, limits); error != none) {
                return error;
            }
            denominator = &scaled;
        } else if (delta.bit_width() != 0) {
            if (const auto error = scale_up(*numerator, delta, scaled, limits); error != none) {
                return error;
            }
            numerator = &scaled;
        }
        Integer coefficient;
        if (const auto error = rounded_quotient(*numerator, *denominator, mode, coefficient, limits.integer); error != none) {
            return error;
        }
        result = Decimal(std::move(coefficient), std::move(target));
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

DecimalError Decimal::rescale(
    const Integer& target_exponent, DecimalRounding mode, Decimal& result, DecimalLimits limits) const {
    if (operation_cancelled(limits.integer)) {
        return cancelled;
    }
    try {
        if (!valid_mode(mode)) {
            return invalid_input;
        }
        if (!fits(*this, limits.integer) || !fits(target_exponent, limits.integer)) {
            return resource_limit;
        }
        if (coefficient_.bit_width() == 0 || exponent_ == target_exponent) {
            return from_parts(coefficient_, target_exponent, result, limits);
        }
        return divide(Decimal(Integer::from_signed(1), Integer{}), target_exponent, mode, result, limits);
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

DecimalError Decimal::round(
    std::size_t significant_digits, DecimalRounding mode, Decimal& result, DecimalLimits limits) const {
    if (operation_cancelled(limits.integer)) {
        return cancelled;
    }
    try {
        if (significant_digits == 0 || !valid_mode(mode)) {
            return invalid_input;
        }
        if (!fits(*this, limits.integer)) {
            return resource_limit;
        }
        std::string digits;
        if (const auto error = coefficient_.to_string(base, digits, limits.integer); error != IntegerError::none) {
            return from_integer(error);
        }
        const auto precision = digits.size() - coefficient_.negative();
        if (precision <= significant_digits) {
            result = *this;
            return none;
        }
        Integer target;
        if (const auto error = exponent_.apply(
                IntegerOperation::add, count_as_integer(precision - significant_digits), target, limits.integer);
            error != IntegerError::none) {
            return from_integer(error);
        }
        Decimal rounded;
        if (const auto error = rescale(target, mode, rounded, limits); error != none) {
            return error;
        }
        if (const auto error = rounded.coefficient_.to_string(base, digits, limits.integer);
            error != IntegerError::none) {
            return from_integer(error);
        }
        if (digits.size() - rounded.coefficient_.negative() > significant_digits) {
            if (const auto error = target.apply(IntegerOperation::add, Integer::from_signed(1), target, limits.integer);
                error != IntegerError::none) {
                return from_integer(error);
            }
            return rounded.rescale(target, exact, result, limits);
        }
        result = std::move(rounded);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

}  // namespace ddm
