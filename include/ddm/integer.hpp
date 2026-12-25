// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/context.hpp"

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ddm {

enum class IntegerKind { signed_integer, unsigned_integer };
enum class IntegerBase { binary = 2, decimal = 10, hexadecimal = 16 };

enum class IntegerError {
    none,
    invalid_input,
    type_mismatch,
    negative_unsigned,
    division_by_zero,
    negative_exponent,
    negative_shift,
    native_overflow,
    resource_limit,
    cancelled,
};

enum class IntegerOperation {
    add,
    subtract,
    multiply,
    divide,
    modulo,
    bitwise_and,
    bitwise_or,
    bitwise_xor,
};

struct IntegerLimits {
    // Bit width measures the magnitude. Work bounds input scanning and the
    // limb and digit operations performed by a single call.
    std::size_t max_bits = 65'536;
    std::size_t max_work = 64 * 1024 * 1024;
    std::shared_ptr<OperationContext> context{};
};

// Stores an INT or UINT independently of its physical DDM payload width.
// Errors leave the destination unchanged. Allocation failures are reported
// by the standard allocator.
class Integer {
public:
    explicit Integer(IntegerKind kind = IntegerKind::signed_integer) noexcept : kind_(kind) {}
    Integer(const Integer&) = default;
    Integer& operator=(const Integer&) = default;
    Integer(Integer&& other) noexcept;
    Integer& operator=(Integer&& other) noexcept;

    [[nodiscard]] static Integer from_signed(std::int64_t value) noexcept;
    [[nodiscard]] static Integer from_unsigned(std::uint64_t value) noexcept;

    // Uses magnitude digits with an optional sign and optional 0x or 0b
    // prefix appropriate to the selected base. Formatting omits prefixes.
    [[nodiscard]] static IntegerError parse(
        std::string_view text, IntegerBase base, IntegerKind kind, Integer& result,
        IntegerLimits limits = {});
    [[nodiscard]] IntegerError to_string(
        IntegerBase base, std::string& result, IntegerLimits limits = {}) const;

    // Decoding accepts fixed-width padding. Encoding emits one byte for zero
    // and uses minimal little-endian two's complement (INT) or magnitude (UINT).
    [[nodiscard]] static IntegerError from_bytes(
        std::span<const std::byte> bytes, IntegerKind kind, Integer& result,
        IntegerLimits limits = {});
    [[nodiscard]] IntegerError to_bytes(
        std::vector<std::byte>& result, IntegerLimits limits = {}) const;

    [[nodiscard]] IntegerError to_signed(std::int64_t& result) const noexcept;
    [[nodiscard]] IntegerError to_unsigned(std::uint64_t& result) const noexcept;
    [[nodiscard]] IntegerError convert(IntegerKind kind, Integer& result) const;

    [[nodiscard]] IntegerKind kind() const noexcept { return kind_; }
    [[nodiscard]] bool negative() const noexcept { return negative_; }
    [[nodiscard]] std::size_t bit_width() const noexcept;
    // Ordering and equality compare numeric values across both kinds.
    [[nodiscard]] std::strong_ordering operator<=>(const Integer& other) const noexcept;
    [[nodiscard]] bool operator==(const Integer& other) const noexcept;

    // Binary operands must have the same kind. Division truncates toward zero
    // and the remainder carries the dividend's sign.
    [[nodiscard]] IntegerError apply(
        IntegerOperation operation, const Integer& other, Integer& result,
        IntegerLimits limits = {}) const;
    // Accepts an exponent of either kind and defines zero to the zeroth power as one.
    [[nodiscard]] IntegerError power(
        const Integer& exponent, Integer& result, IntegerLimits limits = {}) const;
    [[nodiscard]] IntegerError negate(Integer& result, IntegerLimits limits = {}) const;
    [[nodiscard]] IntegerError abs(Integer& result, IntegerLimits limits = {}) const;
    [[nodiscard]] IntegerError shift_left(
        std::int64_t count, Integer& result, IntegerLimits limits = {}) const;
    // A right shift of a negative INT rounds toward minus infinity.
    [[nodiscard]] IntegerError shift_right(
        std::int64_t count, Integer& result, IntegerLimits limits = {}) const;

    // INT bitwise operations use infinite two's complement with unsigned_width
    // left at zero. UINT complement requires an explicit width that fits the
    // operand.
    [[nodiscard]] IntegerError bitwise_not(
        Integer& result, std::size_t unsigned_width = 0, IntegerLimits limits = {}) const;

private:
    friend struct IntegerMath;
    IntegerKind kind_;
    bool negative_ = false;
    std::array<std::uint32_t, 2> small_{};
    std::vector<std::uint32_t> large_;
};

}  // namespace ddm
