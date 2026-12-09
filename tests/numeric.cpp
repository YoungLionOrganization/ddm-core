// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/schema.hpp"
#include "ddm/semantic_delta.hpp"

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
    // The nested decimal retains its sign extension and scale when both
    // the tuple framing and the component lengths grow.
    constexpr auto old_tuple = std::to_array<B>(
        {B{1}, B{7}, B{6}, B{2}, B{0x2a}, B{0}, B{2}, B{0xff}, B{0xff}});
    constexpr auto wide_tuple = std::to_array<B>(
        {B{1}, B{0}, B{7}, B{0}, B{8}, B{0}, B{2}, B{0}, B{0x2a}, B{0}, B{2}, B{0}, B{0xff}, B{0xff}});
    const std::array old_desc{SchemaFieldInput{5, ValueType::tuple, 0, true, false,
        RecordValueInput{ValueType::tuple, old_tuple}}};
    const std::array new_desc{SchemaFieldInput{5, ValueType::tuple, 0, true, false,
        RecordValueInput{ValueType::tuple, wide_tuple}}};
    const std::array<std::optional<RecordValueInput>, 1> absent{};
    const std::array present{std::optional{RecordValueInput{ValueType::tuple, old_tuple}}};
    const std::array tuple_rows{RecordInput{absent}, RecordInput{present}};
    const auto old_schema = std::get<std::vector<B>>(encode_schema_records(
        {45, 1}, old_desc, tuple_rows, SchemaLayout::presence, {1, 1, 1, 1, 1}));
    const auto old_reader = std::get<DocumentReader>(DocumentReader::open_memory(old_schema));
    const auto wide_schema = migrate_schema_records(
        old_reader, {45, 2}, new_desc, SchemaLayout::presence, {2, 2, 2, 2, 2});
    const auto* wide_bytes = std::get_if<std::vector<B>>(&wide_schema);
    if (!wide_bytes) {
        return EXIT_FAILURE;
    }
    const auto wide_reader = std::get<DocumentReader>(DocumentReader::open_memory(*wide_bytes));
    const auto raw = std::get<std::optional<FieldValue>>(wide_reader.record_field(1, 5));
    const auto resolved = std::get<std::optional<FieldValue>>(wide_reader.resolved_record_field(0, 5));
    if (wide_reader.validate_all() || !raw || !resolved ||
        std::get<std::optional<FieldValue>>(wide_reader.record_field(0, 5)) ||
        !std::ranges::equal(raw->bytes, wide_tuple) || !std::ranges::equal(resolved->bytes, wide_tuple)) {
        return EXIT_FAILURE;
    }
    const auto incompatible = migrate_schema_records(
        old_reader, {45, 2}, old_desc, SchemaLayout::presence, {2, 2, 2, 2, 2});
    if (std::get<DocumentError>(incompatible).code != DocumentErrorCode::constraint_violation) {
        return EXIT_FAILURE;
    }
    const std::array schema_extra{FeatureEnvelope{610, false, {B{0x42}, B{0x99}}}};
    const auto featured_schema = std::get<std::vector<B>>(encode_schema_records(
        {46, 1}, old_desc, tuple_rows, SchemaLayout::presence, {1, 1, 1, 1, 1}, 64 * 1024, schema_extra));
    const auto featured_reader = std::get<DocumentReader>(DocumentReader::open_memory(featured_schema));
    const auto preserved_migration = migrate_schema_records(
        featured_reader, {46, 2}, old_desc, SchemaLayout::presence, {1, 1, 1, 1, 1});
    if (std::holds_alternative<DocumentError>(preserved_migration)) {
        return EXIT_FAILURE;
    }
    const auto preserved_reader = std::get<DocumentReader>(
        DocumentReader::open_memory(std::get<std::vector<B>>(preserved_migration)));
    if (preserved_reader.validate_all() || preserved_reader.features().size() != 1 ||
        preserved_reader.features()[0].id != 610) {
        return EXIT_FAILURE;
    }
    const auto widened_with_features = migrate_schema_records(
        featured_reader, {46, 2}, new_desc, SchemaLayout::presence, {2, 2, 2, 2, 2});
    if (std::get<DocumentError>(widened_with_features).code != DocumentErrorCode::unsupported_feature) {
        return EXIT_FAILURE;
    }
    constexpr std::array age{B{20}};
    constexpr std::array padded_age{B{20}, B{0}};
    constexpr std::array increment{B{2}};
    constexpr std::array label{B{'a'}};
    const std::array base_fields{
        StandardField{1, "age", ValueType::unsigned_integer, age},
        StandardField{2, "label", ValueType::string, label},
    };
    const auto base = std::get<std::vector<B>>(encode_standard_fields(base_fields));
    const std::array changes{
        FieldDelta{1, FieldDeltaKind::add, increment, FieldExpectation::equal, padded_age},
        FieldDelta{2, FieldDeltaKind::set, {}, FieldExpectation::equal, label},
    };
    const auto changed = std::get<std::vector<B>>(apply_field_delta(base, changes));
    const auto updated = std::get<DocumentReader>(DocumentReader::open_memory(changed));
    const auto age_after = std::get<std::optional<FieldValue>>(updated.field(1));
    const auto label_after = std::get<std::optional<FieldValue>>(updated.field(2));
    if (!age_after || age_after->bytes != std::vector{B{22}} || !label_after ||
        label_after->type != ValueType::string || !label_after->bytes.empty()) {
        return EXIT_FAILURE;
    }
    const auto conflict = apply_field_delta(changed, changes);
    if (std::get<DocumentError>(conflict).code != DocumentErrorCode::constraint_violation) {
        return EXIT_FAILURE;
    }
    const std::array unknown_guard{
        FieldDelta{2, FieldDeltaKind::remove, {}, static_cast<FieldExpectation>(99)},
    };
    const auto rejected = apply_field_delta(changed, unknown_guard);
    if (std::get<DocumentError>(rejected).code != DocumentErrorCode::unsupported_feature) {
        return EXIT_FAILURE;
    }
    const std::array removal{FieldDelta{2, FieldDeltaKind::remove, {}, FieldExpectation::equal, {}}};
    const auto removed = std::get<std::vector<B>>(apply_field_delta(changed, removal));
    const auto final = std::get<DocumentReader>(DocumentReader::open_memory(removed));
    if (std::get<std::optional<FieldValue>>(final.field(2)) || !final.field_definition(2)) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
