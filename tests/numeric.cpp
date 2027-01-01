// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/schema.hpp"
#include "ddm/semantic_delta.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>

namespace {
bool check_relations() {
    using namespace ddm;
    using enum SchemaRelation;
    constexpr std::array one{std::byte{1}};
    constexpr std::array negative{std::byte{0xff}};
    Decimal decimal;
    if (Decimal::parse("1.00", decimal) != DecimalError::none) {
        return false;
    }
    const auto exact = std::get<FieldValue>(encode_decimal(decimal, 1));
    const std::array fields{
        SchemaFieldInput{4, ValueType::unsigned_integer, 1, true, false,
                         RecordValueInput{ValueType::unsigned_integer, one}},
        SchemaFieldInput{6, ValueType::integer, 1, false, true},
        SchemaFieldInput{8, ValueType::decimal, 0}};
    const std::array<std::optional<RecordValueInput>, 3> first{
        std::nullopt, RecordValueInput{ValueType::integer, negative},
        RecordValueInput{ValueType::decimal, exact.bytes}};
    auto second = first;
    second[1] = RecordValueInput{ValueType::null, {}};
    const std::array rows{RecordInput{first}, RecordInput{second}};
    const auto bytes = std::get<std::vector<std::byte>>(encode_schema_records(
        {7, 1}, fields, rows, SchemaLayout::presence, {1, 1, 1, 1, 1}));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    if (validate_schema_relation(reader, 0, {6, less, 8}) ||
        validate_schema_relation(reader, 0, {6, less, 4}, true) ||
        validate_schema_relation(reader, 0, {4, equal, 8}, true) ||
        validate_schema_relation(reader, 0, {8, less_equal, 4}, true) ||
        validate_schema_relation(reader, 1, {8, requires_present, 6}) ||
        validate_schema_relation(reader, 1, {6, requires_present, 4}, true)) {
        return false;
    }
    const auto violation = validate_schema_relation(reader, 1, {6, requires_present, 4});
    if (!violation || violation->code != DocumentErrorCode::constraint_violation ||
        violation->path.field_id != 4 || violation->path.logical_index != 1 ||
        !violation->path.schema || violation->path.schema->id != 7) {
        return false;
    }
    DecimalLimits limited;
    limited.integer.context = OperationContext::create({.max_work = 0});
    const auto exhausted = validate_schema_relation(reader, 0, {6, less, 8}, false, limited);
    limited.integer.context->cancel();
    const auto cancelled = validate_schema_relation(reader, 0, {6, less, 8}, false, limited);
    return exhausted && exhausted->code == DocumentErrorCode::resource_limit &&
        cancelled && cancelled->code == DocumentErrorCode::cancelled &&
        validate_schema_relation(reader, 0, {4, equal, 8})->field_id == 4 &&
        validate_schema_relation(reader, 1, {6, less, 8}, true)->field_id == 6 &&
        validate_schema_relation(reader, 0, {4, less, 8}, true)->field_id == 8 &&
        validate_schema_relation(reader, 0, {4, requires_present, 99})->code == DocumentErrorCode::invalid_structure &&
        validate_schema_relation(reader, 2, {6, less, 8})->code == DocumentErrorCode::invalid_structure;
}

bool check_floats() {
    using namespace ddm;
    using enum FloatClass;
    struct Example {
        FloatValue value;
        FloatClass category;
        bool negative;
        std::uint64_t canonical;
    };
    constexpr auto single = FloatValue::from_binary32_bits;
    constexpr auto wide = FloatValue::from_binary64_bits;
    constexpr auto cases = std::to_array<Example>({
        {single(0), zero, false, 0},
        {single(0x80000000), zero, true, 0},
        {single(1), subnormal, false, 0x36a0000000000000ULL},
        {single(0x807fffff), subnormal, true, 0xb80fffffc0000000ULL},
        {single(0x00800000), normal, false, 0x3810000000000000ULL},
        {single(0x7f7fffff), normal, false, 0x47efffffe0000000ULL},
        {single(0xff800000), infinity, true, 0xfff0000000000000ULL},
        {single(0x7f800001), signaling_nan, false, 0x7ff8000000000000ULL},
        {single(0xffc12345), quiet_nan, true, 0x7ff8000000000000ULL},
        {wide(0x8000000000000000ULL), zero, true, 0},
        {wide(1), subnormal, false, 1},
        {wide(0x8010000000000000ULL), normal, true, 0x8010000000000000ULL},
        {wide(0x7ff0000000000000ULL), infinity, false, 0x7ff0000000000000ULL},
        {wide(0x7ff0000000000001ULL), signaling_nan, false, 0x7ff8000000000000ULL},
        {wide(0xfff8123456789abcULL), quiet_nan, true, 0x7ff8000000000000ULL},
    });
    for (const auto& [value, category, negative, canonical] : cases) {
        const auto field = std::get<FieldValue>(encode_float(value));
        if (field.type != ValueType::floating || field.bytes.size() != value.width()) {
            return false;
        }
        for (std::size_t i = 0; i < field.bytes.size(); ++i) {
            if (field.bytes[i] != static_cast<std::byte>((value.bits() >> (8 * i)) & 0xff)) {
                return false;
            }
        }
        const auto result = std::get<FloatValue>(decode_float(field));
        if (result.bits() != value.bits() || result.width() != value.width() ||
            result.classify() != category || result.negative() != negative ||
            result.canonical_bits() != canonical) {
            return false;
        }
    }
    for (std::size_t width = 0; width <= 9; ++width) {
        if (width == 4 || width == 8) {
            continue;
        }
        const auto error = decode_float({ValueType::floating, std::vector<std::byte>(width)});
        if (std::get<DocumentError>(error).code != DocumentErrorCode::invalid_structure) {
            return false;
        }
    }
    return std::get<DocumentError>(decode_float({ValueType::bytes, {}})).code ==
           DocumentErrorCode::unsupported_feature;
}

bool check_indexed_migration() {
    using namespace ddm;
    constexpr std::array payload{std::byte{65}};
    const std::array cell{std::optional{RecordValueInput{ValueType::string, payload}}};
    const std::array fields{SchemaFieldInput{1, ValueType::string, 0}};
    const std::vector<RecordInput> rows(256, RecordInput{cell});
    constexpr MetadataWidths widths{1, 1, 2, 1, 2};
    constexpr auto layout = SchemaLayout::inline_fields;
    const auto encoded = std::get<std::vector<std::byte>>(encode_schema_records({4, 1}, fields, rows, layout, widths));
    const auto plain = std::get<DocumentReader>(DocumentReader::open_memory(encoded));
    const auto context = OperationContext::create();
    const auto fast = std::get<DocumentReader>(DocumentReader::open_memory(
        encoded, {.context = context, .list_checkpoint_interval = 4}));
    const auto before = context->usage().work;
    const auto end = std::get<std::uint64_t>(fast.record_boundary(255));
    if (context->usage().work - before != 3 || end != std::get<std::uint64_t>(plain.record_boundary(255))) {
        return false;
    }
    constexpr auto budget = 48 * 1024;
    const auto fallback = migrate_schema_records(plain, {4, 2}, fields, layout, widths, budget);
    const auto migrated = migrate_schema_records(fast, {4, 2}, fields, layout, widths, budget);
    const auto expected = encode_schema_records({4, 2}, fields, rows, layout, widths);
    return std::get<DocumentError>(fallback).code == DocumentErrorCode::resource_limit &&
           std::get<std::vector<std::byte>>(migrated) == std::get<std::vector<std::byte>>(expected);
}

bool check_schema_splice() {
    using namespace ddm;
    using B = std::byte;
    using Bytes = std::vector<B>;
    constexpr std::array a{B{0x41}};
    constexpr std::array b{B{0x42}, B{0x43}};
    for (auto layout : {SchemaLayout::inline_fields, SchemaLayout::presence_without_defaults,
                        SchemaLayout::presence, SchemaLayout::offset_tail, SchemaLayout::capacity,
                        SchemaLayout::hybrid_capacity}) {
        const bool capacity = layout == SchemaLayout::capacity || layout == SchemaLayout::hybrid_capacity;
        const std::array fields{SchemaFieldInput{1, ValueType::string, capacity ? 1u : 0u,
                                                 false, false, {}, capacity}};
        const std::array first{std::optional{RecordValueInput{ValueType::string, a}}};
        const std::array second{std::optional{RecordValueInput{ValueType::string, b}}};
        const RecordInput x{first}, y{second};
        const auto encode = [&](std::initializer_list<RecordInput> rows) {
            return std::get<Bytes>(encode_schema_records({4, 1}, fields, {rows.begin(), rows.size()},
                                                         layout, {1, 1, 2, 1, 2}));
        };
        const auto varying = encode({x, y, x, y, y, x});
        const auto plain = std::get<DocumentReader>(DocumentReader::open_memory(varying));
        std::uint64_t visited = 0;
        bool match = true;
        if (plain.visit_records([&](auto index, auto extents) {
                const auto expected = std::get<std::vector<RecordFieldExtent>>(plain.record_extents(index));
                match = match && index == visited++ && extents.size() == 1 && expected.size() == 1 &&
                        extents[0].offset == expected[0].offset && extents[0].length == expected[0].length &&
                        extents[0].storage == RecordStorage::payload;
                return match;
            }) || !match || visited != 6) {
            return false;
        }
        auto corrupt = varying;
        const auto last = std::get<std::vector<RecordFieldExtent>>(plain.record_extents(5));
        corrupt.at(static_cast<std::size_t>(last.at(0).offset)) = B{0xff};
        const auto late = std::get<DocumentReader>(DocumentReader::open_memory(corrupt));
        const auto failure = late.visit_records([](auto, auto) { return true; });
        if (!failure || failure->code != DocumentErrorCode::invalid_utf8 || failure->path.logical_index != 5 ||
            late.visit_records([](auto index, auto) { return index < 4; })) {
            return false;
        }
        for (std::uint64_t interval : {1u, 2u, 4u, 9u}) {
            const auto indexed = std::get<DocumentReader>(DocumentReader::open_memory(
                varying, {.list_checkpoint_interval = interval}));
            if (plain.record_scan_bound() != 6 || indexed.record_scan_bound() != std::min<std::uint64_t>(interval, 6) ||
                indexed.validate_all()) {
                return false;
            }
            for (auto i : {6u, 2u, 0u, 5u, 1u, 3u, 4u}) {
                const auto start = std::get<std::uint64_t>(plain.record_boundary(i));
                if (std::get<std::uint64_t>(indexed.record_boundary(i)) != start) {
                    return false;
                }
                if (i == 6) {
                    continue;
                }
                const auto left = std::get<std::vector<RecordFieldExtent>>(plain.record_extents(i));
                const auto right = std::get<std::vector<RecordFieldExtent>>(indexed.record_extents(i));
                if (left.size() != 1 || right.size() != 1 || left.front().offset != right.front().offset ||
                    left.front().length != right.front().length ||
                    std::get<std::optional<FieldValue>>(plain.record_field(i, 1))->bytes !=
                    std::get<std::optional<FieldValue>>(indexed.record_field(i, 1))->bytes) {
                    return false;
                }
            }
        }
        const auto broken = DocumentReader::open_memory(
            std::span{varying}.first(varying.size() - 1), {.list_checkpoint_interval = 4});
        if (std::get<DocumentError>(broken).code != DocumentErrorCode::truncated_input) {
            return false;
        }
        const auto source = encode({x, x});
        const auto patch = encode({y});
        const auto snapshot = std::get<DocumentReader>(DocumentReader::open_memory(source));
        const auto row = std::get<std::vector<RecordFieldExtent>>(snapshot.record_extents(1));
        if (row.size() != 1 || row[0].storage != RecordStorage::payload ||
            row[0].length != 1 || source.at(row[0].offset) != a[0] ||
            std::get<DocumentError>(snapshot.record_extents(2)).code != DocumentErrorCode::constraint_violation) {
            return false;
        }
        if (std::get<Bytes>(splice_schema_records(source, 1, 0, patch)) != encode({x, y, x}) ||
            std::get<Bytes>(splice_schema_records(source, 2, 0, patch)) != encode({x, x, y}) ||
            std::get<Bytes>(splice_schema_records(source, 0, 1, patch)) != encode({y, x}) ||
            std::get<Bytes>(splice_schema_records(source, 0, 2)) != encode({}) ||
            std::get<Bytes>(splice_schema_records(encode({}), 0, 0, source)) != source ||
            std::get<Bytes>(splice_schema_records(source, 1, 1)) != encode({x}) ||
            snapshot.validate_all() || source != encode({x, x})) {
            return false;
        }
        auto incompatible = patch;
        incompatible[snapshot.info().header_bytes + 3] = B{5};
        auto truncated = patch;
        truncated.pop_back();
        if (std::get<DocumentError>(splice_schema_records(source, 0, 0, incompatible)).code !=
                DocumentErrorCode::conflict ||
            !std::holds_alternative<DocumentError>(splice_schema_records(source, 0, 0, truncated)) ||
            !std::holds_alternative<DocumentError>(splice_schema_records(truncated, 0, 1)) ||
            std::get<DocumentError>(splice_schema_records(source, 1, UINT64_MAX)).code !=
                DocumentErrorCode::constraint_violation ||
            std::get<DocumentError>(splice_schema_records(source, 0, 0, patch, source.size())).code !=
                DocumentErrorCode::resource_limit) {
            return false;
        }
    }
    const std::array fields{SchemaFieldInput{7, ValueType::unsigned_integer, 1}};
    const std::array cell{std::optional{RecordValueInput{ValueType::unsigned_integer, a}}};
    const std::vector<RecordInput> rows(255, RecordInput{cell});
    const auto full = std::get<Bytes>(encode_schema_records({1, 1}, fields, rows,
        SchemaLayout::inline_fields, {1, 1, 1, 1, 1}));
    const auto shortened = std::get<Bytes>(splice_schema_records(full, 1, 254));
    constexpr std::array changed{B{0}};
    const RecordValueInput zero{ValueType::unsigned_integer, changed};
    auto expected = full;
    expected[expected.size() - 2] = B{0};
    if (std::get<Bytes>(replace_schema_field(full, 253, 7, zero)) != expected) {
        return false;
    }
    CancellationToken token;
    auto context = OperationContext::create({}, token);
    token.cancel();
    if (std::get<DocumentError>(replace_schema_field(full, 1, 7, zero, 1024, {.context = context})).code !=
        DocumentErrorCode::cancelled) {
        return false;
    }
    return std::get<DocumentError>(splice_schema_records(full, 0, 0, shortened)).code ==
               DocumentErrorCode::invalid_width &&
           std::get<Bytes>(splice_schema_records(full, 0, 255, shortened)) == shortened &&
           std::get<DocumentError>(splice_schema_records(full, 0, 1, {}, 1024, {.context = context})).code ==
               DocumentErrorCode::cancelled;
}

bool check_schema_field_replacement() {
    using namespace ddm;
    using B = std::byte;
    using Bytes = std::vector<B>;
    constexpr std::array one{B{0x61}};
    constexpr std::array big{B{0x62}, B{0x63}, B{0x64}};
    constexpr std::array tagged{B{3}, B{0}, B{1}, B{0}};
    const RecordValueInput small{ValueType::string, one};
    const RecordValueInput large{ValueType::string, big};
    const RecordValueInput null{ValueType::null, {}};
    const RecordValueInput dynamic{ValueType::dynamic, tagged};
    for (auto layout : {SchemaLayout::inline_fields, SchemaLayout::presence_without_defaults,
                        SchemaLayout::presence, SchemaLayout::offset_tail, SchemaLayout::capacity,
                        SchemaLayout::hybrid_capacity}) {
        const bool hybrid = layout == SchemaLayout::hybrid_capacity;
        const bool slots = hybrid || layout == SchemaLayout::capacity;
        const bool bitmap = hybrid || layout == SchemaLayout::presence_without_defaults ||
                            layout == SchemaLayout::presence;
        const bool defaults = hybrid || layout == SchemaLayout::presence;
        const std::array fields{
            SchemaFieldInput{2, ValueType::string, slots ? 1u : 0u, bitmap, bitmap,
                             defaults ? std::optional{small} : std::nullopt, slots},
            SchemaFieldInput{3, ValueType::string, slots ? 1u : 0u, false, false, {}, slots},
            SchemaFieldInput{4, ValueType::string, 1},
            SchemaFieldInput{5, ValueType::dynamic, slots ? 1u : 0u, false, false, {}, slots}};
        using Row = std::array<std::optional<RecordValueInput>, 4>;
        const Row original{small, large, small, dynamic};
        const auto encode = [&](const Row& middle) {
            const std::array rows{RecordInput{original}, RecordInput{middle}, RecordInput{original}};
            return std::get<Bytes>(encode_schema_records({4, 1}, fields, rows, layout, {1, 2, 2, 1, 2}));
        };
        const auto source = encode(original);
        auto changed = original;
        changed[0] = large;
        const auto expanded = std::get<Bytes>(replace_schema_field(source, 1, 2, large));
        if (expanded != encode(changed) ||
            std::get<Bytes>(replace_schema_field(expanded, 1, 2, small)) != source ||
            !std::holds_alternative<DocumentError>(replace_schema_field(source, 1, 4, large)) ||
            !std::holds_alternative<DocumentError>(replace_schema_field(source, 1, 3, std::nullopt)) ||
            !std::holds_alternative<DocumentError>(replace_schema_field(source, 3, 2, small)) ||
            !std::holds_alternative<DocumentError>(replace_schema_field(source, 0, 0, small)) ||
            !std::holds_alternative<DocumentError>(replace_schema_field(source, 1, 5, small)) ||
            !std::holds_alternative<DocumentError>(replace_schema_field(source, 1, 2, large, source.size()))) {
            return false;
        }
        if (bitmap) {
            changed[0] = null;
            if (std::get<Bytes>(replace_schema_field(expanded, 1, 2, null)) != encode(changed)) {
                return false;
            }
            changed[0].reset();
            if (std::get<Bytes>(replace_schema_field(expanded, 1, 2, std::nullopt)) != encode(changed)) {
                return false;
            }
        }
    }
    return true;
}
}  // namespace

int main() {
    if (!check_relations() || !check_floats() || !check_schema_splice() ||
        !check_indexed_migration() || !check_schema_field_replacement()) {
        return EXIT_FAILURE;
    }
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
    const auto view = [&](const FieldValue& field) {
        auto bytes = std::vector<B>(std::as_bytes(std::span{header}).begin(), std::as_bytes(std::span{header}).end());
        bytes.push_back(B{0});
        bytes.insert(bytes.end(), field.bytes.begin(), field.bytes.end());
        auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
        return FieldValueView{field.type, std::get<ByteView>(reader.byte_view(21, field.bytes.size()))};
    };
    if (std::get<Integer>(decode_integer_view(view(int_payload))) != integer ||
        !std::get<Decimal>(decode_decimal_view(context, view(encoded_decimal))).same_representation(decimal) ||
        std::get<DocumentError>(decode_integer_view(view(int_payload), {64, 1024})).code !=
            DocumentErrorCode::resource_limit ||
        std::get<DocumentError>(decode_float_view(view({ValueType::floating, {B{0}}}))).code !=
            DocumentErrorCode::invalid_structure ||
        std::get<FloatValue>(decode_float_view(view({ValueType::floating, std::vector<B>(8)}))).bits() != 0) {
        return EXIT_FAILURE;
    }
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
    const auto first_extents = std::get<std::vector<RecordFieldExtent>>(records.record_extents(0));
    const auto explicit_null = std::get<std::vector<RecordFieldExtent>>(records.record_extents(1));
    if (first_extents[0].storage != RecordStorage::missing || first_extents[1].storage != RecordStorage::payload ||
        first_extents[1].length != 0 || explicit_null[1].storage != RecordStorage::null_value) {
        return EXIT_FAILURE;
    }
    std::size_t delivered = 0;
    if (records.visit_records([&](auto index, auto extents) {
            if (extents.size() != 2 ||
                extents[0].storage != (index == 0 ? RecordStorage::missing : RecordStorage::payload) ||
                extents[1].storage != (index == 0 ? RecordStorage::payload : RecordStorage::null_value) ||
                extents[1].length != 0 || (index == 1 && extents[1].offset != 0)) {
                return false;
            }
            ++delivered;
            return true;
        }) || delivered != 2) {
        return EXIT_FAILURE;
    }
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
    const auto preview = std::get<SchemaMigrationReport>(preview_schema_migration(
        records, {7, 2}, target, SchemaLayout::presence, {1, 1, 1, 1, 1}));
    if (preview.source.id != 7 || preview.source.revision != 1 || preview.target.revision != 2 ||
        preview.source_mode != 6 || preview.target_layout != SchemaLayout::presence ||
        preview.metadata_widths_changed || preview.rows != 2 || preview.source_bytes != schema.size() ||
        preview.target_bytes != upgraded.size() || preview.retained_fields != 2 || preview.added_fields != 1 ||
        preview.missing_cells != 3 || preview.explicit_nulls != 1 || preview.missing_with_default != 0) {
        return EXIT_FAILURE;
    }
    const auto too_small = preview_schema_migration(
        records, {7, 2}, target, SchemaLayout::presence, {1, 1, 1, 1, 1}, 1);
    if (std::get<DocumentError>(too_small).code != DocumentErrorCode::resource_limit) {
        return EXIT_FAILURE;
    }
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
    const auto refused = preview_schema_migration(
        records, {7, 2}, std::span{target}.first(1), SchemaLayout::presence, {1, 1, 1, 1, 1});
    if (std::get<DocumentError>(refused).field_id != 4 || records.validate_all()) {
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
    const auto wide_preview = std::get<SchemaMigrationReport>(preview_schema_migration(
        old_reader, {45, 2}, new_desc, SchemaLayout::presence, {2, 2, 2, 2, 2}));
    if (!wide_preview.metadata_widths_changed || wide_preview.missing_with_default != 1 ||
        wide_preview.missing_cells != 1 || wide_preview.target_bytes != wide_bytes->size()) {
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
    constexpr std::array twenty_two{B{22}};
    const std::array ordered{
        changes[0], changes[1],
        FieldDelta{1, FieldDeltaKind::subtract, increment, FieldExpectation::equal, twenty_two},
        FieldDelta{2, FieldDeltaKind::set, label, FieldExpectation::equal, {}},
    };
    if (std::get<DocumentError>(apply_field_delta(base, ordered)).code != DocumentErrorCode::invalid_structure)
        return EXIT_FAILURE;
    const auto transaction = apply_ordered_field_delta(base, ordered);
    if (!std::holds_alternative<std::vector<B>>(transaction) || std::get<std::vector<B>>(transaction) != base) {
        return EXIT_FAILURE;
    }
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

    auto num_ctx = OperationContext::create();
    IntegerLimits int_lim{65'536, 64 * 1024 * 1024, num_ctx};
    const auto lhs_int = Integer::from_unsigned(42);
    const auto rhs_int = Integer::from_unsigned(8);
    Integer sum_int;
    if (lhs_int.apply(IntegerOperation::add, rhs_int, sum_int, int_lim) != IntegerError::none ||
        num_ctx->usage().work == 0) {
        return EXIT_FAILURE;
    }
    const auto work_before_dec = num_ctx->usage().work;
    DecimalLimits dec_lim{int_lim, 65'536};
    Decimal parsed_dec;
    std::string dec_str;
    if (Decimal::parse("12.34", parsed_dec, dec_lim) != DecimalError::none ||
        parsed_dec.to_string(dec_str, dec_lim) != DecimalError::none ||
        !std::holds_alternative<std::strong_ordering>(
            compare_numeric(context, encoded_decimal, int_payload, dec_lim)) ||
        num_ctx->usage().work <= work_before_dec) {
        return EXIT_FAILURE;
    }

    OperationLimits tight_work_lim;
    tight_work_lim.max_work = 0;
    auto tight_work_ctx = OperationContext::create(tight_work_lim);
    IntegerLimits tight_int_lim{65'536, 64 * 1024 * 1024, tight_work_ctx};
    DecimalLimits tight_dec_lim{tight_int_lim, 65'536};
    if (lhs_int.apply(IntegerOperation::add, rhs_int, sum_int, tight_int_lim) != IntegerError::resource_limit ||
        Decimal::parse("1.23", parsed_dec, tight_dec_lim) != DecimalError::resource_limit) {
        return EXIT_FAILURE;
    }

    CancellationToken num_token;
    num_token.cancel();
    auto cancelled_num_ctx = OperationContext::create({}, num_token);
    IntegerLimits cancelled_int_lim{65'536, 64 * 1024 * 1024, cancelled_num_ctx};
    DecimalLimits cancelled_dec_lim{cancelled_int_lim, 65'536};
    OperationLimits expired_lim;
    expired_lim.deadline = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    IntegerLimits expired_int_lim{65'536, 64 * 1024 * 1024, OperationContext::create(expired_lim)};
    DecimalLimits expired_dec_lim{expired_int_lim, 65'536};
    if (lhs_int.apply(IntegerOperation::add, rhs_int, sum_int, cancelled_int_lim) != IntegerError::cancelled ||
        Decimal::parse("1.23", parsed_dec, cancelled_dec_lim) != DecimalError::cancelled ||
        lhs_int.apply(IntegerOperation::add, rhs_int, sum_int, expired_int_lim) != IntegerError::cancelled ||
        Decimal::parse("1.23", parsed_dec, expired_dec_lim) != DecimalError::cancelled) {
        return EXIT_FAILURE;
    }

    CancellationToken schema_token;
    auto schema_ctx = OperationContext::create({}, schema_token);
    const auto ctx_records = std::get<DocumentReader>(
        DocumentReader::open_memory(std::as_bytes(std::span{schema}), {.context = schema_ctx}));
    const std::array diag_rules{SchemaFieldConstraint{.id = 4, .required = true}};
    const auto diag_err = validate_schema_record(ctx_records, 0, diag_rules);
    if (!diag_err || diag_err->code != DocumentErrorCode::constraint_violation || diag_err->field_id != 4 ||
        diag_err->path.field_id != 4 || diag_err->path.logical_index != 0 ||
        diag_err->path.profile != Profile::schema || diag_err->path.version != FormatVersion{1, 1} ||
        !diag_err->path.schema || diag_err->path.schema->id != 7 || diag_err->path.schema->revision != 1) {
        return EXIT_FAILURE;
    }
    schema_token.cancel();
    const auto cancelled_schema_err = validate_schema_record(ctx_records, 0, diag_rules);
    if (!cancelled_schema_err || cancelled_schema_err->code != DocumentErrorCode::cancelled) {
        return EXIT_FAILURE;
    }

    // Even an empty document needs a bounded target-ID index.
    const auto no_rows = std::get<std::vector<B>>(encode_schema_records(
        {7, 1}, target, {}, SchemaLayout::presence, {1, 1, 1, 1, 1}));
    const auto empty_source = std::get<DocumentReader>(DocumentReader::open_memory(no_rows));
    auto duplicate_ids = target;
    duplicate_ids.back().id = target.front().id;
    const auto check_index = [&](OperationLimits limits, std::size_t budget, DocumentErrorCode expected) {
        const auto ctx = OperationContext::create(limits);
        const auto result = preview_schema_migration(empty_source, {7, 2}, duplicate_ids,
            SchemaLayout::presence, {1, 1, 1, 1, 1}, budget, ctx);
        const auto* failure = std::get_if<DocumentError>(&result);
        return failure && failure->code == expected && ctx->usage().live_allocated_bytes == 0;
    };
    if (!check_index({}, 1, DocumentErrorCode::resource_limit) ||
        !check_index({.max_live_allocated_bytes = 1}, 4096, DocumentErrorCode::resource_limit) ||
        !check_index({.max_work = 0}, 4096, DocumentErrorCode::resource_limit) ||
        !check_index({}, 4096, DocumentErrorCode::invalid_structure)) {
        return EXIT_FAILURE;
    }

    auto mig_ctx = OperationContext::create();
    {
        const auto mig_records = std::get<DocumentReader>(
            DocumentReader::open_memory(std::as_bytes(std::span{schema}), {.context = mig_ctx}));
        const auto mig_res = migrate_schema_records(
            mig_records, {7, 2}, target, SchemaLayout::presence, {1, 1, 1, 1, 1}, 64 * 1024 * 1024, mig_ctx);
        if (!std::holds_alternative<std::vector<B>>(mig_res) ||
            mig_ctx->usage().output_bytes == 0 || mig_ctx->usage().work == 0 ||
            mig_ctx->usage().allocated_bytes == 0) {
            return EXIT_FAILURE;
        }
        mig_ctx->cancel();
        if (std::get<DocumentError>(migrate_schema_records(
                mig_records, {7, 2}, target, SchemaLayout::presence, {1, 1, 1, 1, 1}, 64 * 1024 * 1024, mig_ctx))
                .code != DocumentErrorCode::cancelled) {
            return EXIT_FAILURE;
        }
    }
    if (mig_ctx->usage().live_allocated_bytes != 0) {
        return EXIT_FAILURE;
    }

    constexpr std::array counter_val{B{10}};
    const std::array ctx_base_fields{StandardField{1, "counter", ValueType::unsigned_integer, counter_val}};
    const auto delta_base = std::get<std::vector<B>>(encode_standard_fields_v1_1(ctx_base_fields));
    constexpr std::array five{B{5}};
    constexpr std::array twenty{B{20}};
    const std::array add_delta{FieldDelta{1, FieldDeltaKind::add, five}};
    const std::array sub_underflow{FieldDelta{1, FieldDeltaKind::subtract, twenty}};
    auto delta_ctx = OperationContext::create();
    const auto delta_ok = apply_field_delta(delta_base, add_delta, std::nullopt, 64 * 1024, {.context = delta_ctx});
    if (!std::holds_alternative<std::vector<B>>(delta_ok) ||
        delta_ctx->usage().input_bytes == 0 || delta_ctx->usage().output_bytes == 0 ||
        delta_ctx->usage().work == 0 || delta_ctx->usage().live_allocated_bytes != 0) {
        return EXIT_FAILURE;
    }
    if (std::get<DocumentError>(apply_field_delta(delta_base, sub_underflow, std::nullopt, 64 * 1024,
                                                  {.context = delta_ctx})).code !=
        DocumentErrorCode::constraint_violation) {
        return EXIT_FAILURE;
    }
    delta_ctx->cancel();
    if (std::get<DocumentError>(apply_field_delta(delta_base, add_delta, std::nullopt, 64 * 1024,
                                                  {.context = delta_ctx})).code != DocumentErrorCode::cancelled) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
