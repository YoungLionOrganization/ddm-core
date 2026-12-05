// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/schema.hpp"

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
    constexpr auto schema = std::to_array<unsigned char>({
        'D', 'D', 'M', 0, 1, 1, 2, 0, 1, 1, 1, 1, 1, 1, 17, 0, 0,
        6, 2, 7, 1, 2, 4, 3, 2, 1, 6, 5, 0, 2,
        3, 2, 2, 0, 4, 3, 1, 0, 0,
    });
    const auto records = std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(std::span{schema})));
    constexpr std::array allowed{ValueType::unsigned_integer};
    std::array rules{SchemaFieldConstraint{.id = 4, .required = true, .allowed_types = allowed},
                     SchemaFieldConstraint{.id = 6, .required = true, .nullable = true, .maximum_bytes = 0}};
    const auto missing = validate_schema_record(records, 0, rules);
    if (!missing || missing->code != DocumentErrorCode::constraint_violation || missing->field_id != 4 ||
        validate_schema_record(records, 1, rules)) {
        return EXIT_FAILURE;
    }
    rules[0].required = false;
    rules[1].nullable = false;
    rules[0].minimum_value = std::get<FieldValue>(encode_integer(Integer::from_signed(-1)));
    if (validate_schema_record(records, 0, rules) ||
        validate_schema_record(records, 1, rules)->field_id != 6) {
        return EXIT_FAILURE;
    }
    rules[1].nullable = true;
    rules[0].minimum_value = std::get<FieldValue>(encode_integer(Integer::from_unsigned(1)));
    const auto below_minimum = validate_schema_record(records, 1, rules);
    if (!below_minimum || below_minimum->code != DocumentErrorCode::constraint_violation ||
        below_minimum->field_id != 4) {
        return EXIT_FAILURE;
    }
    const std::array target{
        SchemaFieldInput{6, ValueType::string, 0, false, true},
        SchemaFieldInput{4, ValueType::unsigned_integer, 3, true},
        SchemaFieldInput{9, ValueType::boolean, 1, true},
    };
    const auto upgraded = std::get<std::vector<B>>(migrate_schema_records(
        records, {7, 2}, target, SchemaLayout::presence, {1, 1, 1, 1, 1}));
    const auto migrated = std::get<DocumentReader>(DocumentReader::open_memory(upgraded));
    const auto missing_value = std::get<std::optional<FieldValue>>(migrated.record_field(0, 4));
    const auto empty = std::get<std::optional<FieldValue>>(migrated.record_field(0, 6));
    const auto nullable = std::get<std::optional<FieldValue>>(migrated.record_field(1, 6));
    const auto grown = std::get<std::optional<FieldValue>>(migrated.record_field(1, 4));
    if (migrated.schema_info()->revision != 2 || missing_value || !empty ||
        empty->type != ValueType::string || !empty->bytes.empty() || !nullable ||
        nullable->type != ValueType::null || !grown || grown->bytes != std::vector<B>(3)) {
        return EXIT_FAILURE;
    }
    const auto dropped = migrate_schema_records(
        records, {7, 2}, std::span{target}.first(1), SchemaLayout::presence, {1, 1, 1, 1, 1});
    if (std::get<DocumentError>(dropped).code != DocumentErrorCode::constraint_violation) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
