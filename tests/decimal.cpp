// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/decimal.hpp"

#include <compare>
#include <cstdio>
#include <cstdlib>

namespace {

using ddm::Decimal;
using ddm::DecimalLimits;
using ddm::DecimalRounding;
using ddm::Integer;
using enum ddm::DecimalError;
using enum ddm::DecimalRounding;

void check(bool passed, const char* message) {
    if (!passed) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

Decimal parse(std::string_view text) {
    Decimal result;
    check(Decimal::parse(text, result) == none, "parse decimal");
    return result;
}

std::string format(const Decimal& value, DecimalLimits limits = {}) {
    std::string text;
    check(value.to_string(text, limits) == none, "format decimal");
    return text;
}

bool equal(const Decimal& left, const Decimal& right) {
    bool result = false;
    check(left.equal(right, result) == none, "compare numeric equality");
    return result;
}

void test_representations() {
    const std::string_view samples[] = {
        "0", "0.00", "-0.02", "1.20", "-125.40", "20e+4", "42e-9223372036854775808",
        "10e+922337203685477580800000", "-11e-922337203685477580800000",
    };
    for (const auto sample : samples) {
        const auto value = parse(sample);
        check(format(value) == sample, "format preserves coefficient and exponent");
        check(parse(format(value)).same_representation(value), "parse and format round trip");
    }
    check(format(parse("+.1200E+1")) == "1.200", "parse sign, point and exponent");
    check(format(parse("-0.")) == "0", "parse trailing point and zero sign");
    check(format(parse("-0.000")) == "0.000", "signed zero keeps its scale");
    check(format(parse("0.0012"), {{}, 2}) == "12e-4", "fallback notation limits fixed expansion");
    check(format(parse("123456e-2"), {{64, 10}, 20}) == "1234.56", "render bounded fixed expansion");
    auto value = parse("99");
    for (const auto input : {"", "+", ".", "+.", "1e", "1.e-", "1e+1.0", "0x1", "1..0", " 1", "1 "}) {
        check(Decimal::parse(input, value) == invalid_input, "reject malformed decimal");
    }
    check(format(value) == "99", "parsing errors preserve result");
    check(Decimal::from_parts(Integer::from_unsigned(42), Integer::from_unsigned(1), value) == none &&
          format(value) == "42e+1" && value.coefficient().kind() == ddm::IntegerKind::signed_integer,
          "accept and normalize integer kinds");
    check(Decimal::from_parts(value.coefficient(), value.exponent(), value) == none &&
          format(value) == "42e+1", "construct from aliased components");
    check(Decimal::from_parts(Integer::from_signed(-42), Integer::from_signed(-3), value) == none &&
          format(value) == "-0.042", "construct from signed integer components");
}

void test_equivalence() {
    auto value = parse("1.00");
    const auto one = parse("1");
    check(!value.same_representation(one) && equal(value, one), "numeric equality ignores trailing zeros");
    check(value.normalize(value) == none && value.same_representation(one), "normalize with aliased result");
    check(parse("-0e+2000").normalize(value) == none && value.same_representation(Decimal{}),
          "normalize zero scale");
    check(parse("-120.00").normalize(value) == none && format(value) == "-12e+1", "normalize negative value");
    check(parse("100e+9223372036854775808").normalize(value) == none &&
          format(value) == "1e+9223372036854775810", "normalize an arbitrary-width exponent");
    auto order = std::strong_ordering::equal;
    check(parse("-900e-99999999999999999999").compare(parse("-0.00009"), order) == none && order > 0,
          "compare negative numbers with widely different exponents");
    check(parse("99e+99999999999999999999").compare(parse("1e+100000000000000000001"), order) == none && order < 0,
          "compare by magnitude without expansion");
    check(parse("-1.245").compare(parse("-1.250"), order) == none && order > 0, "compare negative digits");
    check(parse("1.245").compare(parse("1.25"), order) == none && order < 0, "compare aligned digits");
    check(parse("0e+99999999999999999999").compare(parse("1e-99999999999999999999"), order) == none && order < 0,
          "compare zero independently of exponent");
    check(equal(parse("100e+99999999999999999999"), parse("1e+100000000000000000001")),
          "compare arbitrary-width exponent representations of equal numbers");
}

void test_arithmetic() {
    auto value = parse("100000000000000000000.00");
    check(value.add(parse("0.123"), value) == none && format(value) == "100000000000000000000.123",
          "align and add a wide coefficient in place");
    check(parse("1.25").subtract(value, value) == none && format(value) == "-99999999999999999998.873",
          "align and subtract with aliased second operand");
    check(parse("-2.50").multiply(parse("4.0"), value) == none && format(value) == "-10.000",
          "multiply uses sum of exponents");
    check(parse("2e+922337203685477580899999").multiply(parse("3e-922337203685477580899998"), value) == none &&
          format(value) == "6e+1", "multiply with large canceling exponents");
    check(parse("1e-922337203685477580899999").add(Decimal{}, value) == none &&
          format(value) == "1e-922337203685477580899999", "align zero without materializing a power of ten");
    check(parse("5.25").divide(parse("2"), Integer::from_signed(-3), exact, value) == none &&
          format(value) == "2.625", "exact quotient with explicit exponent");
    check(parse("2e+99999999999999999999").divide(
              parse("5e+99999999999999999999"), Integer::from_signed(-2), exact, value) == none &&
          format(value) == "0.40", "divide with arbitrary-width exponents");
    check(parse("121").divide(parse("4"), Integer::from_signed(1), toward_zero, value) == none &&
          format(value) == "3e+1", "divide to a coarse exponent");
    check(parse("-1200e-2").rescale(Integer::from_signed(0), exact, value) == none &&
          format(value) == "-12", "exact rescaling discards only zero digits");
    check(value.rescale(Integer::from_signed(-3), exact, value) == none && format(value) == "-12.000",
          "exact rescaling appends zeros");
}

void test_rounding() {
    constexpr struct {
        DecimalRounding mode;
        const char* positive;
        const char* negative;
    } cases[] = {
        {toward_zero, "2", "-2"}, {away_from_zero, "3", "-3"}, {toward_negative, "2", "-3"},
        {toward_positive, "3", "-2"}, {half_away_from_zero, "3", "-3"}, {half_even, "2", "-2"},
    };
    Decimal value;
    for (const auto& [mode, positive, negative] : cases) {
        check(parse("2.5").rescale(Integer{}, mode, value) == none && format(value) == positive,
              "round a positive tie");
        check(parse("5").divide(parse("-2"), Integer{}, mode, value) == none && format(value) == negative,
              "round a negative tie");
    }
    check(parse("-3.5").rescale(Integer{}, half_even, value) == none && format(value) == "-4",
          "half even changes an odd truncated quotient");
    check(parse("-0.5").rescale(Integer{}, half_away_from_zero, value) == none && format(value) == "-1",
          "half away preserves the sign of a zero truncated quotient");
    check(parse("-0.49").rescale(Integer{}, half_even, value) == none && format(value) == "0",
          "half even rounds a value below a tie toward zero");
    check(parse("-0.51").rescale(Integer{}, half_even, value) == none && format(value) == "-1",
          "half even rounds a value above a tie away from zero");
    check(parse("9.99").round(2, half_even, value) == none && format(value) == "10",
          "a carry keeps the requested significant precision");
    check(parse("9.99").round(1, half_even, value) == none && format(value) == "1e+1",
          "a carry adjusts the exponent when rounding to one digit");
    check(parse("1.234").round(2, toward_zero, value) == none && format(value) == "1.2",
          "round to significant precision");
    check(parse("1.0").round(4, exact, value) == none && format(value) == "1.0",
          "significant precision preserves a fitting coefficient");
}

void test_limits() {
    auto value = parse("42");
    const auto three = parse("3");
    const auto tight_scale = DecimalLimits{{}, 8};
    check(parse("1").divide(three, Integer::from_signed(-2), exact, value) == inexact,
          "report nonterminating division at an exact requested scale");
    check(parse("1.1").rescale(Integer{}, exact, value) == inexact, "report nonzero discarded digits");
    check(parse("1").divide(Decimal{}, Integer{}, exact, value) == division_by_zero, "reject division by zero");
    check(three.round(0, exact, value) == invalid_input, "reject zero significant digits");
    check(three.rescale(Integer{}, static_cast<DecimalRounding>(-1), value) == invalid_input,
          "reject unknown rounding mode");
    check(three.rescale(Integer::from_signed(-9), exact, value, tight_scale) == resource_limit,
          "bound multiplication by powers of ten");
    check(three.rescale(Integer::from_signed(9), toward_zero, value, tight_scale) == resource_limit,
          "bound division by powers of ten");
    check(parse("1e+999999999999999999999").add(three, value) == resource_limit,
          "bound wide exponent alignment");
    check(Decimal::parse("1.2", value, {{64, 2}, 4}) == resource_limit, "bound input characters");
    check(Decimal::parse("256", value, {{8, 100}, 4}) == resource_limit, "bound coefficient bit width");
    check(parse("9e+255").multiply(parse("1e+1"), value, {{8, 100}, 4}) == resource_limit,
          "bound result exponent bit width");
    check(format(value) == "42", "failed arithmetic leaves the destination unchanged");
    std::string text = "saved";
    check(parse("123456e-2").to_string(text, {{64, 6}, 20}) == resource_limit && text == "saved",
          "bound output characters and preserve the destination");
    auto order = std::strong_ordering::equivalent;
    check(parse("1e+255").compare(three, order, {{8, 100}, 0}) == none && order > 0,
          "adjusted magnitude may use an extra exponent bit during comparison");
    check(parse("1e+255").compare(three, order, {{7, 100}, 0}) == resource_limit && order > 0,
          "failed comparisons preserve the destination");
    check(parse("1e+255").divide(parse("1e-255"), Integer::from_signed(255), toward_zero, value,
                                {{8, 100}, 0}) == resource_limit,
          "division bounds scale even when exponent arithmetic uses a wider intermediate");
}

}  // namespace

int main() {
    test_representations();
    test_equivalence();
    test_arithmetic();
    test_rounding();
    test_limits();
}
