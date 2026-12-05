// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/numeric.hpp"

#include <array>
#include <cstdlib>

int main() {
    using namespace ddm;
    using B = std::byte;
    constexpr auto header = std::to_array<unsigned char>({
        'D', 'D', 'M', 0, 1, 1, 1, 0, 1, 1, 2, 1, 1, 0, 18, 0, 0, 0, 0, 0,
    });
    const auto context = std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(std::span{header})));
    Decimal decimal;
    if (Decimal::parse("18446744073709551616.00", decimal) != DecimalError::none) {
        return EXIT_FAILURE;
    }
    const auto encoded_decimal = std::get<FieldValue>(encode_decimal(decimal, 2));
    const auto int_payload = FieldValue{ValueType::unsigned_integer,
        {B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{1}, B{0}}};
    const auto integer = std::get<Integer>(decode_integer(int_payload));
    if (integer.bit_width() != 65 ||
        std::get<FieldValue>(encode_integer(integer)).bytes.size() != 9 ||
        !std::get<Decimal>(decode_decimal(context, encoded_decimal)).same_representation(decimal) ||
        std::get<std::strong_ordering>(compare_numeric(context, encoded_decimal, int_payload)) != 0) {
        return EXIT_FAILURE;
    }
    const auto negative = FieldValue{ValueType::integer, {B{0xff}, B{0xff}}};
    if (std::get<std::strong_ordering>(compare_numeric(context, negative, int_payload)) >= 0 ||
        std::get<DocumentError>(decode_integer(int_payload, {64, 1024})).code != DocumentErrorCode::resource_limit ||
        std::get<DocumentError>(encode_decimal(decimal, 0)).code != DocumentErrorCode::invalid_width ||
        std::get<DocumentError>(decode_decimal(context, {ValueType::decimal, {B{1}}})).code !=
            DocumentErrorCode::truncated_input) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
