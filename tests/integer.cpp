// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/integer.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>

namespace {

using B = std::byte;
using ddm::Integer;
using ddm::IntegerBase;
using ddm::IntegerError;
using ddm::IntegerKind;
using ddm::IntegerLimits;
using ddm::IntegerOperation;
using enum IntegerBase;
using enum IntegerError;
using enum IntegerKind;
using enum IntegerOperation;

void check(bool passed, const char* message) {
    if (!passed) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

Integer parse(std::string_view value, IntegerBase base = decimal, IntegerKind kind = signed_integer) {
    Integer result;
    check(Integer::parse(value, base, kind, result) == none, "parse integer");
    return result;
}

std::string format(const Integer& value, IntegerBase base = decimal) {
    std::string result;
    check(value.to_string(base, result) == none, "format integer");
    return result;
}

Integer apply(const Integer& left, const Integer& right, IntegerOperation operation) {
    Integer result;
    check(left.apply(operation, right, result) == none, "apply integer operation");
    return result;
}

void test_encodings() {
    struct Sample {
        std::int64_t value;
        std::vector<B> bytes;
    };
    const Sample samples[] = {
        {0, {B{0}}},
        {127, {B{0x7f}}},
        {128, {B{0x80}, B{0}}},
        {255, {B{0xff}, B{0}}},
        {-1, {B{0xff}}},
        {-128, {B{0x80}}},
        {-129, {B{0x7f}, B{0xff}}},
        {-256, {B{0}, B{0xff}}},
        {std::numeric_limits<std::int64_t>::min(), {B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0x80}}},
    };
    for (const auto& [native, bytes] : samples) {
        const auto value = Integer::from_signed(native);
        std::vector<B> encoded;
        check(value.to_bytes(encoded) == none && encoded == bytes, "minimal signed bytes");
        encoded.push_back(native < 0 ? B{0xff} : B{0});
        Integer decoded;
        check(Integer::from_bytes(encoded, signed_integer, decoded) == none && decoded == value,
              "accept redundant sign bytes");
        std::int64_t converted = 0;
        check(decoded.to_signed(converted) == none && converted == native, "checked signed native conversion");
    }
    check(parse("-0") == Integer{} && !parse("-0").negative(), "normalize negative zero");
    check(parse("+0x00fF", hexadecimal) == Integer::from_signed(255), "parse hexadecimal prefix and case");
    check(format(parse("-0b0101", binary), binary) == "-101", "format negative binary");
    check(format(parse("-9000100000100000000000")) == "-9000100000100000000000",
          "format decimal chunks with internal zeroes");
    check(format(parse("18446744073709551615")) == "18446744073709551615", "format maximum inline magnitude");

    const auto uint_max = Integer::from_unsigned(std::numeric_limits<std::uint64_t>::max());
    std::uint64_t converted = 0;
    check(uint_max.to_unsigned(converted) == none && converted == std::numeric_limits<std::uint64_t>::max(),
          "checked unsigned native conversion");
    Integer signed_result;
    check(uint_max.convert(signed_integer, signed_result) == none && signed_result == uint_max &&
              signed_result.kind() == signed_integer, "convert UINT to INT");
    Integer unsigned_result;
    check(signed_result.convert(unsigned_integer, unsigned_result) == none && unsigned_result == uint_max &&
              unsigned_result.kind() == unsigned_integer, "convert positive INT to UINT");
}

void test_arithmetic() {
    Integer result;
    const auto one = Integer::from_unsigned(1);
    const auto small_width_limit = Integer::from_unsigned(std::numeric_limits<std::uint64_t>::max());
    check(format(apply(small_width_limit, one, add)) == "18446744073709551616", "addition promotes native storage");
    check(apply(apply(small_width_limit, one, add), one, subtract) == small_width_limit,
          "subtraction restores native storage");
    check(format(apply(parse("18446744073709551616"), parse("18446744073709551616"), multiply)) ==
              "340282366920938463463374607431768211456", "multiply wide magnitudes");

    for (const auto left : {-17, 17}) {
        for (const auto right : {-3, 3}) {
            const auto lhs = Integer::from_signed(left);
            const auto rhs = Integer::from_signed(right);
            check(apply(lhs, rhs, divide) == Integer::from_signed(left / right), "divide signs");
            check(apply(lhs, rhs, modulo) == Integer::from_signed(left % right), "remainder signs");
            check(apply(lhs, rhs, subtract) == Integer::from_signed(left - right), "subtract signs");
            check(apply(lhs, rhs, add) == Integer::from_signed(left + right), "add signs");
        }
    }
    const auto negative = Integer::from_signed(-3);
    check(negative.power(Integer::from_signed(5), result) == none &&
              result == Integer::from_signed(-243), "odd exponent preserves negative sign");
    check(negative.power(Integer::from_signed(6), result) == none &&
              result == Integer::from_signed(729), "even exponent produces positive sign");
    check(Integer{}.power(Integer{}, result) == none && result == Integer::from_signed(1), "zero power");
    check(negative.negate(result) == none && result == Integer::from_signed(3), "negate");
    check(negative.abs(result) == none && result == Integer::from_signed(3), "absolute value");
    check(negative < Integer::from_signed(-2) && Integer::from_signed(-2) > negative,
          "negative comparison reverses magnitude order");
    check(Integer::from_signed(-1) < Integer::from_unsigned(0) && one == Integer::from_signed(1),
          "compare UINT and INT numerically");
    check(negative.shift_right(1, result) == none && result == Integer::from_signed(-2),
          "negative right shift rounds toward minus infinity");
    check(negative.shift_right(1000, result) == none && result == Integer::from_signed(-1),
          "negative right shift sign extends");
    const auto rounding = parse("-0x1ffffffffffffffff", hexadecimal);
    check(rounding.shift_right(1, result) == none && format(result, hexadecimal) == "-10000000000000000",
          "negative right shift grows a limb on rounding");
    check(one.shift_left(129, result) == none && result.bit_width() == 130, "wide shift in");
    check(result.shift_right(129, result) == none && result == one, "wide shift out with aliased output");

    const auto a = Integer::from_signed(-7);
    const auto b = Integer::from_signed(12);
    check(apply(a, b, bitwise_and) == Integer::from_signed(8), "signed bitwise and");
    check(apply(a, b, bitwise_or) == Integer::from_signed(-3), "signed bitwise or");
    check(apply(a, b, bitwise_xor) == Integer::from_signed(-11), "signed bitwise xor");
    check(a.bitwise_not(result) == none && result == Integer::from_signed(6), "signed bitwise not");
    check(parse("18446744073709551615").bitwise_not(result) == none &&
              format(result) == "-18446744073709551616", "signed complement promotes native storage");
    check(one.bitwise_not(result, 9) == none && result == Integer::from_unsigned(510),
          "unsigned bitwise not with a declared width");
}

void test_wide_values() {
    for (const auto width : std::array<std::size_t, 8>{3, 5, 7, 9, 17, 33, 100, 1000}) {
        std::vector<B> bytes(width);
        for (std::size_t i = 0; i < width; ++i) {
            bytes[i] = static_cast<B>((i * 31 + 17) % 256);
        }
        bytes.back() = B{0x81};
        for (const auto kind : {signed_integer, unsigned_integer}) {
            Integer value;
            check(Integer::from_bytes(bytes, kind, value) == none, "decode wide payload");
            std::vector<B> encoded;
            check(value.to_bytes(encoded) == none && encoded == bytes, "recap wide canonical payload");
            for (const auto base : {binary, decimal, hexadecimal}) {
                check(parse(format(value, base), base, kind) == value, "round-trip wide textual representation");
            }
            const auto divisor = parse("65537", decimal, kind);
            const auto quotient = apply(value, divisor, divide);
            const auto remainder = apply(value, divisor, modulo);
            check(apply(apply(quotient, divisor, multiply), remainder, add) == value, "wide division identity");
            check(value.negative() == remainder.negative() || remainder.bit_width() == 0,
                  "wide remainder follows dividend sign");
            const auto square = apply(value, value, multiply);
            check(apply(square, value, divide) == value && apply(square, value, modulo).bit_width() == 0,
                  "divide square by wide operand");
            const auto exponent = Integer::from_unsigned(2);
            Integer powered;
            check(value.power(exponent, powered) == none && powered == square, "wide integer power");
            Integer shifted;
            check(value.shift_left(37, shifted) == none && shifted.shift_right(37, shifted) == none &&
                      shifted == value, "wide shifts round-trip");
            Integer moved(std::move(value));
            check(moved == shifted && value.bit_width() == 0 && !value.negative(), "move wide integer");
        }
    }
}

void test_failures() {
    auto output = Integer::from_signed(42);
    const auto uint_one = Integer::from_unsigned(1);
    const auto uint_zero = Integer::from_unsigned(0);
    const auto signed_one = Integer::from_signed(1);
    const auto minus_one = Integer::from_signed(-1);

    check(uint_zero.apply(subtract, uint_one, output) == negative_unsigned, "unsigned subtraction underflow");
    check(uint_one.negate(output) == negative_unsigned, "unsigned negation underflow");
    check(minus_one.convert(unsigned_integer, output) == negative_unsigned, "negative INT to UINT rejected");
    check(uint_one.apply(add, signed_one, output) == type_mismatch, "mixed arithmetic kinds rejected");
    check(uint_one.apply(divide, uint_zero, output) == division_by_zero, "division by zero rejected");
    check(uint_one.apply(modulo, uint_zero, output) == division_by_zero, "modulo by zero rejected");
    check(signed_one.power(minus_one, output) == negative_exponent, "negative exponent rejected");
    check(uint_one.shift_left(-1, output) == negative_shift, "negative left shift rejected");
    check(uint_one.shift_right(-1, output) == negative_shift, "negative right shift rejected");
    check(uint_one.shift_left(std::numeric_limits<std::int64_t>::max(), output) == resource_limit,
          "huge left shift rejected");
    check(Integer::parse("256", decimal, unsigned_integer, output, {8, 100}) == resource_limit,
          "parse magnitude limit");
    check(Integer::parse("z", hexadecimal, unsigned_integer, output) == invalid_input, "invalid digit");
    check(Integer::parse("-2", decimal, unsigned_integer, output) == negative_unsigned, "unsigned parse underflow");
    check(Integer::from_bytes({}, unsigned_integer, output) == invalid_input, "empty payload rejected");
    check(uint_one.bitwise_not(output) == invalid_input, "unsigned complement requires width");
    check(uint_one.apply(multiply, uint_one, output, {16, 0}) == resource_limit, "multiplication work limit");
    check(output == Integer::from_signed(42), "failed operations preserve integer output");

    std::int64_t signed_output = 42;
    std::uint64_t unsigned_output = 42;
    const auto wide = parse("18446744073709551616");
    check(wide.to_signed(signed_output) == native_overflow && signed_output == 42, "signed narrowing rejected");
    check(wide.to_unsigned(unsigned_output) == native_overflow && unsigned_output == 42, "unsigned narrowing rejected");
    check(minus_one.to_unsigned(unsigned_output) == negative_unsigned && unsigned_output == 42, "negative narrowing rejected");
    std::vector<B> encoded{B{0x42}};
    std::string text = "42";
    const auto negative_wide = parse("-18446744073709551616");
    check(negative_wide.apply(add, wide, output, {65, 3}) == resource_limit &&
          output == Integer::from_signed(42), "charge the opposite-sign limb comparison");
    const auto negative_boundary = Integer::from_signed(-128);
    check(negative_boundary.to_bytes(encoded, {8, 1}) == resource_limit &&
          encoded == std::vector<B>{B{0x42}}, "charge the two's complement sign scan");
    check(wide.to_bytes(encoded, {32, 100}) == resource_limit && encoded == std::vector<B>{B{0x42}},
          "failed bytes preserve output");
    check(wide.to_string(decimal, text, {65, 1}) == resource_limit && text == "42",
          "failed formatting preserves output");
}

}  // namespace

int main() {
    test_encodings();
    test_arithmetic();
    test_wide_values();
    test_failures();
}
