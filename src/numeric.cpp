// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/numeric.hpp"
#include "ddm/binary.hpp"
#include "error_boundary.hpp"

#include "float_bits.hpp"
#include <algorithm>
#include <utility>

namespace ddm {
namespace {

using Code = DocumentErrorCode;

DocumentError numeric_error(Code code) {
    return {code, 0, std::nullopt};
}

DocumentError integer_error(IntegerError reason) {
    if (reason == IntegerError::cancelled) {
        return numeric_error(Code::cancelled);
    }
    return numeric_error(reason == IntegerError::resource_limit ? Code::resource_limit : Code::invalid_structure);
}

DocumentError decimal_error(DecimalError reason) {
    if (reason == DecimalError::cancelled) {
        return numeric_error(Code::cancelled);
    }
    return numeric_error(reason == DecimalError::resource_limit ? Code::resource_limit : Code::invalid_structure);
}

DecimalLimits inherit_context(const DocumentReader& reader, DecimalLimits limits) {
    if (!limits.integer.context) {
        limits.integer.context = reader.operation_context();
    }
    return limits;
}

DocumentResult<Decimal> as_decimal(const DocumentReader& context, const FieldValue& value, DecimalLimits limits) {
    if (value.type == ValueType::decimal) {
        return decode_decimal(context, value, limits);
    }
    const auto integer = decode_integer(value, limits.integer);
    if (const auto* error = std::get_if<DocumentError>(&integer)) {
        return *error;
    }
    Integer coefficient;
    const auto converted = std::get<Integer>(integer).convert(IntegerKind::signed_integer, coefficient);
    if (converted != IntegerError::none) {
        return integer_error(converted);
    }
    Decimal result;
    const auto assembled = Decimal::from_parts(coefficient, Integer::from_signed(0), result, limits);
    if (assembled != DecimalError::none) {
        return decimal_error(assembled);
    }
    return result;
}

}  // namespace

DocumentResult<Integer> decode_integer(const FieldValue& value, IntegerLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<Integer> {
        if (value.type != ValueType::integer && value.type != ValueType::unsigned_integer) {
            return numeric_error(Code::unsupported_feature);
        }
        detail::context_checkpoint(limits.context);
        const auto kind = value.type == ValueType::integer ? IntegerKind::signed_integer : IntegerKind::unsigned_integer;
        Integer result(kind);
        if (const auto outcome = Integer::from_bytes(value.bytes, kind, result, limits); outcome != IntegerError::none) {
            return integer_error(outcome);
        }
        return result;
    });
}

DocumentResult<FieldValue> encode_integer(const Integer& value, IntegerLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<FieldValue> {
        detail::context_checkpoint(limits.context);
        FieldValue result{value.kind() == IntegerKind::signed_integer ? ValueType::integer : ValueType::unsigned_integer, {}};
        if (const auto outcome = value.to_bytes(result.bytes, limits); outcome != IntegerError::none) {
            return integer_error(outcome);
        }
        return result;
    });
}

DocumentResult<Decimal> decode_decimal(const DocumentReader& context, const FieldValue& value, DecimalLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<Decimal> {
        limits = inherit_context(context, std::move(limits));
        detail::context_checkpoint(limits.integer.context);
        if (value.type != ValueType::decimal) {
            return numeric_error(Code::unsupported_feature);
        }
        const auto parts = context.decimal_parts(value);
        if (const auto* error = std::get_if<DocumentError>(&parts)) {
            return *error;
        }
        const auto& [coefficient_bytes, exponent_bytes] = std::get<DecimalParts>(parts);
        Integer coefficient;
        Integer exponent;
        for (const auto& [bytes, result] : {
                 std::pair{coefficient_bytes, &coefficient}, std::pair{exponent_bytes, &exponent}}) {
            const auto outcome = Integer::from_bytes(bytes, IntegerKind::signed_integer, *result, limits.integer);
            if (outcome != IntegerError::none) {
                return integer_error(outcome);
            }
        }
        Decimal result;
        if (const auto outcome = Decimal::from_parts(coefficient, exponent, result, limits); outcome != DecimalError::none) {
            return decimal_error(outcome);
        }
        return result;
    });
}

DocumentResult<FieldValue> encode_decimal(const Decimal& value, std::size_t length_width, DecimalLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<FieldValue> {
        detail::context_checkpoint(limits.integer.context);
        if (length_width == 0 || length_width > sizeof(std::uint64_t)) {
            return numeric_error(Code::invalid_width);
        }
        std::vector<std::byte> coefficient;
        std::vector<std::byte> exponent;
        if (const auto result = value.coefficient().to_bytes(coefficient, limits.integer); result != IntegerError::none) {
            return integer_error(result);
        }
        if (const auto result = value.exponent().to_bytes(exponent, limits.integer); result != IntegerError::none) {
            return integer_error(result);
        }
        const auto fits_width = [length_width](std::size_t size) {
            return length_width == sizeof(std::uint64_t) ||
                   static_cast<std::uint64_t>(size) < (std::uint64_t{1} << (length_width * 8));
        };
        if (!fits_width(coefficient.size()) || !fits_width(exponent.size())) {
            return numeric_error(Code::invalid_width);
        }
        FieldValue result{ValueType::decimal, {}};
        const auto header = length_width * 2;
        if (coefficient.size() > result.bytes.max_size() - header ||
            exponent.size() > result.bytes.max_size() - header - coefficient.size()) {
            return numeric_error(Code::resource_limit);
        }
        auto [alloc_status, alloc_lease] = OperationContext::AllocationLease::acquire(
            limits.integer.context, header + coefficient.size() + exponent.size());
        detail::require_status(alloc_status);
        result.bytes.resize(header + coefficient.size() + exponent.size());
        BinaryWriter writer(result.bytes);
        if (writer.write_uint_le(length_width, coefficient.size()) != BinaryError::none ||
            writer.write_bytes(coefficient) != BinaryError::none ||
            writer.write_uint_le(length_width, exponent.size()) != BinaryError::none ||
            writer.write_bytes(exponent) != BinaryError::none) {
            return numeric_error(Code::invalid_structure);
        }
        return result;
    });
}

DocumentResult<std::strong_ordering> compare_numeric(
    const DocumentReader& context, const FieldValue& lhs, const FieldValue& rhs, DecimalLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<std::strong_ordering> {
        limits = inherit_context(context, std::move(limits));
        detail::context_checkpoint(limits.integer.context);
        if (lhs.type != ValueType::decimal && rhs.type != ValueType::decimal) {
            const auto left = decode_integer(lhs, limits.integer);
            if (const auto* error = std::get_if<DocumentError>(&left)) {
                return *error;
            }
            const auto right = decode_integer(rhs, limits.integer);
            if (const auto* error = std::get_if<DocumentError>(&right)) {
                return *error;
            }
            return std::get<Integer>(left) <=> std::get<Integer>(right);
        }
        const auto left = as_decimal(context, lhs, limits);
        if (const auto* error = std::get_if<DocumentError>(&left)) {
            return *error;
        }
        const auto right = as_decimal(context, rhs, limits);
        if (const auto* error = std::get_if<DocumentError>(&right)) {
            return *error;
        }
        auto order = std::strong_ordering::equal;
        const auto outcome = std::get<Decimal>(left).compare(std::get<Decimal>(right), order, limits);
        if (outcome != DecimalError::none) {
            return decimal_error(outcome);
        }
        return order;
    });
}

DocumentResult<FloatBits> decode_float(const FieldValue& value) {
    if (value.type != ValueType::floating) return numeric_error(Code::unsupported_feature);
    const auto width = value.bytes.size();
    if (width != 4 && width != 8) return numeric_error(Code::invalid_structure);
    std::uint64_t bits{};
    if (BinaryReader(value.bytes).read_uint_le(width, bits) != BinaryError::none)
        return numeric_error(Code::invalid_structure);
    return width == 4 ? FloatBits{static_cast<std::uint32_t>(bits)} : FloatBits{bits};
}

DocumentResult<FieldValue> encode_float(FloatBits bits) {
    return detail::translate_document_result([&]() -> DocumentResult<FieldValue> {
        const auto width = bits.index() == 0 ? 4u : 8u;
        FieldValue result{ValueType::floating, std::vector<std::byte>(width)};
        const auto raw = std::visit([](auto x) -> std::uint64_t { return x; }, bits);
        if (BinaryWriter(result.bytes).write_uint_le(width, raw) != BinaryError::none)
            return numeric_error(Code::invalid_structure);
        return result;
    });
}

namespace {
struct Parts {
    bool wide;
    std::uint64_t raw;
    int fraction_bits() const { return wide ? 52 : 23; }
    int bias() const { return wide ? 1023 : 127; }
    int exponent_mask() const { return 2 * bias() + 1; }
    std::uint64_t unit() const { return 1ULL << fraction_bits(); }
    std::uint64_t fraction() const { return raw & (unit() - 1); }
    bool negative() const { return (raw >> (wide ? 63 : 31)) != 0; }
    int exponent() const { return static_cast<int>((raw >> fraction_bits()) & exponent_mask()); }
};

Parts split(FloatBits bits) {
    return {bits.index() != 0, std::visit([](auto x) -> std::uint64_t { return x; }, bits)};
}
}  // namespace

FloatClassification classify_float(FloatBits bits) noexcept {
    const auto p = split(bits);
    auto category = FloatClass::normal;
    if (p.exponent() == 0) category = p.fraction() ? FloatClass::subnormal : FloatClass::zero;
    if (p.exponent() == p.exponent_mask()) category = p.fraction() ? FloatClass::nan : FloatClass::infinity;
    return {category, p.negative()};
}



namespace {
FloatBits pack(bool wide, bool negative, std::uint64_t magnitude) {
    magnitude |= std::uint64_t(negative) << (wide ? 63 : 31);
    return wide ? FloatBits{magnitude} : FloatBits{static_cast<std::uint32_t>(magnitude)};
}

FloatResult rounded(FloatBits bits, bool loss, FloatMode mode) {
    if (loss && mode == FloatMode::exact) return FloatError::inexact;
    return FloatOutcome{bits, loss};
}
}  // namespace

FloatResult convert_float(FloatBits bits, FloatWidth target, FloatMode mode) {
    const auto p = split(bits);
    if (p.wide == (target == FloatWidth::binary64)) return FloatOutcome{bits, false};
    if (!p.wide) return FloatOutcome{detail::widen_float(std::get<0>(bits)), false};
    const auto magnitude = p.raw & 0x7fffffffffffffffULL;
    if (p.exponent() == 2047) {
        auto payload = p.fraction() >> 29;
        if (!payload && p.fraction()) payload = 1;
        return rounded(pack(false, p.negative(), 0x7f800000 | payload),
                       (p.fraction() & 0x1fffffff) != 0, mode);
    }
    if (magnitude > 0x47efffffe0000000ULL) return FloatError::overflow;
    const int exponent = p.exponent() - 1023;
    // Anything below the halfway point of the least subnormal rounds to zero.
    if (exponent < -150) return rounded(pack(false, p.negative(), 0), magnitude != 0, mode);
    const int shift = 29 + std::max(0, -126 - exponent);
    const auto significand = p.unit() | p.fraction();
    const auto half = 1ULL << (shift - 1);
    const auto tail = significand & (2 * half - 1);
    auto result = significand >> shift;
    if (tail > half || (tail == half && (result & 1))) ++result;
    // The leading bit supplies one exponent unit, including carries at boundaries.
    result += std::uint64_t(std::max(0, exponent + 126)) << 23;
    return rounded(pack(false, p.negative(), result), tail != 0, mode);
}

namespace {
// Exact intermediates are bounded by the input formats (at most 2099
// significant bits for an aligned sum). Reuse the checked Integer operations.
void require_integer(IntegerError e) {
    if (e != IntegerError::none) throw integer_error(e);
}

Integer apply_int(const Integer& a, IntegerOperation op, const Integer& b, IntegerLimits limits = {}) {
    Integer result;
    require_integer(a.apply(op, b, result, limits));
    return result;
}

Integer shift(const Integer& value, int count, IntegerLimits limits = {}) {
    Integer result;
    require_integer(value.shift_left(count, result, limits));
    return result;
}

int scale(Parts p) {
    return std::max(p.exponent(), 1) - p.bias() - p.fraction_bits();
}

Integer significand(Parts p) {
    auto n = static_cast<std::int64_t>(p.fraction() + (p.exponent() ? p.unit() : 0));
    return Integer::from_signed(p.negative() ? -n : n);
}

// Round |n| / |d| times 2^power exactly once, including gradual underflow.
FloatResult round_ratio(const Integer& n, const Integer& d, int power, bool wide,
                        bool sign, FloatMode mode, IntegerLimits limits = {}) {
    if (!n.bit_width()) return FloatOutcome{pack(wide, sign, 0), false};
    Integer a, b;
    require_integer(n.abs(a, limits));
    require_integer(d.abs(b, limits));
    const Parts format{wide, 0};
    int exponent = static_cast<int>(a.bit_width()) - static_cast<int>(b.bit_width());
    if (exponent >= 0 ? a < shift(b, exponent, limits) : shift(a, -exponent, limits) < b)
        --exponent;
    exponent += power;
    if (exponent > format.bias()) return FloatError::overflow;
    exponent = std::max(exponent, 1 - format.bias());
    const int delta = power + format.fraction_bits() - exponent;
    if (delta >= 0) a = shift(a, delta, limits);
    else b = shift(b, -delta, limits);
    const auto quotient = apply_int(a, IntegerOperation::divide, b, limits);
    const auto remainder = apply_int(a, IntegerOperation::modulo, b, limits);
    std::uint64_t q{};
    require_integer(quotient.to_unsigned(q));
    const bool loss = remainder.bit_width() != 0;
    if (loss && exponent == format.bias() && q == 2 * format.unit() - 1)
        return FloatError::overflow;
    if (loss) {
        const auto order = remainder <=> apply_int(b, IntegerOperation::subtract, remainder, limits);
        if (order > 0 || (order == 0 && (q & 1))) ++q;
    }
    const auto raw = std::uint64_t(exponent + format.bias() - 1) * format.unit() + q;
    return rounded(pack(wide, sign, raw), loss, mode);
}

bool infinity(Parts p) { return p.exponent() == p.exponent_mask() && !p.fraction(); }
bool nan_bits(Parts p) { return p.exponent() == p.exponent_mask() && p.fraction(); }

template<class Operation>
FloatResult binary_float(FloatBits lhs, FloatBits rhs, FloatMode mode, Operation operation) {
    const auto width = lhs.index() || rhs.index() ? FloatWidth::binary64 : FloatWidth::binary32;
    const auto a = split(std::get<FloatOutcome>(convert_float(lhs, width, mode)).bits);
    const auto b = split(std::get<FloatOutcome>(convert_float(rhs, width, mode)).bits);
    for (auto p : {a, b})
        if (nan_bits(p) && !(p.fraction() & (p.unit() >> 1))) return FloatError::invalid_operation;
    if (nan_bits(a)) return convert_float(lhs, width, mode);
    if (nan_bits(b)) return convert_float(rhs, width, mode);
    try {
        return operation(a, b, mode);
    } catch (const DocumentError&) {
        return FloatError::resource_limit;
    } catch (const std::bad_alloc&) {
        return FloatError::resource_limit;
    }
}

FloatResult sum(Parts a, Parts b, FloatMode mode) {
    if (infinity(a) || infinity(b)) {
        if (infinity(a) && infinity(b) && a.negative() != b.negative()) return FloatError::invalid_operation;
        const auto p = infinity(a) ? a : b;
        return FloatOutcome{pack(p.wide, p.negative(), p.unit() * p.exponent_mask()), false};
    }
    const int base = std::min(scale(a), scale(b));
    const auto n = apply_int(shift(significand(a), scale(a) - base), IntegerOperation::add,
                             shift(significand(b), scale(b) - base));
    return round_ratio(n, Integer::from_signed(1), base, a.wide,
                       n.negative() || (a.negative() && b.negative()), mode);
}
}  // namespace

static FloatResult add_float(FloatBits a, FloatBits b, FloatMode mode) {
    return binary_float(a, b, mode, sum);
}

static FloatResult subtract_float(FloatBits a, FloatBits b, FloatMode mode) {
    return binary_float(a, b, mode, [](Parts x, Parts y, FloatMode rounding) {
        y.raw ^= 1ULL << (y.wide ? 63 : 31);
        return sum(x, y, rounding);
    });
}

namespace {
bool zero(Parts p) { return !p.exponent() && !p.fraction(); }

FloatResult signed_limit(Parts p, bool sign, bool infinite) {
    return FloatOutcome{pack(p.wide, sign, infinite ? p.unit() * p.exponent_mask() : 0), false};
}
}  // namespace

static FloatResult multiply_float(FloatBits a, FloatBits b, FloatMode mode) {
    return binary_float(a, b, mode, [](Parts x, Parts y, FloatMode rounding) -> FloatResult {
        const bool sign = x.negative() != y.negative();
        if ((infinity(x) && zero(y)) || (zero(x) && infinity(y))) return FloatError::invalid_operation;
        if (infinity(x) || infinity(y)) return signed_limit(x, sign, true);
        return round_ratio(apply_int(significand(x), IntegerOperation::multiply, significand(y)),
                           Integer::from_signed(1), scale(x) + scale(y), x.wide, sign, rounding);
    });
}

static FloatResult divide_float(FloatBits a, FloatBits b, FloatMode mode) {
    return binary_float(a, b, mode, [](Parts x, Parts y, FloatMode rounding) -> FloatResult {
        const bool sign = x.negative() != y.negative();
        if ((infinity(x) && infinity(y)) || (zero(x) && zero(y))) return FloatError::invalid_operation;
        if (infinity(x)) return signed_limit(x, sign, true);
        if (zero(y)) return FloatError::division_by_zero;
        if (infinity(y)) return signed_limit(x, sign, false);
        return round_ratio(significand(x), significand(y), scale(x) - scale(y), x.wide, sign, rounding);
    });
}

FloatResult calculate_float(FloatOp op, FloatBits lhs, FloatBits rhs, FloatMode mode) {
    switch (op) {
        case FloatOp::add: return add_float(lhs, rhs, mode);
        case FloatOp::subtract: return subtract_float(lhs, rhs, mode);
        case FloatOp::multiply: return multiply_float(lhs, rhs, mode);
        case FloatOp::divide: return divide_float(lhs, rhs, mode);
    }
    return FloatError::invalid_operation;
}

namespace {
using Order = std::partial_ordering;

template<class T>
T checked(DocumentResult<T> result) {
    if (const auto* error = std::get_if<DocumentError>(&result)) throw *error;
    return std::get<T>(std::move(result));
}

void require_decimal(DecimalError error) {
    if (error != DecimalError::none) throw decimal_error(error);
}

Parts widened(FloatBits bits) {
    return split(std::get<FloatOutcome>(convert_float(bits, FloatWidth::binary64, FloatMode::exact)).bits);
}

Order float_order(Parts a, Parts b) {
    if (nan_bits(a) || nan_bits(b)) return Order::unordered;
    if (zero(a) && zero(b)) return Order::equivalent;
    if (a.negative() != b.negative()) return a.negative() ? Order::less : Order::greater;
    return a.negative() ? b.raw <=> a.raw : a.raw <=> b.raw;
}

Integer power_of(int base, int exponent, IntegerLimits limits) {
    Integer result;
    require_integer(Integer::from_signed(base).power(Integer::from_signed(exponent), result, limits));
    return result;
}

Order exact_order(Parts p, const Decimal& other, DecimalLimits limits) {
    if (nan_bits(p)) return Order::unordered;
    if (infinity(p)) return p.negative() ? Order::less : Order::greater;
    if (zero(p)) return Integer{} <=> other.coefficient();
    if (!other.coefficient().bit_width() || other.coefficient().negative() != p.negative())
        return p.negative() ? Order::less : Order::greater;

    // m * 2^-k = (m * 5^k) * 10^-k. Remove trailing powers of two first.
    const auto mantissa = p.fraction() + (p.exponent() ? p.unit() : 0);
    const int zeros = std::countr_zero(mantissa);
    const int exponent = scale(p) + zeros;
    auto coefficient = Integer::from_signed(static_cast<std::int64_t>(mantissa >> zeros) *
                                            (p.negative() ? -1 : 1));
    if (exponent < 0)
        coefficient = apply_int(coefficient, IntegerOperation::multiply,
                                power_of(5, -exponent, limits.integer), limits.integer);
    else
        coefficient = shift(coefficient, exponent, limits.integer);
    Decimal value;
    require_decimal(Decimal::from_parts(coefficient, Integer::from_signed(std::min(0, exponent)), value, limits));
    auto order = std::strong_ordering::equal;
    require_decimal(value.compare(other, order, limits));
    return order;
}
}  // namespace

DocumentResult<std::partial_ordering> compare_float_exact(
    const DocumentReader& reader, const FieldValue& lhs, const FieldValue& rhs, DecimalLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<Order> {
        limits = inherit_context(reader, limits);
        detail::context_checkpoint(limits.integer.context);
        if (lhs.type == ValueType::floating) {
            const auto a = checked(decode_float(lhs));
            if (rhs.type == ValueType::floating)
                return float_order(widened(a), widened(checked(decode_float(rhs))));
            return exact_order(split(a), checked(as_decimal(reader, rhs, limits)), limits);
        }
        if (rhs.type != ValueType::floating) return numeric_error(Code::unsupported_feature);
        const auto other = checked(as_decimal(reader, lhs, limits));
        return 0 <=> exact_order(split(checked(decode_float(rhs))), other, limits);
    });
}

namespace {
FloatOutcome round_for_comparison(const Integer& n, const Integer& d, bool wide, IntegerLimits limits) {
    const auto result = round_ratio(n, d, 0, wide, n.negative(), FloatMode::nearest_even, limits);
    if (const auto* error = std::get_if<FloatError>(&result))
        throw numeric_error(*error == FloatError::overflow ? Code::constraint_violation : Code::resource_limit);
    return std::get<FloatOutcome>(result);
}

FloatOutcome round_decimal(const Decimal& input, bool wide, DecimalLimits limits) {
    Decimal value;
    require_decimal(input.normalize(value, limits));
    if (!value.coefficient().bit_width()) return {pack(wide, false, 0), false};
    Integer absolute;
    require_integer(value.exponent().abs(absolute, limits.integer));
    std::uint64_t scale10{};
    if (absolute.to_unsigned(scale10) != IntegerError::none || scale10 > limits.max_scale ||
        scale10 > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
        throw numeric_error(Code::resource_limit);

    const auto factor = power_of(10, static_cast<int>(scale10), limits.integer);
    const bool fraction = value.exponent().negative();
    const auto n = fraction ? value.coefficient()
                            : apply_int(value.coefficient(), IntegerOperation::multiply, factor, limits.integer);
    const auto d = fraction ? factor : Integer::from_signed(1);
    return round_for_comparison(n, d, wide, limits.integer);
}
}  // namespace

DocumentResult<FloatComparison> compare_float_rounded(
    const DocumentReader& reader, const FieldValue& lhs, const FieldValue& rhs, DecimalLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<FloatComparison> {
        limits = inherit_context(reader, limits);
        detail::context_checkpoint(limits.integer.context);
        const bool left = lhs.type == ValueType::floating;
        const bool right = rhs.type == ValueType::floating;
        if (!left && !right) return numeric_error(Code::unsupported_feature);
        if (left && right) {
            const auto a = checked(decode_float(lhs));
            const auto b = checked(decode_float(rhs));
            return FloatComparison{float_order(widened(a), widened(b)), false};
        }
        Decimal number;
        if (!left) number = checked(as_decimal(reader, lhs, limits));
        const auto bits = checked(decode_float(left ? lhs : rhs));
        if (left) number = checked(as_decimal(reader, rhs, limits));
        const bool wide = bits.index() != 0;
        const auto converted = (left ? rhs : lhs).type == ValueType::decimal
            ? round_decimal(number, wide, limits)
            : round_for_comparison(number.coefficient(), Integer::from_signed(1), wide, limits.integer);
        const auto order = float_order(split(bits), split(converted.bits));
        return FloatComparison{left ? order : 0 <=> order, converted.inexact};
    });
}

}  // namespace ddm
