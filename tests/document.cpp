// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/document.hpp"
#include "ddm/binary.hpp"
#include "ddm/writer.hpp"
#include "ddm/storage.hpp"
#include "ddm/transform.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <new>
#include <sstream>

#ifndef _WIN32
#include <cerrno>
#include <csignal>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

using ddm::DocumentError;
using ddm::DocumentErrorCode;
using ddm::DocumentReader;
using B = std::byte;

constexpr auto fixture = std::to_array<B>({
    B{0x44}, B{0x44}, B{0x4d}, B{0}, B{1}, B{0}, B{1}, B{0},
    B{1}, B{1}, B{2}, B{1}, B{2}, B{0}, B{0x2a}, B{0},
    B{3}, B{0},
    B{1}, B{5}, B{4}, B{0}, B{0x6e}, B{0x61}, B{0x6d}, B{0x65},
    B{2}, B{3}, B{3}, B{0}, B{0x61}, B{0x67}, B{0x65},
    B{3}, B{5}, B{5}, B{0}, B{0x73}, B{0x63}, B{0x6f}, B{0x70}, B{0x65},
    B{3}, B{0},
    B{1}, B{3}, B{0}, B{0x41}, B{0x6c}, B{0x69},
    B{2}, B{1}, B{0}, B{0x14},
    B{3}, B{4}, B{0}, B{0x72}, B{0x65}, B{0x61}, B{0x64},
});
static_assert(fixture.size() == 61);

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

void check_document(const DocumentReader& reader) {
    const auto age = std::get<std::optional<ddm::FieldValue>>(reader.field(2));
    check(age && age->type == ddm::ValueType::unsigned_integer &&
              age->bytes == std::vector{B{20}}, "read unsigned field");
    const auto scope = std::get<std::optional<ddm::FieldValue>>(reader.field(3));
    check(scope && scope->type == ddm::ValueType::string &&
              scope->bytes == std::vector{B{0x72}, B{0x65}, B{0x61}, B{0x64}}, "read scope");
    check(!std::get<std::optional<ddm::FieldValue>>(reader.field(4)), "missing field");
    check(!reader.validate_all(), "validate fixture");
}

void test_schema_records() {
    // Schema 1 revision 1, field 7 is a three-byte UINT and field 8 is a STRING.
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 0, 2, 0, 1, 1, 2, 1, 2, 1, 18, 0, 0, 0,
        5, 1, 0, 1, 1, 0, 2, 0, 7, 3, 3, 0, 8, 5, 0, 0,
        6, 0, 0, 1, 0, 1, 0, 0x41,
    });
    auto open = [&] { return ddm::DocumentReader::open_memory(std::as_bytes(std::span{bytes})); };
    auto reader = std::get<ddm::DocumentReader>(open());
    const auto value = std::get<std::optional<ddm::FieldValue>>(reader.record_field(0, 7));
    check(value && value->bytes == std::vector{B{0}, B{1}, B{0}}, "schema fixed field");
    const auto text = std::get<std::optional<ddm::FieldValue>>(reader.record_field(0, 8));
    check(text && text->bytes == std::vector{B{0x41}}, "schema inline field");
    check(!reader.validate_all(), "validate schema record");

    bytes[39] = 2;
    reader = std::get<ddm::DocumentReader>(open());
    const auto error = reader.validate_all();
    check(error && error->code == ddm::DocumentErrorCode::truncated_input && error->field_id == 8,
          "schema field must remain within record");
}

void test_packed_record_array() {
    constexpr auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 0, 3, 0, 1, 1, 2, 1, 2, 1, 18, 0, 0, 0,
        5, 2, 0, 1, 1, 0, 2, 0, 7, 3, 3, 0, 8, 1, 1, 0,
        0xff, 0, 0, 0, 0, 1, 0, 1,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto reader = std::get<ddm::DocumentReader>(ddm::DocumentReader::open_memory(input));
    const auto number = std::get<std::optional<ddm::FieldValue>>(reader.record_field(1, 7));
    check(number && number->bytes == std::vector{B{0}, B{1}, B{0}}, "second packed record");
    const auto flag = std::get<std::optional<ddm::FieldValue>>(reader.record_field(1, 8));
    check(flag && flag->type == ddm::ValueType::boolean && flag->bytes == std::vector{B{1}},
          "second packed record boolean");
    check(!reader.validate_all(), "validate fixed record array");
    const auto short_file = ddm::DocumentReader::open_memory(input.first(input.size() - 1));
    check(std::get<DocumentError>(short_file).code == DocumentErrorCode::truncated_input,
          "reject truncated packed record array before indexed access");
}

void test_nullable_schema() {
    constexpr auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 0, 2, 0, 1, 1, 2, 1, 2, 1, 18, 0, 0, 0,
        6, 2, 0, 1, 1, 0, 2, 0, 7, 3, 1, 0, 0, 8, 5, 0, 0, 3,
        3, 0, 1, 1, 0x14,
        3, 0, 3, 1, 0x15,
    });
    const auto reader = std::get<ddm::DocumentReader>(
        ddm::DocumentReader::open_memory(std::as_bytes(std::span{bytes})));
    check(!reader.validate_all(), "validate nullable records");
    check(!std::get<std::optional<ddm::FieldValue>>(reader.record_field(0, 8)), "absent field");
    const auto value = std::get<std::optional<ddm::FieldValue>>(reader.record_field(1, 8));
    check(value && value->type == ddm::ValueType::null, "explicitly null field");
    constexpr std::array first_value{B{20}};
    constexpr std::array second_value{B{21}};
    const std::array first{std::optional{ddm::RecordValueInput{ddm::ValueType::unsigned_integer, first_value}},
                           std::optional<ddm::RecordValueInput>{}};
    const std::array second{std::optional{ddm::RecordValueInput{ddm::ValueType::unsigned_integer, second_value}},
                            std::optional{ddm::RecordValueInput{ddm::ValueType::null, {}}}};
    const std::array records{ddm::RecordInput{first}, ddm::RecordInput{second}};
    std::array fields{ddm::SchemaFieldInput{7, ddm::ValueType::unsigned_integer, 1},
                      ddm::SchemaFieldInput{8, ddm::ValueType::string, 0, true, true}};
    constexpr ddm::MetadataWidths widths{1, 1, 2, 1, 2};
    constexpr auto mode = ddm::SchemaLayout::presence_without_defaults;
    const auto encoded = std::get<std::vector<B>>(
        ddm::encode_schema_records({1, 1}, fields, records, mode, widths));
    auto expected = bytes;
    expected[5] = 1;
    check(std::ranges::equal(encoded, std::as_bytes(std::span{expected})),
          "match the legacy presence framing with a 1.1 header");
    fields[1].default_value = ddm::RecordValueInput{ddm::ValueType::string, {}};
    check(std::get<DocumentError>(ddm::encode_schema_records({1, 1}, fields, records, mode, widths)).code ==
              DocumentErrorCode::invalid_structure, "mode 6 cannot encode defaults");

    auto bad = bytes;
    bad[39] = 3;  // Validity cannot mark the absent field as valid.
    const auto invalid = std::get<ddm::DocumentReader>(
        ddm::DocumentReader::open_memory(std::as_bytes(std::span{bad})));
    check(invalid.validate_all().has_value(), "reject inconsistent presence and validity");
}

void test_standard_writer() {
    constexpr std::array bytes{B{0}, B{1}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{1}};
    const std::array fields{
        ddm::StandardField{256, "wide", ddm::ValueType::unsigned_integer, bytes},
        ddm::StandardField{2, "null", ddm::ValueType::null, {}},
    };
    const auto result = ddm::encode_standard_fields(fields);
    const auto& encoded = std::get<std::vector<B>>(result);
    check(encoded[8] == B{2}, "writer selects two-byte IDs");
    const auto reader = std::get<ddm::DocumentReader>(ddm::DocumentReader::open_memory(encoded));
    const auto value = std::get<std::optional<ddm::FieldValue>>(reader.field(256));
    check(value && value->bytes == std::vector(bytes.begin(), bytes.end()), "wide integer round trip");
    check(!reader.validate_all(), "validate generated document");
    auto duplicate = fields;
    duplicate[1].id = duplicate[0].id;
    check(std::get<DocumentError>(ddm::encode_standard_fields(duplicate)).code ==
              DocumentErrorCode::invalid_structure, "reject duplicate field IDs");
    check(std::get<DocumentError>(ddm::encode_standard_fields(fields, 16)).code ==
              DocumentErrorCode::resource_limit, "writer enforces output budget");
}

void test_format_features() {
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 26, 0,
        0, 1, 2, 0, 2, 0, 0, 0, 0xaa, 0xbb, 0,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    check(reader.version() == ddm::FormatVersion{1, 1}, "read 1.1 format version");
    check(!reader.validate_all(), "validate 1.1 feature envelope fixture");
    const auto features = reader.features();
    check(features.size() == 1 && features.front().id == 0x201 &&
              features.front().payload == std::vector{B{0xaa}, B{0xbb}}, "preserve opaque feature");
    const auto output = std::get<std::vector<B>>(ddm::encode_standard_fields_v1_1({}, features));
    check(output == std::vector(input.begin(), input.end()), "re-encode complete optional envelope");

    bytes[19] = 1;
    auto error = std::get<DocumentError>(DocumentReader::open_memory(input));
    check(error.code == DocumentErrorCode::unsupported_feature && error.offset == 17,
          "reject unknown required feature");
    bytes[19] = 0;
    bytes[20] = 3;
    error = std::get<DocumentError>(DocumentReader::open_memory(input));
    check(error.code == DocumentErrorCode::truncated_input && error.offset == 24,
          "envelope cannot consume body bytes");
    bytes[20] = 2;
    bytes[5] = 0;
    check(std::get<DocumentError>(DocumentReader::open_memory(input)).code ==
              DocumentErrorCode::invalid_structure, "reject 1.1 envelope in legacy file");
    bytes[5] = 2;
    check(std::get<DocumentError>(DocumentReader::open_memory(input)).code ==
              DocumentErrorCode::unsupported_feature, "reject unknown format version");
}

void test_nested_values() {
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 21, 0,
        1, 1, 0x11, 1, 0x78, 1, 1, 10,
        2, 3, 1, 0x2a, 0x14, 4, 1, 5, 1, 0x41,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    const auto list = std::get<std::optional<ddm::FieldValue>>(reader.field(1));
    check(list && list->type == ddm::ValueType::list, "nested list type");
    const auto tuple = std::get<std::optional<ddm::FieldValue>>(reader.nested_at(*list, 1));
    check(tuple && tuple->type == ddm::ValueType::tuple, "nested tuple type");
    const auto text = std::get<std::optional<ddm::FieldValue>>(reader.nested_at(*tuple, 0));
    check(text && text->bytes == std::vector{B{0x41}}, "read nested string");
    ddm::ReadLimits limits;
    limits.max_value_depth = 1;
    const auto limited = std::get<DocumentReader>(DocumentReader::open_memory(input, limits));
    check(limited.validate_all()->code == DocumentErrorCode::resource_limit, "nested depth limit");

    bytes[32] = 2;
    const auto damaged = std::get<DocumentReader>(DocumentReader::open_memory(input));
    const auto error = damaged.validate_all();
    check(error && error->code == DocumentErrorCode::truncated_input && error->offset == 33,
          "nested value cannot cross enclosing boundary");
}

void test_atomic_publication(const std::filesystem::path& path) {
    check(!ddm::publish_document(path, fixture), "publish valid field document");
    auto invalid = fixture;
    invalid.back() = B{0xff};
    const auto failed = ddm::publish_document(path, invalid);
    check(failed && failed->code == DocumentErrorCode::invalid_utf8, "reject invalid replacement");
    check_document(std::get<DocumentReader>(DocumentReader::open_file(path)));
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_mapped(path));
#ifdef DDM_DISABLE_MMAP
        check(!reader.is_mapped(), "use buffered fallback when mapping is disabled");
#else
        check(reader.is_mapped(), "map a regular fixture file");
#endif
        const auto copy = reader;
        check_document(copy);
    }

    const auto updated = std::get<std::vector<B>>(ddm::encode_standard_fields_v1_1({}));
    const auto tight = ddm::OperationContext::create({.max_output_bytes = updated.size() - 1});
    const auto denied = ddm::publish_document(path, updated, {.context = tight});
    check(denied && denied->code == DocumentErrorCode::resource_limit, "refuse over-budget replacement");
    check(std::filesystem::file_size(path) == fixture.size(), "output budget failure preserves prior file");
    check_document(std::get<DocumentReader>(DocumentReader::open_file(path)));
    const auto exact = ddm::OperationContext::create({.max_output_bytes = updated.size()});
    check(!ddm::publish_document(path, updated, {.context = exact}) && exact->usage().output_bytes == updated.size(),
          "replace original with exact output budget");
    const auto reader = std::get<DocumentReader>(DocumentReader::open_file(path));
    check(reader.version() == ddm::FormatVersion{1, 1} && reader.info().entry_count == 0,
          "open new document after replacement");
}

void test_additional_scalars() {
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 33, 0,
        4, 1, 4, 1, 0x66, 2, 7, 1, 0x64, 3, 8, 1, 0x74, 4, 9, 1, 0x6e,
        4, 1, 4, 0, 0, 0x80, 0x3f, 2, 5, 2, 0x39, 0x30, 1, 0xfd, 3, 1, 0xff, 4, 1, 1,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    check(!reader.validate_all(), "validate new scalar payloads");
    const auto decimal = std::get<std::optional<ddm::FieldValue>>(reader.field(2));
    const auto parts = std::get<ddm::DecimalParts>(reader.decimal_parts(*decimal));
    check(parts.coefficient.size() == 2 && parts.coefficient.front() == B{0x39} &&
          parts.exponent.size() == 1 && parts.exponent.front() == B{0xfd}, "read exact decimal parts");
    const std::array fields{ddm::StandardField{2, "d", ddm::ValueType::decimal, decimal->bytes}};
    check(std::get<DocumentError>(ddm::encode_standard_fields_v1_1(fields)).code ==
              DocumentErrorCode::invalid_width, "require explicit decimal framing widths");
    const auto encoded = std::get<std::vector<B>>(
        ddm::encode_standard_fields_v1_1(fields, {}, ddm::MetadataWidths{1, 1, 1, 1, 1}));
    const auto roundtrip = std::get<DocumentReader>(DocumentReader::open_memory(encoded));
    const auto rewritten = std::get<std::optional<ddm::FieldValue>>(roundtrip.field(2));
    check(rewritten && rewritten->bytes == decimal->bytes, "preserve framed scalar payload");

    bytes[45] = 0;
    const auto invalid = std::get<DocumentReader>(DocumentReader::open_memory(input)).validate_all();
    check(invalid && invalid->code == DocumentErrorCode::invalid_structure &&
              invalid->field_id == 2, "reject zero-width exponent");
}

void test_nested_record_and_union() {
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 29, 0,
        3, 1, 0x10, 1, 0x72, 2, 3, 1, 0x75, 3, 0x19, 1, 0x76,
        2, 1, 4, 1, 2, 1, 9, 3, 3, 1, 1, 1,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    const auto record = std::get<std::optional<ddm::FieldValue>>(reader.field(1));
    const auto number = std::get<std::optional<ddm::FieldValue>>(reader.nested_field(*record, 2));
    check(number && number->type == ddm::ValueType::unsigned_integer &&
              number->bytes == std::vector{B{9}}, "nested registry field");
    const auto tagged = std::get<std::optional<ddm::FieldValue>>(reader.field(3));
    const auto flag = std::get<std::optional<ddm::FieldValue>>(reader.nested_at(*tagged, 0));
    check(flag && flag->type == ddm::ValueType::boolean && flag->bytes == std::vector{B{1}},
          "decode union member");
    bytes[33] = 99;
    const auto invalid = std::get<DocumentReader>(DocumentReader::open_memory(input)).validate_all();
    check(invalid && invalid->code == DocumentErrorCode::invalid_structure && invalid->offset == 33,
          "reject unregistered nested field");
}

void test_map_and_set() {
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 25, 0,
        2, 1, 0x12, 1, 0x6d, 2, 0x13, 1, 0x73,
        2, 1, 7, 1, 3, 1, 1, 5, 1, 0x41,
        2, 8, 2, 3, 1, 1, 3, 2, 0, 1,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    check(!reader.validate_all(), "validate scalar-keyed map and set");
    const auto map = std::get<std::optional<ddm::FieldValue>>(reader.field(1));
    const auto entry = std::get<std::optional<ddm::MapEntry>>(reader.map_entry(*map, 0));
    check(entry && entry->key.bytes == std::vector{B{1}} &&
              entry->value.bytes == std::vector{B{0x41}}, "read typed map entry");
    check(!std::get<std::optional<ddm::MapEntry>>(reader.map_entry(*map, 1)), "absent map entry");
    bytes[bytes.size() - 2] = 1;
    bytes.back() = 0;
    auto invalid = std::get<DocumentReader>(DocumentReader::open_memory(input)).validate_all();
    check(invalid && invalid->code == DocumentErrorCode::invalid_structure &&
              invalid->field_id == 2, "reject logically duplicate set elements");
}

void test_schema_defaults() {
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 2, 0, 1, 1, 2, 1, 2, 1, 18, 0, 0, 0,
        7, 2, 0, 1, 2, 0, 1, 0, 7, 3, 1, 0, 7, 1, 0, 0x2a,
        2, 0, 0, 0, 2, 0, 1, 0,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    const auto schema = reader.schema_info();
    check(schema && schema->id == 1 && schema->revision == 2, "expose schema identity");
    check(!reader.validate_all(), "validate default metadata and records");
    check(!std::get<std::optional<ddm::FieldValue>>(reader.record_field(0, 7)), "preserve raw absence");
    const auto resolved = std::get<std::optional<ddm::FieldValue>>(reader.resolved_record_field(0, 7));
    check(resolved && resolved->bytes == std::vector{B{42}}, "resolve declared default");
    const auto actual = std::get<std::optional<ddm::FieldValue>>(reader.resolved_record_field(1, 7));
    check(actual && actual->type == ddm::ValueType::null, "preserve explicit null");
    check(!std::get<std::optional<ddm::FieldValue>>(reader.resolved_record_field(2, 7)),
          "default does not materialize nonexistent records");
    bytes[30] = 6;
    check(std::get<DocumentError>(DocumentReader::open_memory(input)).code ==
              DocumentErrorCode::invalid_structure, "default requires optional field");
}

void test_schema_offset_tail() {
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 2, 0, 1, 1, 2, 1, 2, 1, 18, 0, 0, 0,
        8, 1, 0, 1, 1, 0, 3, 0, 7, 3, 3, 0, 8, 5, 0, 0, 9, 5, 0, 0,
        12, 0, 0, 1, 0, 0, 0, 1, 0, 3, 0, 0x41, 0x42, 0x43,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    check(!reader.validate_all(), "validate offset-tail record");
    const auto fixed = std::get<std::optional<ddm::FieldValue>>(reader.record_field(0, 7));
    check(fixed && fixed->bytes == std::vector{B{0}, B{1}, B{0}}, "read fixed prefix field");
    const auto text = std::get<std::optional<ddm::FieldValue>>(reader.record_field(0, 9));
    check(text && text->bytes == std::vector{B{0x42}, B{0x43}}, "read indexed tail field");
    bytes[47] = 4;
    const auto invalid = std::get<DocumentReader>(DocumentReader::open_memory(input)).validate_all();
    check(invalid && invalid->code == DocumentErrorCode::invalid_structure &&
              invalid->field_id == 9, "offset tail cannot cross record boundary");
}

void test_packed_uint_writer() {
    const auto verify = [](std::span<const std::uint64_t> input, ddm::PackedUIntLayout layout) {
        const auto result = ddm::encode_packed_uint(input);
        const auto& packed = std::get<ddm::EncodedPackedUInt>(result);
        check(packed.plan.layout == layout, "select smallest packed layout");
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(packed.bytes));
        check(!reader.validate_all() && reader.info().entry_count == input.size(), "validate optimized sequence");
        for (std::size_t i = 0; i < input.size(); ++i) {
            const auto item = std::get<std::optional<ddm::FieldValue>>(reader.at(i));
            const auto& payload = item.value().bytes;
            ddm::BinaryReader bytes(payload);
            std::uint64_t value = 0;
            check(bytes.read_uint_le(payload.size(), value) == ddm::BinaryError::none &&
                      value == input[i], "optimized sequence preserves values");
        }
    };
    constexpr std::array<std::uint64_t, 4> varied{1, 2, 7, 4};
    const std::vector<std::uint64_t> repeated(256, 42);
    constexpr std::array<std::uint64_t, 2> wide{0xffffffffffffffffULL, 0xfffffffffffffffeULL};
    verify(varied, ddm::PackedUIntLayout::bit_packed);
    verify(repeated, ddm::PackedUIntLayout::run_length);
    verify(wide, ddm::PackedUIntLayout::fixed);
    verify({}, ddm::PackedUIntLayout::fixed);
    using Layout = ddm::PackedUIntLayout;
    constexpr std::array<std::uint64_t, 5> outlier{1, 2, 3, 4, 0xffffffffffffffffULL};
    verify(outlier, Layout::variable);
    const std::array extra{ddm::FeatureEnvelope{610, false, {B{0xab}, B{0xcd}}}};
    const auto compare_sizes = [&](std::span<const std::uint64_t> input) {
        const auto automatic = std::get<ddm::EncodedPackedUInt>(ddm::encode_packed_uint(input, 65536, extra));
        const auto& plan = automatic.plan;
        for (const auto& [layout, expected] : {
                std::pair{Layout::fixed, plan.fixed_bytes},
                std::pair{Layout::run_length, plan.run_length_bytes},
                std::pair{Layout::variable, plan.variable_bytes},
                std::pair{Layout::bit_packed, plan.bit_packed_bytes}}) {
            const auto forced = std::get<ddm::EncodedPackedUInt>(
                ddm::encode_packed_uint(input, expected, extra, {}, layout));
            check(forced.plan.layout == layout && forced.bytes.size() == expected,
                  "requested layout and estimated extent match");
            const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(forced.bytes));
            check(!reader.validate_all() && reader.features().size() == 1 &&
                  reader.info().entry_count == input.size(), "forced layout with envelope");
            check(forced.bytes[reader.info().header_bytes] == static_cast<B>(layout), "requested mode byte");
            const auto values = std::get<std::vector<ddm::FieldValue>>(reader.list_values());
            for (std::size_t i = 0; i < input.size(); ++i) {
                ddm::BinaryReader bytes(values[i].bytes);
                std::uint64_t value = 0;
                check(bytes.read_uint_le(values[i].bytes.size(), value) == ddm::BinaryError::none &&
                      value == input[i], "forced encoding preserves UINT");
            }
            const auto too_small = ddm::encode_packed_uint(input, expected - 1, extra, {}, layout);
            check(std::get<DocumentError>(too_small).code == DocumentErrorCode::resource_limit,
                  "output cap cannot change requested layout");
        }
    };
    compare_sizes({});
    compare_sizes(varied);
    compare_sizes(wide);
    compare_sizes(outlier);
    compare_sizes(std::span{repeated}.first(255));
    compare_sizes(repeated);
    check(std::get<DocumentError>(ddm::encode_packed_uint(
              varied, 65536, {}, {}, static_cast<Layout>(4))).code == DocumentErrorCode::unsupported_feature,
          "offset mode is not a PackedDDM UINT layout");
    check(std::get<DocumentError>(ddm::encode_packed_uint(varied, 8)).code ==
          DocumentErrorCode::resource_limit, "optimizer respects output limit");
}

void test_blob_ranges() {
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 0x10, 0, 1, 1, 1, 1, 1, 1, 17, 0,
        0, 10, 2,
        0, 9, 9, 0x83, 0x92, 0x06, 0xe3, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
        0, 9, 9, 0x83, 0x92, 0x06, 0xe3, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    check(reader.blob_size() == 18 && !reader.validate_all(), "validate chunked resource");
    const auto range = std::get<std::vector<B>>(reader.blob_range(7, 4));
    check(range == std::vector{B{0x38}, B{0x39}, B{0x31}, B{0x32}}, "read cross-chunk range");
    ddm::ReadLimits limits;
    limits.max_value_bytes = 9;
    const auto bounded = std::get<DocumentReader>(DocumentReader::open_memory(input, limits));
    check(std::get<DocumentError>(bounded.blob_range(0, 18)).code == DocumentErrorCode::resource_limit,
          "owning range honors its materialization cap");
    std::ostringstream output;
    check(!bounded.stream_blob_range(0, 18, output) && output.str() == "123456789123456789",
          "stream a range larger than the owning cap with bounded chunks");
    check(!bounded.stream_blob_range(18, 0, output), "stream an empty range at EOF");
    check(bounded.stream_blob_range(17, 2, output)->code == DocumentErrorCode::invalid_structure,
          "reject a range outside the logical blob");
    std::ostream failed(nullptr);
    failed.exceptions(std::ios::goodbit);
    check(bounded.stream_blob_range(7, 1, failed)->code == DocumentErrorCode::io_error,
          "report a failed stream write");
    bytes.back() = 0;
    const auto damaged = std::get<DocumentReader>(DocumentReader::open_memory(input));
    check(std::get<std::vector<B>>(damaged.blob_range(0, 9)).size() == 9, "read unaffected chunk");
    std::size_t chunks_seen = 0;
    const auto failed_visit = damaged.visit_blob_chunks([&](auto index, auto data) {
        check(index == 0 && data.size() == 9 && data.front() == B{0x31}, "chunk visitor delivers plaintext");
        ++chunks_seen;
        return true;
    });
    check(failed_visit && failed_visit->code == DocumentErrorCode::integrity_failure &&
              failed_visit->path.logical_index == 1 && chunks_seen == 1,
          "broken chunk never reaches callback");
    check(!damaged.visit_blob_chunks([](auto, auto) { return false; }), "skip unread corrupt chunk");
    const auto error = damaged.validate_all();
    check(error && error->code == DocumentErrorCode::integrity_failure, "detect corrupted blob chunk");
    std::ostringstream prefix;
    check(damaged.stream_blob_range(7, 4, prefix)->code == DocumentErrorCode::integrity_failure &&
          prefix.str() == "89", "stream only a verified prefix when a later chunk is damaged");
}

void test_compressed_blob() {
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 0x10, 0, 1, 1, 1, 1, 1, 1, 17, 0,
        0, 10, 1, 1, 18, 9, 0x3b, 0xcb, 0x79, 0x0d,
        0x28, 0xb5, 0x2f, 0xfd, 0x20, 0x09, 0x49, 0, 0,
        0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    check(reader.blob_size() == 9, "read compressed blob metadata without decoding");
    const auto result = reader.blob_range(2, 3);
    if (ddm::zstd_available()) {
        check(std::get<std::vector<B>>(result) == std::vector{B{0x33}, B{0x34}, B{0x35}},
              "read logical range of compressed blob");
    } else {
        check(std::get<DocumentError>(result).code == DocumentErrorCode::provider_unavailable,
              "report disabled compression provider");
    }
    ddm::ReadLimits limits;
    limits.max_decompressed_chunk_bytes = 8;
    const auto capped = std::get<DocumentReader>(DocumentReader::open_memory(input, limits));
    check(capped.validate_all()->code == DocumentErrorCode::resource_limit,
          "bound expanded chunks before invoking a provider");
    limits.max_decompressed_chunk_bytes = 32;
    limits.max_decompression_ratio = 1;
    bytes[21] = 19;
    const auto ratio = std::get<DocumentReader>(DocumentReader::open_memory(input, limits));
    check(std::get<DocumentError>(ratio.blob_range(2, 3)).code == DocumentErrorCode::resource_limit,
          "reject a fractional expansion above the ratio without overflow or allocation");
    bytes[21] = 9;
    bytes.back() = 0;
    const auto damaged = std::get<DocumentReader>(DocumentReader::open_memory(input));
    const auto error = damaged.validate_all();
    check(error && error->code == DocumentErrorCode::integrity_failure, "verify stored CRC before provider");
}

#ifndef _WIN32
void test_interrupted_staging(const std::filesystem::path& path) {
    auto directory = path;
    directory += ".staging-failure";
    check(std::filesystem::create_directory(directory), "create a dedicated fault injection directory");
    const auto target = directory / "document.ddm";
    check(!ddm::publish_document(target, fixture), "publish the prior document");
    const auto process = fork();
    check(process != -1, "fork the constrained storage writer");
    if (process == 0) {
        struct rlimit limit {};
        if (getrlimit(RLIMIT_FSIZE, &limit) != 0 || limit.rlim_max < 32) {
            _exit(2);
        }
        limit.rlim_cur = 32;
        if (setrlimit(RLIMIT_FSIZE, &limit) != 0 || std::signal(SIGXFSZ, SIG_IGN) == SIG_ERR) {
            _exit(2);
        }
        auto changed = fixture;
        changed.back() = B{'X'};
        const auto result = ddm::publish_document(target, changed);
        _exit(result && result->code == DocumentErrorCode::io_error && result->offset == 32 ? 0 : 1);
    }
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(process, &status, 0);
    } while (waited < 0 && errno == EINTR);
    check(waited == process && WIFEXITED(status) && WEXITSTATUS(status) == 0,
          "inject a real staged-file partial write followed by an OS write failure");
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_file(target));
        check_document(reader);
    }
    check(std::distance(std::filesystem::directory_iterator(directory),
                        std::filesystem::directory_iterator{}) == 1, "remove the failed staging file");
    std::filesystem::remove(target);
    std::filesystem::remove(directory);
}
#endif

void test_durable_publication(const std::filesystem::path& path) {
    auto target = path;
    target += ".durable-test";
    const auto created = ddm::publish_durable_snapshot(target, fixture);
#ifdef _WIN32
    check(created && created->code == DocumentErrorCode::unsupported_feature &&
          !std::filesystem::exists(target), "distinguish the unsupported directory sync contract");
#else
    check((!created || created->code == DocumentErrorCode::durability_uncertain) &&
          std::filesystem::exists(target), "publish a synced file or report uncertain directory durability");
    const auto duplicate = ddm::publish_durable_snapshot(target, fixture);
    check(duplicate && duplicate->code == DocumentErrorCode::destination_exists,
          "durability does not permit replacement of a fresh-path snapshot");
    auto invalid = fixture;
    invalid.back() = B{0xff};
    const auto rejected = ddm::publish_durable_document(target, invalid);
    check(rejected && rejected->code == DocumentErrorCode::invalid_utf8,
          "reject malformed replacement before the publication boundary");
    {
        const auto prior = std::get<DocumentReader>(DocumentReader::open_file(target));
        check(!prior.validate_all(), "a pre-publication failure preserves the prior document");
    }
    const auto replaced = ddm::publish_durable_document(target, fixture);
    check(!replaced || replaced->code == DocumentErrorCode::durability_uncertain,
          "synchronize the parent after a valid replacement");
    std::filesystem::remove(target);
#endif
}

void test_snapshot_delta(const std::filesystem::path& path) {
    auto snapshot = path;
    snapshot += ".snapshot-test";
    std::filesystem::remove(snapshot);
    const auto limited = ddm::OperationContext::create({.max_output_bytes = 0});
    const auto denied = ddm::publish_snapshot(snapshot, fixture, {.context = limited});
    check(denied && denied->code == DocumentErrorCode::resource_limit && !std::filesystem::exists(snapshot),
          "failed publication leaves no new snapshot");
    check(!ddm::publish_snapshot(snapshot, fixture), "publish immutable snapshot");
    const auto collision = ddm::publish_snapshot(snapshot, fixture);
    check(collision && collision->code == DocumentErrorCode::destination_exists,
          "snapshot publication cannot replace a prior snapshot");
    check_document(std::get<DocumentReader>(DocumentReader::open_file(snapshot)));
    std::filesystem::remove(snapshot);

    constexpr std::array replacement{B{21}};
    const std::array edits{ddm::DeltaEdit{53, 1, replacement}};
    ddm::Sha256Digest wrong{};
    const auto mismatch = ddm::apply_snapshot_delta(fixture, wrong, edits, snapshot);
    check(mismatch && mismatch->code == (ddm::aes_gcm_available()
              ? DocumentErrorCode::integrity_failure : DocumentErrorCode::provider_unavailable),
          "unchecked delta cannot produce a snapshot");
    check(!std::filesystem::exists(snapshot), "failed delta leaves target absent");
    if (ddm::aes_gcm_available()) {
        const auto digest = std::get<ddm::Sha256Digest>(ddm::sha256(fixture));
        check(!ddm::apply_snapshot_delta(fixture, digest, edits, snapshot), "publish checked delta");
        {
            const auto reader = std::get<DocumentReader>(DocumentReader::open_file(snapshot));
            const auto number = std::get<std::optional<ddm::FieldValue>>(reader.field(2));
            check(number && number->bytes == std::vector{B{21}}, "read reconstructed snapshot");
        }
        std::filesystem::remove(snapshot);
    }
}

void test_streamed_container(const std::filesystem::path& path) {
    using namespace ddm;
    struct ForwardBuffer : std::streambuf {
        explicit ForwardBuffer(std::string& bytes) {
            setg(bytes.data(), bytes.data(), bytes.data() + bytes.size());
        }
    };
    const std::vector<B> payload(65537, B{0x41});
    const std::array extra{FeatureEnvelope{610, false, {B{42}}}};
    const std::array known{ContainerSection{500, 0xff, false, payload}, ContainerSection{7, 1, true, fixture}};
    const auto expected = std::get<std::vector<B>>(encode_container(known, 100000, {}, extra));
    std::string data(payload.size(), 'A');
    data.append(reinterpret_cast<const char*>(fixture.data()), fixture.size());
    data.push_back('!');
    ForwardBuffer buffer(data);
    std::istream source(&buffer);
    const std::array sections{StreamedSection{500, 0xff, false, source, payload.size()},
                              StreamedSection{7, 1, true, source, fixture.size()}};
    check(!publish_document(path, fixture), "prior streamed publication");
    auto duplicate = sections;
    duplicate[1].id = 500;
    const auto conflict = publish_streamed_container(path, duplicate);
    check(conflict && conflict->code == DocumentErrorCode::invalid_structure && source.peek() == 'A',
          "reject duplicate before consuming input");
    const auto short_budget = publish_streamed_container(path, sections, expected.size() - 1, {}, extra);
    check(short_budget && short_budget->code == DocumentErrorCode::resource_limit,
          "reject extent larger than output cap");
    const auto tight = OperationContext::create({.max_temp_storage_bytes = expected.size() - 1});
    const auto denied = publish_streamed_container(path, sections, expected.size(), {.context = tight}, extra);
    check(denied && denied->code == DocumentErrorCode::resource_limit &&
          tight->usage().temp_storage_bytes == 0 && source.peek() == 'A', "preflight staging budget");
    std::istringstream truncated("abc");
    const std::array short_section{StreamedSection{17, 0xff, false, truncated, 4}};
    const auto failed = publish_streamed_container(path, short_section);
    check(failed && failed->code == DocumentErrorCode::truncated_input &&
          failed->path.section_chain == std::vector<std::uint64_t>{17}, "short input identifies section");
    std::istringstream bad("bad");
    const std::array malformed{StreamedSection{7, 1, true, bad, 3}};
    check(publish_streamed_container(path, malformed).has_value(), "validate staged child before commit");
    check_document(std::get<DocumentReader>(DocumentReader::open_file(path)));
    const auto ctx = OperationContext::create({.max_output_bytes = expected.size(),
                                               .max_temp_storage_bytes = expected.size()});
    check(!publish_streamed_container(path, sections, expected.size(), {.context = ctx}, extra),
          "stream mixed directory through a nonseekable input");
    check(source.get() == '!' && ctx->usage().output_bytes == expected.size() &&
          ctx->usage().temp_storage_bytes == 0 && ctx->usage().live_allocated_bytes == 0,
          "consume exact lengths and release staging leases");
    std::ifstream file(path, std::ios::binary);
    const std::string saved{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    check(std::ranges::equal(std::as_bytes(std::span{saved}), expected),
          "stream and memory writers agree across width boundaries");
    file.close();
    auto target = path;
    target += ".stream-edit";
    check(!publish_document(target, fixture), "prior replacement target");
    std::istringstream update("BC!");
    const auto missing = replace_streamed_section(path, target, 42, update, 2);
    check(missing && missing->code == DocumentErrorCode::invalid_structure && update.peek() == 'B',
          "unknown ID leaves input untouched");
    std::istringstream invalid("bad");
    check(replace_streamed_section(path, target, 7, invalid, 3).has_value(), "invalid child rejected");
    check_document(std::get<DocumentReader>(DocumentReader::open_file(target)));
    check(!replace_streamed_section(path, target, 500, update, 2) && update.get() == '!',
          "replace only the opaque extent");
    constexpr std::array changed{B{0x42}, B{0x43}};
    const std::array shrunk{ContainerSection{500, 0xff, false, changed}, known[1]};
    const auto smaller = std::get<std::vector<B>>(encode_container(shrunk, 100000, {}, extra));
    const auto matches = [](const auto& name, const auto& wanted) {
        std::ifstream stream(name, std::ios::binary);
        const std::string actual{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
        return std::ranges::equal(std::as_bytes(std::span{actual}), wanted);
    };
    check(matches(target, smaller) && matches(path, expected), "shrink directory and preserve unrelated fields");
    std::istringstream grow(std::string(payload.size(), 'A'));
    check(!replace_streamed_section(target, path, 500, grow, payload.size()) && matches(path, expected),
          "grow stored section and relocate sibling");
    const auto child = std::get<std::vector<B>>(encode_standard_fields_v1_1({}));
    std::istringstream input(std::string(reinterpret_cast<const char*>(child.data()), child.size()));
    check(!replace_streamed_section(path, target, 7, input, child.size()), "replace second child");
    const std::array modified{known[0], ContainerSection{7, 1, true, child}};
    check(matches(target, std::get<std::vector<B>>(encode_container(modified, 100000, {}, extra))),
          "retain large opaque first extent");
    std::filesystem::remove(target);
}

void test_forward_bytes_reader() {
    using namespace ddm;
    struct Forward : std::streambuf {
        explicit Forward(std::string& source) {
            setg(source.data(), source.data(), source.data() + source.size());
        }
    };
    const std::vector<B> big(131075, B{7});
    const std::array selected{B{0}, B{0x41}, B{0xff}};
    const std::array fields{StandardField{1, "large", ValueType::bytes, big},
                            StandardField{2, "pick", ValueType::bytes, selected},
                            StandardField{3, "tail", ValueType::bytes, big}};
    const auto encoded = std::get<std::vector<B>>(encode_standard_fields_v1_1(fields));
    std::string original(reinterpret_cast<const char*>(encoded.data()), encoded.size());
    original.push_back('!');
    for (const auto id : {2u, 4u}) {
        Forward buffer(original);
        std::istream source(&buffer);
        std::ostringstream output;
        const auto context = OperationContext::create({.max_input_bytes = encoded.size(),
            .max_output_bytes = selected.size(), .max_live_allocated_bytes = 16384});
        const auto found = DocumentReader::read_streamed_bytes_field(
            source, encoded.size(), id, output, {.max_value_bytes = 4096, .context = context, .index_fields = true});
        const auto actual = output.str();
        check(std::get<bool>(found) == (id == 2) && source.get() == '!' &&
                  (id == 2 ? std::ranges::equal(std::as_bytes(std::span{actual}), selected) : actual.empty()),
              "nonseekable reader skips both large extents and leaves next document untouched");
        check(context->usage().live_allocated_bytes == 0 && context->usage().input_bytes == encoded.size() &&
                  context->usage().output_bytes == actual.size(), "charge only selected output");
    }
    auto truncated = original.substr(0, encoded.size() - 1);
    Forward short_buffer(truncated);
    std::istream short_stream(&short_buffer);
    std::ostringstream prefix;
    const auto failure = std::get<DocumentError>(DocumentReader::read_streamed_bytes_field(
        short_stream, encoded.size(), 2, prefix));
    check(failure.code == DocumentErrorCode::truncated_input && failure.field_id == 3 &&
              prefix.str().size() == selected.size(), "late skipped truncation invalidates streamed output");
    auto duplicate = original;
    duplicate[encoded.size() - big.size() - 4] = 2;
    Forward dup_buffer(duplicate);
    std::istream dup_stream(&dup_buffer);
    std::ostringstream ignored;
    check(std::get<DocumentError>(DocumentReader::read_streamed_bytes_field(
              dup_stream, encoded.size(), 2, ignored)).code == DocumentErrorCode::invalid_structure,
          "duplicate after selected field must fail");
    Forward full(original);
    std::istream bounded(&full);
    const auto denied = DocumentReader::read_streamed_bytes_field(
        bounded, encoded.size(), 2, ignored, {.max_file_bytes = encoded.size() - 1});
    check(std::get<DocumentError>(denied).code == DocumentErrorCode::resource_limit &&
              bounded.peek() == 'D', "known extent checked before reading the bootstrap");
}

void test_streamed_bytes_writer() {
    using namespace ddm;
    struct Forward : std::streambuf {
        explicit Forward(std::string& bytes) {
            setg(bytes.data(), bytes.data(), bytes.data() + bytes.size());
        }
    };
    struct Sink : std::streambuf {
        std::string result;
        std::streamsize xsputn(const char* data, std::streamsize n) override {
            result.append(data, static_cast<std::size_t>(n));
            return n;
        }
    };
    std::string data(131075, 'x');
    data.append("ab!");
    Forward buffer(data);
    std::istream source(&buffer);
    const std::array fields{StreamedBytesField{500, "prefix", source, 131075},
                            StreamedBytesField{2, "empty", source, 0},
                            StreamedBytesField{1, "end", source, 2}};
    const auto bytes = std::as_bytes(std::span{data});
    const std::array known{StandardField{500, "prefix", ValueType::bytes, bytes.first(131075)},
                           StandardField{2, "empty", ValueType::bytes, {}},
                           StandardField{1, "end", ValueType::bytes, bytes.subspan(131075, 2)}};
    const auto expected = std::get<std::vector<B>>(encode_standard_fields_v1_1(known));
    Sink sink;
    std::ostream output(&sink);
    auto duplicate = fields;
    duplicate[1].id = 500;
    const auto conflict = write_standard_bytes_fields(duplicate, output);
    check(conflict && conflict->code == DocumentErrorCode::invalid_structure &&
              source.peek() == 'x' && sink.result.empty(), "reject duplicate IDs before stream I/O");
    const auto short_budget = write_standard_bytes_fields(fields, output, expected.size() - 1);
    check(short_budget && short_budget->code == DocumentErrorCode::resource_limit &&
              source.peek() == 'x' && sink.result.empty(), "preflight exact streamed size");
    const std::array huge{StreamedBytesField{1, "huge", source, UINT64_MAX}};
    const auto overflow = write_standard_bytes_fields(huge, output, UINT64_MAX);
    check(overflow && overflow->code == DocumentErrorCode::resource_limit && sink.result.empty(),
          "impossible streamed lengths do not wrap");
    const auto context = OperationContext::create({.max_input_bytes = data.size() - 1,
                                                    .max_output_bytes = expected.size(),
                                                    .max_live_allocated_bytes = 68 * 1024});
    check(!write_standard_bytes_fields(fields, output, expected.size(), context) && source.get() == '!' &&
              std::ranges::equal(std::as_bytes(std::span{sink.result}), expected),
          "forward-only fields match buffered 1.1 output without reading the next byte");
    check(context->usage().live_allocated_bytes == 0 && context->usage().output_bytes == expected.size(),
          "release prefix and block with exact output accounting");
    std::istringstream short_input("a");
    const std::array truncated{StreamedBytesField{1, "missing", short_input, 2}};
    const auto failure = write_standard_bytes_fields(truncated, output);
    check(failure && failure->code == DocumentErrorCode::truncated_input && failure->field_id == 1,
          "short final chunk reports field identity");
    std::ostream broken(nullptr);
    const auto denied = write_standard_bytes_fields({}, broken);
    check(denied && denied->code == DocumentErrorCode::io_error, "failed prefix write");
}

void test_bytes_field_stream(const std::filesystem::path& path) {
    using namespace ddm;
    const std::vector<B> first(131075, B{0x61});
    const std::array last{B{0}, B{0xff}, B{0x42}};
    const std::array fields{StandardField{1, "large", ValueType::bytes, first},
                            StandardField{2, "empty", ValueType::bytes, {}},
                            StandardField{3, "last", ValueType::bytes, last}};
    const auto bytes = std::get<std::vector<B>>(encode_standard_fields_v1_1(fields));
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        check(static_cast<bool>(file), "write streaming field fixture");
    }
    for (bool index : {false, true}) {
        const auto context = OperationContext::create({.max_output_bytes = first.size() + last.size(),
                                                       .max_live_allocated_bytes = 16384});
        const ReadLimits limits{.max_value_bytes = 4096, .context = context, .index_fields = index};
        const auto reader = std::get<DocumentReader>(DocumentReader::open_file(path, limits));
        const auto baseline = context->usage().live_allocated_bytes;
        std::ostringstream sink;
        check(!std::get<bool>(reader.stream_bytes_field(4, sink)) &&
                  std::get<bool>(reader.stream_bytes_field(2, sink)) && sink.str().empty(),
              "distinguish absent and empty payloads");
        check(std::get<bool>(reader.stream_bytes_field(3, sink)) &&
                  std::get<bool>(reader.stream_bytes_field(1, sink)), "stream in arbitrary order");
        const auto stored = sink.str();
        const auto view = std::as_bytes(std::span{stored});
        check(std::ranges::equal(view.first(last.size()), last) &&
                  std::ranges::equal(view.subspan(last.size()), first) &&
                  context->usage().live_allocated_bytes == baseline, "exact bytes and released scratch");
        std::ostringstream denied;
        check(std::get<DocumentError>(reader.stream_bytes_field(3, denied)).code ==
                  DocumentErrorCode::resource_limit && denied.str().empty(), "preflight field output budget");
    }
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(fixture, {.index_fields = true}));
    std::ostringstream sink;
    const auto error = std::get<DocumentError>(reader.stream_bytes_field(1, sink));
    check(error.code == DocumentErrorCode::unsupported_feature && error.field_id == 1 && sink.str().empty(),
          "streaming raw bytes must not bypass string validation");
}

void test_section_stream(const std::filesystem::path& path) {
    using namespace ddm;
    std::vector<B> opaque(131075);
    for (std::size_t i = 0; i < opaque.size(); ++i) {
        opaque[i] = static_cast<B>(i % 251);
    }
    const std::array sections{ContainerSection{12, 0xff, false, opaque}};
    const auto bytes = std::get<std::vector<B>>(encode_container(sections));
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        check(static_cast<bool>(file), "write streaming container");
    }
    ReadLimits limits;
    limits.max_value_bytes = 4096;
    limits.context = OperationContext::create({.max_output_bytes = opaque.size()});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_file(path, limits));
    const auto baseline = limits.context->usage().live_allocated_bytes;
    check(std::get<DocumentError>(reader.section_bytes(12)).code == DocumentErrorCode::resource_limit,
          "whole opaque extent exceeds value cap");
    std::ostringstream sink;
    check(!std::get<bool>(reader.stream_section_bytes(11, sink)) && sink.str().empty(), "absent section");
    check(std::get<bool>(reader.stream_section_bytes(12, sink)), "copy opaque file in chunks");
    const auto stored = sink.str();
    check(std::ranges::equal(std::as_bytes(std::span{stored}), opaque), "stored bytes include final partial chunk");
    const auto usage = limits.context->usage();
    check(usage.output_bytes == opaque.size() && usage.live_allocated_bytes == baseline,
          "charge output once and release scratch");
    std::ostringstream refused;
    check(std::get<DocumentError>(reader.stream_section_bytes(12, refused)).code ==
          DocumentErrorCode::resource_limit && refused.str().empty(), "output budget checked before write");
    limits.context->cancel();
    check(std::get<DocumentError>(reader.stream_section_bytes(12, refused)).code ==
          DocumentErrorCode::cancelled, "cancel stored copy");
    const auto memory = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    std::ostream broken(nullptr);
    const auto failure = std::get<DocumentError>(memory.stream_section_bytes(12, broken));
    check(failure.code == DocumentErrorCode::io_error && failure.offset == memory.sections()[0].offset,
          "failed sink reports stored offset");
}

void test_profile_writers() {
    constexpr std::array first{B{0x41}, B{0x42}};
    constexpr std::array second{B{0x43}, B{0x44}};
    const std::array chunks{ddm::BlobChunkInput{first, false},
                            ddm::BlobChunkInput{second, ddm::zstd_available()}};
    const auto blob = std::get<std::vector<B>>(ddm::encode_blob(chunks));
    const std::array sections{
        ddm::ContainerSection{1, 1, true, fixture},
        ddm::ContainerSection{500, 0x10, true, blob},
        ddm::ContainerSection{501, 0xff, false, first},
    };
    const auto container = std::get<std::vector<B>>(ddm::encode_container(sections));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(container));
    check(!reader.validate_all(), "validate generated mixed container");
    const auto resource = std::get<std::optional<DocumentReader>>(reader.section(500));
    check(resource && resource->blob_size() == 4 &&
              std::get<std::vector<B>>(resource->blob_range(1, 2)) == std::vector{B{0x42}, B{0x43}},
          "read generated blob across chunk boundary");
    const auto directory = reader.sections();
    check(directory.size() == 3 && directory[2].id == 501 && directory[2].profile == 0xff &&
          !directory[2].required && !directory[2].encrypted, "list opaque directory metadata");
    const auto context = ddm::OperationContext::create();
    const auto owner = std::get<DocumentReader>(DocumentReader::open_memory(container, {.context = context}));
    const auto baseline = context->usage().live_allocated_bytes;
    std::optional<DocumentReader> retained;
    std::size_t seen = 0;
    check(!owner.visit_sections([&](const auto& item, const DocumentReader* child) {
        check(item.id == directory[seen++].id && (child != nullptr) == (item.id != 501),
              "visit directory in order with optional unknown child");
        if (item.id == 1) {
            retained = *child;
        }
        return true;
    }) && seen == 3 && retained && !retained->validate_all() &&
        context->usage().live_allocated_bytes > baseline, "copied child retains its metadata lease");
    retained.reset();
    check(context->usage().live_allocated_bytes == baseline, "release retained section charge");
    auto broken = container;
    broken[static_cast<std::size_t>(directory[1].offset)] = B{0};
    const auto late = std::get<DocumentReader>(DocumentReader::open_memory(broken));
    check(!late.visit_sections([](auto, auto) { return false; }), "stop before bad section");
    const auto problem = late.visit_sections([](auto, auto) { return true; });
    check(problem && problem->path.section_chain == std::vector<std::uint64_t>{500},
          "report section ID for bad child");
    const auto opaque = std::get<std::optional<ddm::ByteView>>(reader.section_bytes(501));
    check(opaque && std::ranges::equal(opaque->bytes(), first), "preserve opaque stored bytes");
    check(!std::get<std::optional<ddm::ByteView>>(reader.section_bytes(502)), "absent stored extent");
    ddm::ReadLimits limits;
    limits.max_value_bytes = 1;
    const auto bounded = std::get<DocumentReader>(DocumentReader::open_memory(container, limits));
    check(std::get<DocumentError>(bounded.section_bytes(501)).code ==
          DocumentErrorCode::resource_limit, "respect the stored extent limit");
    auto duplicate = sections;
    duplicate[1].id = duplicate[0].id;
    check(std::get<DocumentError>(ddm::encode_container(duplicate)).code ==
              DocumentErrorCode::invalid_structure, "reject duplicate generated section IDs");
    check(std::get<DocumentError>(ddm::encode_container(sections, 32)).code ==
              DocumentErrorCode::resource_limit, "bound generated container");
}

void test_container_scoped_writer() {
    constexpr std::array target{B{9}};
    const std::array defs{ddm::FieldDefinition{1, "ref", ddm::ValueType::reference}};
    const std::array fields{ddm::FieldInput{1, target}};
    const std::array child{ddm::ContainerFieldSection{7, true, defs, fields, {1, 1, 1, 1, 1}}};
    const std::array sections{ddm::ContainerSection{9, 1, true, fixture}};
    const auto encoded = std::get<std::vector<B>>(ddm::encode_container_with_fields(sections, child));
    const auto container = std::get<DocumentReader>(DocumentReader::open_memory(encoded));
    const auto reader = std::get<std::optional<DocumentReader>>(container.section(7));
    const auto ref = std::get<std::optional<ddm::FieldValue>>(reader->field(1));
    check_document(std::get<DocumentReader>(reader->resolve_reference(*ref)));
    check(std::get<DocumentError>(ddm::encode_container_with_fields({}, child)).code ==
          DocumentErrorCode::invalid_structure, "reject a dangling reference before returning writer output");
}

void test_container_mutation() {
    constexpr std::array original{B{0xaa}};
    constexpr std::array replacement{B{0xbb}};
    const std::array sections{ddm::ContainerSection{1, 1, true, fixture},
                              ddm::ContainerSection{2, 0xff, false, original}};
    const auto input = std::get<std::vector<B>>(ddm::encode_container(sections));
    const std::array edits{ddm::ContainerMutation{1, std::nullopt},
                           ddm::ContainerMutation{3, ddm::ContainerSection{3, 0xff, false, replacement}}};
    constexpr std::array<std::uint64_t, 2> order{3, 2};
    const auto output = std::get<std::vector<B>>(ddm::mutate_container(input, edits, order));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(output));
    check(!reader.validate_all() && reader.sections().size() == 2 &&
          reader.sections().front().id == 3 && reader.sections().back().id == 2,
          "rebuild an edited directory in an explicit order");
    const auto original_extent = std::get<std::optional<ddm::ByteView>>(reader.section_bytes(2));
    const auto inserted_extent = std::get<std::optional<ddm::ByteView>>(reader.section_bytes(3));
    check(original_extent && std::ranges::equal(original_extent->bytes(), original) &&
          inserted_extent && std::ranges::equal(inserted_extent->bytes(), replacement),
          "retain opaque bytes and stable section IDs");
    constexpr std::array<std::uint64_t, 2> duplicate_order{2, 2};
    check(std::get<DocumentError>(ddm::mutate_container(input, edits, duplicate_order)).code ==
          DocumentErrorCode::invalid_structure, "reject a duplicate ID in an explicit order");
}

void test_validation_budgets() {
    const std::array children{ddm::ContainerSection{1, 1, true, fixture},
                              ddm::ContainerSection{2, 1, true, fixture}};
    const auto encoded = std::get<std::vector<B>>(ddm::encode_container(children));
    ddm::ReadLimits limits;
    limits.max_validation_bytes = 100;  // Two 42-byte headers and two 8-byte payload totals.
    limits.max_validation_nodes = 8;    // Two section entries and six fields.
    const auto exact = std::get<DocumentReader>(DocumentReader::open_memory(encoded, limits));
    check(!exact.validate_all() && !exact.validate_all(), "validation spends a fresh shared budget each time");
    --limits.max_validation_bytes;
    const auto short_budget = std::get<DocumentReader>(DocumentReader::open_memory(encoded, limits));
    const auto exhausted = short_budget.validate_all();
    check(exhausted && exhausted->code == DocumentErrorCode::resource_limit && exhausted->field_id == 3 &&
          exhausted->offset > short_budget.sections()[1].offset, "charge both children against the root byte budget");
    const auto single = std::get<std::optional<DocumentReader>>(short_budget.section(2));
    check(single && !single->validate_all(), "validating one child is its own operation");
    ++limits.max_validation_bytes;
    --limits.max_validation_nodes;
    const auto short_nodes = std::get<DocumentReader>(DocumentReader::open_memory(encoded, limits));
    check(short_nodes.validate_all()->code == DocumentErrorCode::resource_limit,
          "charge section and field nodes across children");
    ddm::ReadLimits allocation_limits;
    allocation_limits.max_reader_allocation_bytes = 0;
    const auto no_index = DocumentReader::open_memory(encoded, allocation_limits);
    check(std::get<DocumentError>(no_index).code == DocumentErrorCode::resource_limit,
          "reject metadata allocation before building the index");

    // Choose a limit that permits two child opens but not their combined
    // validation allocations. Avoid assuming a particular stdlib node size.
    std::uint64_t low = 0;
    std::uint64_t high = 64 * 1024;
    while (high - low > 1) {
        const auto middle = low + (high - low) / 2;
        allocation_limits.max_reader_allocation_bytes = middle;
        auto opened = DocumentReader::open_memory(encoded, allocation_limits);
        const auto* container = std::get_if<DocumentReader>(&opened);
        if (container && !container->validate_all()) {
            high = middle;
        } else {
            low = middle;
        }
    }
    allocation_limits.max_reader_allocation_bytes = low;
    const auto limited = std::get<DocumentReader>(DocumentReader::open_memory(encoded, allocation_limits));
    const auto first = std::get<std::optional<DocumentReader>>(limited.section(1));
    const auto second = std::get<std::optional<DocumentReader>>(limited.section(2));
    check(first && second && !first->validate_all() && !second->validate_all(),
          "each child fits on its own");
    const auto allocation_exhausted = limited.validate_all();
    check(allocation_exhausted && allocation_exhausted->code == DocumentErrorCode::resource_limit &&
          allocation_exhausted->offset >= limited.sections()[1].offset,
          "cumulative allocation charges reach the second child");
    allocation_limits.max_reader_allocation_bytes = high;
    const auto enough = std::get<DocumentReader>(DocumentReader::open_memory(encoded, allocation_limits));
    check(!enough.validate_all() && !enough.validate_all(), "allocation budget is renewed per operation");
    limits.max_file_bytes = encoded.size() - 1;
    check(std::get<DocumentError>(DocumentReader::open_memory(encoded, limits)).code ==
              DocumentErrorCode::resource_limit, "bound the file extent when opening");
}

void test_field_visits() {
    using namespace ddm;
    const auto reference = std::get<DocumentReader>(DocumentReader::open_memory(fixture));
    for (bool indexed : {false, true}) {
        auto context = OperationContext::create();
        const auto source = std::get<DocumentReader>(DocumentReader::open_memory(
            fixture, {.context = context, .index_fields = indexed}));
        const auto baseline = context->usage().live_allocated_bytes;
        std::size_t count = 0;
        check(!source.visit_fields([&](auto id, const auto& value) {
            const auto expected = std::get<std::optional<FieldValue>>(reference.field(id)).value();
            check(id == ++count && value.type == expected.type && value.bytes == expected.bytes,
                  "field visitor delivers stored values in wire order");
            return true;
        }) && count == 3 && context->usage().live_allocated_bytes == baseline, "release field scan scratch");
        const auto cancelled = source.visit_fields([&](auto, const auto&) {
            context->cancel();
            return true;
        });
        check(cancelled && cancelled->code == DocumentErrorCode::cancelled, "cancel between field callbacks");
    }
    auto damaged = fixture;
    damaged.back() = B{0xff};
    const auto late = std::get<DocumentReader>(DocumentReader::open_memory(damaged));
    check(!late.visit_fields([](auto id, const auto&) { return id < 2; }), "stop before damaged field");
    const auto problem = late.visit_fields([](auto, const auto&) { return true; });
    check(problem && problem->field_id == 3 && problem->code == DocumentErrorCode::invalid_utf8,
          "field visitor identifies malformed tail");
    const auto bounded = std::get<DocumentReader>(DocumentReader::open_memory(fixture, {.max_validation_bytes = 3}));
    check(bounded.visit_fields([](auto, const auto&) { return true; })->code == DocumentErrorCode::resource_limit,
          "visitor carries byte budget across fields");
    check(reference.visit_fields({})->code == DocumentErrorCode::invalid_structure, "reject empty visitor");
}

void test_field_index() {
    using namespace ddm;
    const ReadLimits indexed{.index_fields = true};
    const auto direct = std::get<DocumentReader>(DocumentReader::open_memory(fixture));
    const auto fast = std::get<DocumentReader>(DocumentReader::open_memory(fixture, indexed));
    for (auto id : {3u, 1u, 2u, 3u}) {
        const auto expected = std::get<std::optional<FieldValue>>(direct.field(id)).value();
        const auto actual = std::get<std::optional<FieldValue>>(fast.field(id)).value();
        const auto view = std::get<std::optional<FieldValueView>>(fast.field_view(id)).value();
        check(actual.type == expected.type && actual.bytes == expected.bytes &&
                  std::ranges::equal(view.payload.bytes(), expected.bytes), "indexed field and view agree with scan");
    }
    check(!std::get<std::optional<FieldValue>>(fast.field(99)) && !fast.validate_all(),
          "unknown field remains absent");
    auto missing = fixture;
    missing[42] = B{2};
    const auto trimmed = std::span{missing}.first(54);
    const auto subset = std::get<DocumentReader>(DocumentReader::open_memory(trimmed, indexed));
    check(!std::get<std::optional<FieldValueView>>(subset.field_view(3)),
          "registered but omitted field has no indexed extent");

    auto damaged = fixture;
    damaged.back() = B{0xff};
    const auto late = std::get<DocumentReader>(DocumentReader::open_memory(damaged, indexed));
    const auto bad = std::get<DocumentError>(late.field_view(3));
    check(std::get<std::optional<FieldValue>>(late.field(1)).has_value() &&
              bad.field_id == 3 && bad.path.field_id == 3 && late.validate_all().has_value(),
          "indexed framing does not validate untouched payloads or lose field diagnostics");
    for (auto id : {1u, 9u}) {
        auto wrong = fixture;
        wrong[54] = static_cast<B>(id);
        const auto problem = std::get<DocumentError>(DocumentReader::open_memory(wrong, indexed));
        check(problem.code == DocumentErrorCode::invalid_structure && problem.offset == 54 &&
                  problem.field_id == id, "index construction rejects duplicate or unregistered IDs");
    }
    check(std::get<DocumentError>(DocumentReader::open_memory(std::span{fixture}.first(60), indexed)).code ==
              DocumentErrorCode::truncated_input, "reject truncated field before indexed access");
    auto extra = std::vector<B>(fixture.begin(), fixture.end());
    extra.push_back(B{0});
    check(std::get<DocumentError>(DocumentReader::open_memory(extra, indexed)).code ==
              DocumentErrorCode::invalid_structure, "reject trailing bytes at index construction");

    const auto context = OperationContext::create();
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(
            fixture, {.context = context, .index_fields = true}));
        const auto opened = context->usage();
        check(!std::get<std::optional<FieldValue>>(reader.field(99)) &&
                  context->usage().allocated_bytes == opened.allocated_bytes,
              "indexed misses avoid allocating a duplicate-detection set");
        ReadLimits short_limit{.max_reader_allocation_bytes = opened.allocated_bytes - 1, .index_fields = true};
        check(std::get<DocumentError>(DocumentReader::open_memory(fixture, short_limit)).code ==
                  DocumentErrorCode::resource_limit, "index allocation cannot fall back silently");
        short_limit.index_fields = false;
        check(std::holds_alternative<DocumentReader>(DocumentReader::open_memory(fixture, short_limit)),
              "ordinary lazy scan does not pay the index allocation");
    }
    check(context->usage().live_allocated_bytes == 0, "index lease released with reader");
}

void test_list_checkpoints() {
    using namespace ddm;
    constexpr MetadataWidths widths{3, 3, 3, 3, 3};
    constexpr std::array text{B{65}, B{66}, B{67}};
    const RecordValueInput empty{ValueType::string, {}};
    const RecordValueInput word{ValueType::string, text};
    const RecordValueInput null{ValueType::null, {}};
    for (const auto profile : {Profile::standard, Profile::packed}) {
        for (const auto layout : {SequenceLayout::heterogeneous, SequenceLayout::variable}) {
            if (profile == Profile::packed && layout == SequenceLayout::heterogeneous) {
                continue;
            }
            const std::array items{word, empty, layout == SequenceLayout::heterogeneous ? null : word,
                                   empty, word, empty, word};
            auto bytes = std::get<std::vector<B>>(encode_sequence(
                profile, layout, word.type, items, widths));
            for (const auto step : {1U, 2U, 3U, 7U, 100U}) {
                const auto indexed = std::get<DocumentReader>(DocumentReader::open_memory(
                    bytes, {.list_checkpoint_interval = step}));
                for (auto i = items.size(); i-- > 0;) {
                    const auto item = std::get<std::optional<FieldValue>>(indexed.at(i));
                    check(item && item->type == items[i].type && std::ranges::equal(item->bytes, items[i].bytes),
                          "checkpoint preserves variable frame");
                }
                check(!std::get<std::optional<FieldValue>>(indexed.at(items.size())), "index past end");
                std::size_t next = 0;
                check(!indexed.visit_list([&](auto i, const auto&) { return next++ == i; }) &&
                      next == items.size(), "indexed iteration still starts at zero");
            }
            bytes.push_back(B{0});
            const auto extra = DocumentReader::open_memory(bytes, {.list_checkpoint_interval = 2});
            check(std::get<DocumentError>(extra).code == DocumentErrorCode::invalid_structure,
                  "index rejects trailing bytes");
            bytes.pop_back();
            bytes.pop_back();
            const auto broken = DocumentReader::open_memory(bytes, {.list_checkpoint_interval = 2});
            const auto& error = std::get<DocumentError>(broken);
            check(error.code == DocumentErrorCode::truncated_input && error.path.logical_index == 6,
                  "index detects truncated last item");
        }
    }
    const auto zero = std::get<std::vector<B>>(encode_sequence(
        Profile::standard, SequenceLayout::variable, word.type, {}, widths));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(zero, {.list_checkpoint_interval = 1}));
    check(!std::get<std::optional<FieldValue>>(reader.at(0)), "no checkpoints on empty input");

    const std::vector<RecordValueInput> many(4096, empty);
    const auto batch = std::get<std::vector<B>>(encode_sequence(
        Profile::standard, SequenceLayout::variable, word.type, many, widths));
    ReadLimits limits;
    limits.max_reader_allocation_bytes = 24576;
    limits.list_checkpoint_interval = 1;
    check(std::get<DocumentError>(DocumentReader::open_memory(batch, limits)).code ==
          DocumentErrorCode::resource_limit, "dense index charged to reader");
    limits.list_checkpoint_interval = 64;
    check(std::holds_alternative<DocumentReader>(DocumentReader::open_memory(batch, limits)),
          "sparse index fits reader limit");
}

void test_list_visit() {
    using namespace ddm;
    constexpr std::array a{B{7}};
    constexpr std::array b{B{8}, B{0}, B{0}};
    const RecordValueInput one{ValueType::unsigned_integer, a};
    const RecordValueInput three{ValueType::unsigned_integer, b};
    const RecordValueInput null{ValueType::null, {}};
    constexpr MetadataWidths widths{1, 1, 2, 1, 2};
    for (const auto layout : {SequenceLayout::heterogeneous, SequenceLayout::variable,
                              SequenceLayout::fixed, SequenceLayout::adaptive, SequenceLayout::offsets}) {
        const auto middle = layout == SequenceLayout::offsets || layout == SequenceLayout::heterogeneous
            ? null : layout == SequenceLayout::fixed ? one : three;
        const std::array values{one, middle, one};
        const auto bytes = std::get<std::vector<B>>(encode_sequence(
            Profile::standard, layout, one.type, values, widths));
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
        std::size_t count = 0;
        const auto visited = reader.visit_list([&](std::uint64_t i, const FieldValue& value) {
            check(i == count && i < values.size(), "visit in ordinal order");
            const auto& expected = values[count++];
            check(value.type == expected.type && std::ranges::equal(value.bytes, expected.bytes),
                  "visit preserves logical type and raw width");
            return true;
        });
        check(!visited && count == values.size(), "visit every list element");
        const auto limited = std::get<DocumentReader>(
            DocumentReader::open_memory(bytes, {.max_validation_nodes = 1}));
        count = 0;
        const auto exhausted = limited.visit_list([&](auto, const auto&) { ++count; return true; });
        check(exhausted && exhausted->code == DocumentErrorCode::resource_limit &&
              exhausted->path.logical_index == 1 && count == 1, "list visitor shares the node budget");
        count = 0;
        check(!limited.visit_list([&](auto, const auto&) { ++count; return false; }) && count == 1,
              "stop without reading another value");
    }
    const auto empty = std::get<std::vector<B>>(encode_sequence(
        Profile::standard, SequenceLayout::variable, one.type, {}, widths));
    const auto empty_reader = std::get<DocumentReader>(DocumentReader::open_memory(empty));
    check(!empty_reader.visit_list([](auto, const auto&) { return false; }), "visit empty list");
    check(empty_reader.visit_list({})->code == DocumentErrorCode::invalid_structure, "empty visitor");
    const std::vector<B> payload(1024, B{3});
    const std::vector<RecordValueInput> many(64, {ValueType::bytes, payload});
    const auto batch = std::get<std::vector<B>>(encode_sequence(
        Profile::standard, SequenceLayout::variable, ValueType::bytes, many, widths));
    auto context = OperationContext::create({.max_live_allocated_bytes = 16384});
    const auto streamed = std::get<DocumentReader>(DocumentReader::open_memory(batch, {.context = context}));
    const auto baseline = context->usage().live_allocated_bytes;
    std::size_t delivered = 0;
    const auto problem = streamed.visit_list([&](auto, const auto& value) {
        check(value.bytes.size() == payload.size(), "visit full payload");
        ++delivered;
        return true;
    });
    check(!problem && delivered == many.size() && context->usage().live_allocated_bytes == baseline,
          "visitor releases per-element scratch while retaining cumulative budgets");
    const auto bounded = std::get<DocumentReader>(
        DocumentReader::open_memory(batch, {.max_reader_allocation_bytes = 16384}));
    check(bounded.visit_list([](auto, const auto&) { return true; })->code ==
          DocumentErrorCode::resource_limit, "visitor retains cumulative allocation limit");
    const std::array items{one, three};
    auto truncated = std::get<std::vector<B>>(encode_sequence(
        Profile::standard, SequenceLayout::variable, one.type, items, widths));
    truncated.pop_back();
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(truncated));
    check(!reader.visit_list([](auto, const auto&) { return false; }), "early stop skips truncated tail");
    const auto error = reader.visit_list([](auto, const auto&) { return true; });
    check(error && error->code == DocumentErrorCode::truncated_input &&
          error->path.logical_index == 1, "visitor identifies bad frame");
}

void test_standard_mixed_writer() {
    constexpr std::array data{B{42}};
    const std::array values{ddm::RecordValueInput{ddm::ValueType::unsigned_integer, data}};
    const auto list = std::get<std::vector<B>>(ddm::encode_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::fixed, ddm::ValueType::unsigned_integer,
        values, ddm::MetadataWidths{1, 1, 2, 1, 2}));
    const auto mixed = std::get<std::vector<B>>(ddm::encode_standard_mixed(fixture, list));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(mixed));
    check(reader.root_kind() == ddm::RootKind::mixed && !reader.validate_all(),
          "validate generated StandardDDM mixed root");
    std::size_t visited = 0;
    check(!reader.visit_list([&](auto i, const auto& value) {
        ++visited;
        check(i == 0 && value.bytes == std::vector{B{42}}, "mixed child element");
        return true;
    }) && visited == 1, "visit mixed list child once");
    std::size_t fields_seen = 0;
    check(!reader.visit_fields([&](auto id, const auto&) {
        check(id == ++fields_seen, "mixed field child order");
        return true;
    }) && fields_seen == 3, "visit mixed field child once");
    const auto field = std::get<std::optional<ddm::FieldValue>>(reader.field(2));
    const auto element = std::get<std::optional<ddm::FieldValue>>(reader.at(0));
    check(field && field->bytes == std::vector{B{20}} &&
          element && element->bytes == std::vector{B{42}}, "access both generated children");
    check(std::get<DocumentError>(ddm::encode_standard_mixed(list, fixture)).code ==
              DocumentErrorCode::invalid_structure, "reject mixed children in the wrong order");
    check(std::get<DocumentError>(ddm::encode_standard_mixed(fixture, list, 32)).code ==
              DocumentErrorCode::resource_limit, "bound generated mixed root");
}

void test_schema_writer_layouts() {
    constexpr std::array one{B{7}};
    constexpr std::array text{B{0x41}, B{0x42}};
    const auto number = ddm::RecordValueInput{ddm::ValueType::unsigned_integer, one};
    const auto string = ddm::RecordValueInput{ddm::ValueType::string, text};
    const std::array values{std::optional{number}, std::optional{string}};
    const std::array full{ddm::RecordInput{values}};
    const std::array fields{ddm::SchemaFieldInput{1, ddm::ValueType::unsigned_integer, 1},
                            ddm::SchemaFieldInput{2, ddm::ValueType::string, 0}};
    constexpr ddm::MetadataWidths widths{1, 1, 2, 1, 2};
    for (const auto layout : {ddm::SchemaLayout::inline_fields, ddm::SchemaLayout::offset_tail}) {
        const auto encoded = std::get<std::vector<B>>(
            ddm::encode_schema_records({1, 2}, fields, full, layout, widths));
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(encoded));
        check(!reader.validate_all(), "validate encoded schema record");
        const auto descriptor = reader.schema_layout();
        check(descriptor && descriptor->logical.id == 1 && descriptor->logical.revision == 2 &&
              descriptor->mode == static_cast<unsigned>(layout) && descriptor->fields.size() == 2 &&
              descriptor->fields[1].width == 0 && descriptor->fields[1].id == 2,
              "expose two physical layouts under the same logical schema identity");
        const auto value = std::get<std::optional<ddm::FieldValue>>(reader.record_field(0, 2));
        check(value && value->bytes == std::vector(text.begin(), text.end()), "read encoded tail");
    }
    auto defaults = fields;
    defaults[1].optional = true;
    defaults[1].nullable = true;
    defaults[1].default_value = string;
    const std::array omitted{std::optional{number}, std::optional<ddm::RecordValueInput>{}};
    const std::array rows{ddm::RecordInput{omitted}};
    const auto encoded = std::get<std::vector<B>>(
        ddm::encode_schema_records({1, 2}, defaults, rows, ddm::SchemaLayout::presence, widths));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(encoded));
    check(!std::get<std::optional<ddm::FieldValue>>(reader.record_field(0, 2)), "preserve omitted field");
    const auto resolved = std::get<std::optional<ddm::FieldValue>>(reader.resolved_record_field(0, 2));
    check(resolved && resolved->bytes == std::vector(text.begin(), text.end()), "write schema default");
}

void test_encrypted_container() {
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 0x14, 0, 1, 1, 1, 1, 1, 0, 17, 0, 0, 1,
        7, 1, 3, 23, 54, 9, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0xa3, 0x55, 0x7f, 0x8e, 0xa4, 0xd3, 0x05, 0x28,
        0x3e, 0x64, 0x1e, 0x38, 0xe1, 0xd4, 0xc8, 0x14,
        0x8a, 0xe3, 0x0d, 0x3d, 0x4c, 0x60, 0x6a, 0x6e, 0x06,
        0x4f, 0xc4, 0xd2, 0xbb, 0xf3, 0x8c, 0x18, 0x72, 0x60,
    });
    const auto input = std::as_bytes(std::span{bytes});
    bool key_requested = false;
    ddm::ReadLimits raw_limits;
    raw_limits.max_value_bytes = 3;
    raw_limits.section_key = [&](auto) { key_requested = true; return ddm::Aes256Key{}; };
    const auto raw = std::get<DocumentReader>(DocumentReader::open_memory(input, raw_limits));
    std::ostringstream encrypted_sink;
    check(std::get<bool>(raw.stream_section_bytes(7, encrypted_sink)) && !key_requested,
          "stored section bypasses key lookup");
    const auto ciphertext = encrypted_sink.str();
    check(std::ranges::equal(std::as_bytes(std::span{ciphertext}), input.subspan(23)),
          "preserve encrypted envelope verbatim");
    const auto unavailable = std::get<DocumentReader>(DocumentReader::open_memory(input)).validate_all();
    check(unavailable && unavailable->code == (ddm::aes_gcm_available()
              ? DocumentErrorCode::key_unavailable : DocumentErrorCode::provider_unavailable),
          "distinguish missing key from disabled provider");
    if (!ddm::aes_gcm_available()) {
        return;
    }

    ddm::ReadLimits limits;
    limits.section_key = [](std::uint64_t id) -> std::optional<ddm::Aes256Key> {
        return id == 9 ? std::optional{ddm::Aes256Key{}} : std::nullopt;
    };
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input, limits));
    const auto child = std::get<std::optional<DocumentReader>>(reader.section(7));
    check(child && child->info().entry_count == 0 && !reader.validate_all(),
          "open independent encrypted section vector");
    bytes[18] = 8;
    const auto renamed = std::get<DocumentReader>(DocumentReader::open_memory(input, limits)).validate_all();
    check(renamed && renamed->code == DocumentErrorCode::integrity_failure && renamed->offset == 23,
          "authenticate directory identity before parsing");

    const ddm::ContainerSection plain{7, 1, true, fixture};
    const auto encrypted = std::get<std::vector<B>>(
        ddm::encode_encrypted_section(plain, 9, ddm::Aes256Key{}));
    const std::array sections{ddm::ContainerSection{6, 1, true, fixture},
                              ddm::ContainerSection{7, 1, true, encrypted, true}};
    const auto output = std::get<std::vector<B>>(ddm::encode_container(sections, 1024, limits));
    const auto relocated = std::get<DocumentReader>(DocumentReader::open_memory(output, limits));
    check_document(std::get<std::optional<DocumentReader>>(relocated.section(7)).value());

    // The raw envelope can use the parent's storage. The typed field must
    // point into authenticated plaintext that outlives both readers.
    const auto context = ddm::OperationContext::create();
    limits.context = context;
    {
        const auto retained = [&] {
            const auto owner = std::make_shared<const std::vector<B>>(output);
            const auto parent = std::get<DocumentReader>(DocumentReader::open_shared_memory(owner, limits));
            const auto raw_view = std::get<std::optional<ddm::ByteView>>(parent.section_bytes(7)).value();
            check(raw_view.bytes().data() == owner->data() + parent.sections()[1].offset &&
                      std::ranges::equal(raw_view.bytes(), encrypted),
                  "stored encrypted range directly retains the envelope");
            const auto decoded = std::get<std::optional<DocumentReader>>(parent.section(7)).value();
            const auto logical = std::get<ddm::ByteView>(decoded.byte_view(0, fixture.size()));
            const auto field = std::get<std::optional<ddm::FieldValueView>>(decoded.field_view(2)).value();
            check(!decoded.is_mapped() && std::ranges::equal(logical.bytes(), fixture) &&
                      field.payload.bytes().data() == logical.bytes().data() + 53,
                  "logical view shares the authenticated buffer, separate from the stored envelope");
            return field.payload;
        }();
        check(retained.read_uint_le(0, 1) == 20 && context->usage().retained_bytes >= fixture.size(),
              "retained plaintext remains readable after both readers close");
    }
    check(context->usage().retained_bytes == 0, "final field view releases the decrypted backing");
}

void test_canonical_values() {
    const auto encoded = std::get<std::vector<B>>(ddm::encode_standard_fields_v1_1({}));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(encoded));
    const auto canonical = [&](ddm::ValueType type, std::vector<B> bytes) {
        return std::get<std::vector<B>>(reader.canonical_bytes({type, std::move(bytes)}));
    };
    check(canonical(ddm::ValueType::unsigned_integer, {B{1}, B{0}}) ==
              std::vector{B{3}, B{1}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{1}},
          "canonical integer width");
    check(canonical(ddm::ValueType::floating, {B{0}, B{0}, B{0x80}, B{0x3f}}) ==
              canonical(ddm::ValueType::floating, {B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0xf0}, B{0x3f}}),
          "canonical float across widths");
    check(canonical(ddm::ValueType::decimal, {B{1}, B{120}, B{1}, B{0xfe}}) ==
              canonical(ddm::ValueType::decimal, {B{1}, B{12}, B{1}, B{0xff}}),
          "canonical decimal scale");
    check(canonical(ddm::ValueType::decimal, {B{1}, B{0x88}, B{1}, B{0xfe}}) ==
              canonical(ddm::ValueType::decimal, {B{1}, B{0xf4}, B{1}, B{0xff}}),
          "canonical negative decimal scale");
    check(canonical(ddm::ValueType::set, {B{2}, B{3}, B{1}, B{1}, B{3}, B{1}, B{2}}) ==
              canonical(ddm::ValueType::set, {B{2}, B{3}, B{1}, B{2}, B{3}, B{2}, B{1}, B{0}}),
          "canonical set ordering and member identity");
    const ddm::FieldValue short_uint{ddm::ValueType::unsigned_integer, {B{1}}};
    const ddm::FieldValue padded_uint{ddm::ValueType::unsigned_integer, {B{1}, B{0}}};
    const ddm::FieldValue signed_one{ddm::ValueType::integer, {B{1}}};
    check(std::get<bool>(reader.canonical_equal(short_uint, padded_uint)) &&
          !std::get<bool>(reader.canonical_equal(short_uint, signed_one)),
          "compare logical identity independently of width while preserving types");
    const auto digest = reader.canonical_hash(padded_uint);
    if (ddm::aes_gcm_available()) {
        const auto expected = ddm::sha256(canonical(ddm::ValueType::unsigned_integer, {B{1}}));
        check(std::get<ddm::Sha256Digest>(digest) == std::get<ddm::Sha256Digest>(expected),
              "hash canonical value bytes");
    } else {
        check(std::get<DocumentError>(digest).code == DocumentErrorCode::provider_unavailable,
              "canonical hash requires SHA-256");
    }
    ddm::ReadLimits limits;
    limits.max_canonical_work = 12;
    const auto bounded = std::get<DocumentReader>(DocumentReader::open_memory(encoded, limits));
    check(std::holds_alternative<std::vector<B>>(bounded.canonical_bytes(short_uint)) &&
          std::get<DocumentError>(bounded.canonical_compare(short_uint, padded_uint)).code ==
              DocumentErrorCode::resource_limit,
          "comparison shares one work budget across both canonical values");

}

void test_persistent_delta(const std::filesystem::path& path) {
    constexpr auto base = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01,
        0x01, 0x00, 0x15, 0x00, 0x01, 0x01, 0x03, 0x01, 0x61, 0x01, 0x01, 0x01,
        0x14,
    });
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x0d, 0x00, 0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x11, 0x00, 0x00, 0x0b, 0x01, 0x19, 0x19, 0xff, 0x70, 0x9b,
        0xf9, 0x4a, 0x89, 0x53, 0x2f, 0x5b, 0x3e, 0x25, 0x42, 0x37, 0x9d, 0x2a,
        0xc3, 0x72, 0x55, 0xc2, 0x28, 0x5c, 0x11, 0xe9, 0x88, 0x96, 0xed, 0x9c,
        0x8c, 0x64, 0x8f, 0x3f, 0xd4, 0x53, 0x44, 0x4d, 0x93, 0x48, 0x8a, 0xc6,
        0x92, 0x73, 0x5e, 0x62, 0x82, 0x2b, 0xba, 0x90, 0xc4, 0x82, 0xf9, 0x86,
        0x74, 0x36, 0x6b, 0x03, 0x49, 0xdd, 0x73, 0x7b, 0x59, 0xdf, 0xa5, 0xf5,
        0x64, 0x18, 0x01, 0x01, 0x15,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto snapshot = std::as_bytes(std::span{base});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    check(!reader.validate_all() && reader.delta_info()->base_bytes == base.size(), "read persisted delta");
    const auto edit = std::get<std::optional<ddm::StoredDeltaEdit>>(reader.delta_edit(0));
    check(edit && edit->offset == 24 && edit->remove_bytes == 1 && edit->inserted == std::vector{B{21}},
          "read delta edit");
    const std::array edits{ddm::DeltaEdit{edit->offset, edit->remove_bytes, edit->inserted}};
    const auto encoded = std::get<std::vector<B>>(ddm::encode_delta_document(*reader.delta_info(), edits, 255));
    check(encoded == std::vector(input.begin(), input.end()), "write independently framed delta");
    auto target = path;
    target += ".persistent-delta-test";
    std::filesystem::remove(target);
    if (ddm::aes_gcm_available()) {
        check(!ddm::apply_delta_document(snapshot, reader, target), "publish stored delta target");
        {
            const auto updated = std::get<DocumentReader>(DocumentReader::open_file(target));
            const auto age = std::get<std::optional<ddm::FieldValue>>(updated.field(1));
            check(age && age->bytes == std::vector{B{21}}, "read reconstructed target");
        }
        std::filesystem::remove(target);
        bytes[53] ^= 1;  // First byte of the target digest.
        const auto bad_digest = std::get<DocumentReader>(DocumentReader::open_memory(input));
        const auto error = ddm::apply_delta_document(snapshot, bad_digest, target);
        check(error && error->code == DocumentErrorCode::integrity_failure &&
                  !std::filesystem::exists(target), "reject mismatching target digest");
    }
    bytes[86] = 2;  // Removal would extend beyond the last byte of the base.
    check(std::get<DocumentError>(DocumentReader::open_memory(input)).code ==
              DocumentErrorCode::invalid_structure, "reject invalid stored delta bounds");
}

void test_unused_type_descriptors() {
    const auto expect = [](const auto& bytes, std::uint64_t offset, std::optional<std::uint64_t> id) {
        const auto opened = DocumentReader::open_memory(std::as_bytes(std::span{bytes}));
        const auto error = std::get<DocumentReader>(opened).validate_all();
        check(error && error->code == DocumentErrorCode::unsupported_feature &&
                  error->offset == offset && error->field_id == id, "reject an unused unsupported type");
    };
    constexpr auto sequence = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 17, 0, 0,
        1, 0, 0xff,
    });
    expect(sequence, 19, std::nullopt);
    constexpr auto schema = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 0, 2, 0, 1, 1, 1, 1, 1, 1, 17, 0, 0,
        5, 0, 7, 1, 1, 3, 4, 4,
    });
    expect(schema, 23, 3);
    constexpr auto fields = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 21, 0,
        1, 5, 0xff, 1, 'x', 0,
    });
    expect(fields, 18, 5);
}

void test_dynamic_and_opaque() {
    auto bytes = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 25, 0,
        2, 1, 0x1b, 1, 0x64, 2, 0x1a, 1, 0x78,
        2, 1, 2, 3, 0x2a, 2, 2, 0xaa, 0xbb,
    });
    const auto input = std::as_bytes(std::span{bytes});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    check(!reader.validate_all(), "validate dynamic and opaque fields");
    const auto dynamic = std::get<std::optional<ddm::FieldValue>>(reader.field(1));
    check(dynamic && dynamic->type == ddm::ValueType::unsigned_integer &&
              dynamic->bytes == std::vector{B{42}}, "resolve dynamic discriminator");
    const auto opaque = std::get<std::optional<ddm::FieldValue>>(reader.field(2));
    check(opaque && opaque->type == ddm::ValueType::opaque &&
              opaque->bytes == std::vector{B{0xaa}, B{0xbb}}, "preserve opaque field");
    check(std::get<DocumentError>(reader.canonical_bytes(*opaque)).code ==
              DocumentErrorCode::unsupported_feature, "opaque type has no canonical bytes");
    bytes[28] = 0x1b;
    const auto error = std::get<DocumentReader>(DocumentReader::open_memory(input)).validate_all();
    check(error && error->code == DocumentErrorCode::unsupported_feature && error->offset == 28,
          "reject recursive dynamic discriminator");
}

void test_general_sequence_writer() {
    constexpr std::array a{B{0x41}};
    constexpr std::array bc{B{0x42}, B{0x43}};
    constexpr ddm::MetadataWidths widths{1, 1, 2, 1, 2};
    const std::array values{ddm::RecordValueInput{ddm::ValueType::string, a},
                            ddm::RecordValueInput{ddm::ValueType::string, bc},
                            ddm::RecordValueInput{ddm::ValueType::string, bc}};
    for (const auto layout : {ddm::SequenceLayout::adaptive, ddm::SequenceLayout::variable,
                              ddm::SequenceLayout::run_length, ddm::SequenceLayout::dictionary}) {
        const auto bytes = std::get<std::vector<B>>(ddm::encode_sequence(
            ddm::Profile::packed, layout, ddm::ValueType::string, values, widths));
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
        check(!reader.validate_all(), "validate encoded homogeneous sequence");
        const auto item = std::get<std::optional<ddm::FieldValue>>(reader.at(2));
        check(item && item->bytes == std::vector(bc.begin(), bc.end()), "read encoded homogeneous item");
    }
    const std::array nullable{values[0], ddm::RecordValueInput{ddm::ValueType::null, {}}, values[1]};
    const auto bytes = std::get<std::vector<B>>(ddm::encode_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::offsets, ddm::ValueType::string, nullable, widths));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    const auto item = std::get<std::optional<ddm::FieldValue>>(reader.at(1));
    check(item && item->type == ddm::ValueType::null, "write nullable offset sequence");
}

void test_schema_capacity() {
    constexpr std::array abc{B{0x41}, B{0x42}, B{0x43}};
    const std::array fields{ddm::SchemaFieldInput{1, ddm::ValueType::string, 2, false, false, {}, true}};
    const std::array values{std::optional{ddm::RecordValueInput{ddm::ValueType::string, abc}}};
    const std::array records{ddm::RecordInput{values}};
    auto bytes = std::get<std::vector<B>>(ddm::encode_schema_records(
        {1, 1}, fields, records, ddm::SchemaLayout::capacity, {1, 1, 1, 1, 1}));
    constexpr std::array<unsigned char, 35> expected{
        0x44, 0x44, 0x4d, 0, 1, 1, 2, 0, 1, 1, 1, 1, 1, 1, 17, 0,
        0, 9, 1, 1, 1, 1, 1, 5, 2, 1, 8, 1, 3, 0, 0, 0, 0x41, 0x42, 0x43,
    };
    check(std::ranges::equal(bytes, std::as_bytes(std::span{expected})), "encode independent overflow fixture");
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    const auto value = std::get<std::optional<ddm::FieldValue>>(reader.record_field(0, 1));
    check(value && value->bytes == std::vector(abc.begin(), abc.end()), "read overflow value");
    bytes[30] = B{1};
    const auto failure = std::get<DocumentReader>(DocumentReader::open_memory(bytes)).validate_all();
    check(failure && failure->code == DocumentErrorCode::invalid_structure &&
          failure->offset == 30, "detect nonzero slot padding");
}

void test_standard_mutation() {
    constexpr std::array value{B{21}};
    const std::array edits{ddm::FieldMutation{1, std::nullopt},
                           ddm::FieldMutation{2, std::span<const B>(value)}};
    const auto changed = std::get<std::vector<B>>(ddm::mutate_standard_fields(fixture, edits));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(changed));
    check(reader.version() == ddm::FormatVersion{1, 0} && reader.info().entry_count == 2 &&
          reader.field_definition(1) && !reader.validate_all(), "preserve legacy framing and removed declarations");
    check(!std::get<std::optional<ddm::FieldValue>>(reader.field(1)) &&
          std::get<std::optional<ddm::FieldValue>>(reader.field(2))->bytes == std::vector{B{21}},
          "apply a batch without removing registry metadata");
    const auto restore = std::get<std::vector<B>>(ddm::mutate_standard_fields(
        changed, std::array{ddm::FieldMutation{1, std::span<const B>(fixture).subspan(47, 3)}}));
    const auto restored = std::get<DocumentReader>(DocumentReader::open_memory(restore));
    check(restored.info().entry_count == 3 && !restored.validate_all(), "insert a declared absent field");
    check(std::get<DocumentError>(ddm::mutate_standard_fields(
          fixture, std::array{ddm::FieldMutation{100, std::span<const B>(value)}})).code ==
          DocumentErrorCode::invalid_structure, "refuse an undeclared mutation");

    const std::array feature{ddm::FeatureEnvelope{513, false, {B{0xaa}, B{0xbb}}}};
    const std::array fields{ddm::StandardField{1, "name", ddm::ValueType::string, value}};
    const auto extended = std::get<std::vector<B>>(ddm::encode_standard_fields_v1_1(fields, feature));
    const auto empty = std::get<std::vector<B>>(ddm::mutate_standard_fields(
        extended, std::array{ddm::FieldMutation{1, std::span<const B>{}}}));
    const auto updated = std::get<DocumentReader>(DocumentReader::open_memory(empty));
    check(updated.features()[0].payload == feature[0].payload &&
          std::get<std::optional<ddm::FieldValue>>(updated.field(1))->bytes.empty(),
          "preserve opaque envelopes and distinguish empty payload from absence");
}

void test_standard_registry_edits() {
    constexpr std::array value{B{17}};
    const std::array additions{ddm::FieldDefinition{9, "new", ddm::ValueType::unsigned_integer}};
    const std::array renames{ddm::FieldRename{2, "years"}};
    const std::array changes{ddm::FieldMutation{9, std::span<const B>{value}}};
    const auto edited = std::get<std::vector<B>>(
        ddm::edit_standard_fields(fixture, additions, renames, changes));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(edited));
    check(reader.version() == ddm::FormatVersion{1, 0} && !reader.validate_all() &&
          reader.field_definition(2)->name == "years" &&
          reader.field_definition(2)->type_id == static_cast<unsigned>(ddm::ValueType::unsigned_integer) &&
          reader.field_registry().back().id == 9 &&
          std::get<std::optional<ddm::FieldValue>>(reader.field(9))->bytes == std::vector(value.begin(), value.end()),
          "rename and declare stable IDs in an atomic batch with root changes");
    check(std::get<DocumentError>(ddm::edit_standard_fields(
        fixture, std::array{ddm::FieldDefinition{2, "new", ddm::ValueType::string}}, {}, {})).field_id == 2,
        "reject reuse of an existing ID");
    const auto repeated = std::array{renames[0], renames[0]};
    check(std::get<DocumentError>(ddm::edit_standard_fields(fixture, additions, repeated, changes)).code ==
          DocumentErrorCode::invalid_structure, "reject multiple renames for the same ID");
    check(std::get<DocumentError>(ddm::edit_standard_fields(
        fixture, std::array{ddm::FieldDefinition{256, "wide", ddm::ValueType::bytes}}, {}, {})).code ==
        DocumentErrorCode::invalid_width, "preserve the source ID width");
    const std::array opaque_feature{ddm::FeatureEnvelope{513, false, {B{0xaa}, B{0xbb}}}};
    constexpr std::array nested{B{1}, B{9}, B{1}, B{17}};
    const std::array registry{ddm::FieldDefinition{1, "record", ddm::ValueType::record}, additions[0]};
    const auto source = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        registry, std::array{ddm::FieldInput{1, nested}}, {1, 1, 1, 1, 1}, opaque_feature));
    const auto renamed = std::get<std::vector<B>>(
        ddm::edit_standard_fields(source, {}, std::array{ddm::FieldRename{9, "member"}}, {}));
    const auto extended = std::get<DocumentReader>(DocumentReader::open_memory(renamed));
    const auto record = std::get<std::optional<ddm::FieldValue>>(extended.field(1));
    check(record && std::ranges::equal(record->bytes, nested) && extended.field_definition(9)->name == "member" &&
          extended.features()[0].payload == opaque_feature[0].payload && !extended.validate_all(),
          "preserve opaque features and nested wire IDs when renaming");
}

void test_nested_standard_edit() {
    // A dynamic root RECORD contains a RECORD and an unrelated UINT.
    constexpr std::array root{B{0x10}, B{2}, B{2}, B{4}, B{1}, B{3}, B{1}, B{'x'},
                              B{4}, B{1}, B{42}};
    constexpr std::array registry{
        ddm::FieldDefinition{1, "root", ddm::ValueType::dynamic},
        ddm::FieldDefinition{2, "detail", ddm::ValueType::record},
        ddm::FieldDefinition{3, "text", ddm::ValueType::string},
        ddm::FieldDefinition{4, "other", ddm::ValueType::unsigned_integer},
    };
    const auto source = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        registry, std::array{ddm::FieldInput{1, root}}, {1, 1, 1, 1, 1}));
    constexpr std::array<std::uint64_t, 3> path{1, 2, 3};
    constexpr std::array replacement{B{'y'}, B{'e'}, B{'s'}};
    const auto changed = std::get<std::vector<B>>(ddm::replace_standard_record_field(source, path, replacement));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(changed));
    constexpr std::array expected{B{2}, B{2}, B{6}, B{1}, B{3}, B{3}, B{'y'}, B{'e'}, B{'s'},
                                  B{4}, B{1}, B{42}};
    const auto updated = std::get<std::optional<ddm::FieldValue>>(reader.field(1));
    check(!reader.validate_all() && updated && updated->type == ddm::ValueType::record &&
          std::ranges::equal(updated->bytes, expected), "update nested lengths and preserve untouched members");
    constexpr std::array<std::uint64_t, 3> missing{1, 2, 4};
    const auto absent = ddm::replace_standard_record_field(source, missing, replacement);
    check(std::get<DocumentError>(absent).field_id == 4, "require the selected nested field to exist");
    constexpr std::array invalid{B{0xff}};
    check(std::get<DocumentError>(ddm::replace_standard_record_field(source, path, invalid)).code ==
          DocumentErrorCode::invalid_utf8, "reject invalid replacement data");
    const std::vector<B> oversized(253, B{'z'});
    check(std::get<DocumentError>(ddm::replace_standard_record_field(source, path, oversized)).code ==
          DocumentErrorCode::invalid_width, "reject length width overflow in an ancestor");
}

void test_standard_width_reencoding() {
    // RECORD fields are registry-typed. Only the DYNAMIC member carries TYPE.
    constexpr auto nested = std::to_array<unsigned char>({
        2, 2, 5, 7, 1, 1, 1, 0xff, 3, 4, 1, 3, 1, 42,
    });
    constexpr std::array registry{
        ddm::FieldDefinition{1, "record", ddm::ValueType::record},
        ddm::FieldDefinition{2, "amount", ddm::ValueType::dynamic},
        ddm::FieldDefinition{3, "items", ddm::ValueType::list},
    };
    const auto source = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        registry, std::array{ddm::FieldInput{1, std::as_bytes(std::span{nested})}}, {1, 1, 1, 1, 1}));
    constexpr ddm::MetadataWidths widths{2, 2, 3, 2, 2};
    const auto wide = std::get<std::vector<B>>(ddm::reencode_standard_fields(source, widths));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(wide));
    constexpr auto expected = std::to_array<unsigned char>({
        2, 0, 0,
        2, 0, 10, 0, 0, 7, 0, 1, 0, 0, 1, 1, 0, 0, 0xff,
        3, 0, 9, 0, 0, 1, 0, 0, 3, 0, 1, 0, 0, 42,
    });
    const auto record = std::get<std::optional<ddm::FieldValue>>(reader.field(1));
    check(record && std::ranges::equal(record->bytes, std::as_bytes(std::span{expected})),
          "rewrite nested IDs, lengths and dynamic type tags using their target widths");
    check(std::get<std::vector<B>>(ddm::reencode_standard_fields(wide, {1, 1, 1, 1, 1})) == source,
          "widen and narrow without changing the encoded logical payloads");
    check(std::get<DocumentError>(ddm::reencode_standard_fields(source, widths, 8)).code ==
          DocumentErrorCode::resource_limit, "bound output and intermediate payloads");
    const std::array opaque{ddm::FeatureEnvelope{513, false, {B{0xaa}}}};
    const auto extended = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        registry, std::array{ddm::FieldInput{1, std::as_bytes(std::span{nested})}}, {1, 1, 1, 1, 1}, opaque));
    check(std::get<DocumentError>(ddm::reencode_standard_fields(extended, widths)).code ==
          DocumentErrorCode::unsupported_feature, "protect unknown width-dependent metadata");
    check(std::get<std::vector<B>>(ddm::reencode_standard_fields(extended, {1, 1, 1, 1, 1})) == extended,
          "retain optional features in unchanged context");
}

void test_feature_envelopes_and_repack() {
    const std::array extra{ddm::FeatureEnvelope{600, false, {B{0xde}, B{0xad}}}};
    const auto check_optional = [&](std::span<const B> encoded, const char* label) {
        const auto opened = DocumentReader::open_memory(encoded);
        check(std::holds_alternative<DocumentReader>(opened), label);
        const auto& reader = std::get<DocumentReader>(opened);
        check(!reader.validate_all(), label);
        const auto feats = reader.features();
        check(feats.size() == 1 && feats[0].id == 600 && !feats[0].required &&
                  feats[0].payload == std::vector{B{0xde}, B{0xad}},
              label);
    };

    const std::array sections{ddm::ContainerSection{1, 1, true, fixture}};
    check_optional(std::get<std::vector<B>>(ddm::encode_container(sections, 64 * 1024, {}, extra)),
                   "preserve optional envelope in encode_container");

    const std::array defs{ddm::FieldDefinition{1, "v", ddm::ValueType::unsigned_integer}};
    constexpr std::array one{B{7}};
    const std::array finputs{ddm::FieldInput{1, one}};
    const std::array cfields{ddm::ContainerFieldSection{2, true, defs, finputs, {1, 1, 1, 1, 1}}};
    check_optional(
        std::get<std::vector<B>>(ddm::encode_container_with_fields(sections, cfields, 64 * 1024, {}, extra)),
        "preserve optional envelope in encode_container_with_fields");

    const std::array seq_vals{
        ddm::RecordValueInput{ddm::ValueType::string, std::as_bytes(std::span{"aa", 2})},
        ddm::RecordValueInput{ddm::ValueType::string, std::as_bytes(std::span{"aa", 2})},
    };
    const auto list_doc = std::get<std::vector<B>>(ddm::encode_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::variable, ddm::ValueType::string,
        seq_vals, {1, 1, 1, 1, 1}, 64 * 1024, extra));
    check_optional(list_doc, "preserve optional envelope in encode_sequence");

    check_optional(std::get<std::vector<B>>(ddm::encode_standard_mixed(
                       fixture, list_doc, 64 * 1024, {}, extra)),
                   "preserve optional envelope in encode_standard_mixed");

    constexpr std::array reg_record{B{1}, B{1}, B{1}, B{5}};
    const std::array reg_vals{
        ddm::RecordValueInput{ddm::ValueType::record, reg_record},
    };
    const auto reg_seq = std::get<std::vector<B>>(ddm::encode_registered_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::variable, ddm::ValueType::record,
        reg_vals, defs, {1, 1, 1, 1, 1}, 64 * 1024, extra));
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(reg_seq));
        check(!reader.validate_all() && reader.features().size() == 2 &&
                  reader.features()[0].id == 1 && reader.features()[1].id == 600,
              "preserve list registry and extra optional envelope together");
    }

    const std::array schema_defs{ddm::SchemaFieldInput{1, ddm::ValueType::unsigned_integer, 1, false, false}};
    const std::array schema_row{std::optional{ddm::RecordValueInput{ddm::ValueType::unsigned_integer, one}}};
    const std::array schema_rows{ddm::RecordInput{schema_row}};
    check_optional(std::get<std::vector<B>>(ddm::encode_schema_records(
                       {11, 1}, schema_defs, schema_rows, ddm::SchemaLayout::inline_fields,
                       {1, 1, 1, 1, 1}, 64 * 1024, extra)),
                   "preserve optional envelope in encode_schema_records");

    const std::array uint_vals{std::uint64_t{10}, std::uint64_t{20}};
    const auto packed_uint = std::get<ddm::EncodedPackedUInt>(
        ddm::encode_packed_uint(uint_vals, 64 * 1024, extra));
    check_optional(packed_uint.bytes, "preserve optional envelope in encode_packed_uint");

    const std::array chunks{ddm::BlobCodecChunk{one, ddm::CompressionCodec::none}};
    check_optional(std::get<std::vector<B>>(ddm::encode_blob_with_codecs(chunks, 64 * 1024, extra)),
                   "preserve optional envelope in encode_blob_with_codecs");

    {
        const ddm::Sha256Digest digest{B{1}};
        const ddm::DeltaInfo dinfo{fixture.size(), fixture.size(), digest, digest};
        check_optional(std::get<std::vector<B>>(ddm::encode_delta_document(dinfo, {}, 64 * 1024, extra)),
                       "preserve optional envelope in encode_delta_document");
    }

    // Repack sequence preserves optional envelopes and list_registry_feature.
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(list_doc));
        const auto repacked = std::get<std::vector<B>>(
            ddm::repack_sequence(reader, ddm::Profile::packed, ddm::SequenceLayout::dictionary));
        check_optional(repacked, "repack_sequence preserves optional envelope across profiles");
    }
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(reg_seq));
        const auto repacked = std::get<std::vector<B>>(
            ddm::repack_sequence(reader, ddm::Profile::packed, ddm::SequenceLayout::fixed));
        const auto packed_reader = std::get<DocumentReader>(DocumentReader::open_memory(repacked));
        check(!packed_reader.validate_all() && packed_reader.features().size() == 2 &&
                  packed_reader.features()[0].id == 1 && packed_reader.features()[1].id == 600,
              "repack_sequence preserves list_registry_feature and extra optional envelope");
    }
    {
        constexpr ddm::TypeRegistryIdentity catalog{{B{1}}, 1};
        const std::array types{
            ddm::TypeDefinition{0x0100, {B{2}}, 1, ddm::ValueType::unsigned_integer, "ns", "custom_u"}};
        const auto type_reg = std::get<ddm::FeatureEnvelope>(ddm::encode_type_registry(catalog, types));
        const std::array typed_feats{type_reg, extra[0]};
        const std::array typed_vals{ddm::RecordValueInput{ddm::ValueType::unsigned_integer, one}};
        const auto typed_list = std::get<std::vector<B>>(ddm::encode_sequence(
            ddm::Profile::standard, ddm::SequenceLayout::variable, ddm::ValueType::unsigned_integer,
            typed_vals, {1, 2, 1, 1, 1}, 64 * 1024, typed_feats));
        const auto typed_reader = std::get<DocumentReader>(DocumentReader::open_memory(typed_list));
        const auto std_repack = ddm::repack_sequence(
            typed_reader, ddm::Profile::standard, ddm::SequenceLayout::variable);
        check(std::holds_alternative<std::vector<B>>(std_repack),
              "repack_sequence keeps type_registry_feature within StandardDDM");
        const auto bad_repack = ddm::repack_sequence(
            typed_reader, ddm::Profile::packed, ddm::SequenceLayout::fixed);
        check(std::get<DocumentError>(bad_repack).code == DocumentErrorCode::unsupported_feature,
              "repack_sequence rejects type_registry_feature when targeting PackedDDM");
    }

    // Negative feature envelope checks.
    const std::array zero_id{ddm::FeatureEnvelope{0, false, {}}};
    check(std::get<DocumentError>(ddm::encode_container(sections, 64 * 1024, {}, zero_id)).code ==
              DocumentErrorCode::invalid_structure,
          "reject zero feature ID in container");
    const std::array dup_id{extra[0], extra[0]};
    check(std::get<DocumentError>(ddm::encode_packed_uint(uint_vals, 64 * 1024, dup_id)).code ==
              DocumentErrorCode::invalid_structure,
          "reject duplicate feature IDs");
    const std::array reg_collision{ddm::FeatureEnvelope{1, false, {B{1}}}};
    check(std::get<DocumentError>(ddm::encode_registered_sequence(
                                      ddm::Profile::standard, ddm::SequenceLayout::variable,
                                      ddm::ValueType::record, reg_vals, defs, {1, 1, 1, 1, 1},
                                      64 * 1024, reg_collision))
                  .code == DocumentErrorCode::invalid_structure,
          "reject duplicate list_registry feature ID");
    std::vector<B> oversized(65530, B{0x55});
    const std::array too_big{ddm::FeatureEnvelope{601, false, oversized}};
    check(std::get<DocumentError>(ddm::encode_container(sections, 128 * 1024, {}, too_big)).code ==
              DocumentErrorCode::resource_limit,
          "reject header exceeding 65535 bytes");
}

void test_width_planning_and_boundaries() {
    // Verify independent boundary transitions across 1..8 byte widths.
    const std::array<std::pair<std::uint64_t, std::size_t>, 16> bounds{{
        {0ULL, 1}, {1ULL, 1}, {255ULL, 1}, {256ULL, 2},
        {65535ULL, 2}, {65536ULL, 3}, {16777215ULL, 3}, {16777216ULL, 4},
        {4294967295ULL, 4}, {4294967296ULL, 5},
        {(1ULL << 40) - 1, 5}, {1ULL << 40, 6},
        {(1ULL << 48) - 1, 6}, {1ULL << 48, 7},
        {(1ULL << 56) - 1, 7}, {std::numeric_limits<std::uint64_t>::max(), 8},
    }};
    for (const auto& [value, expected_width] : bounds) {
        const auto w = ddm::plan_minimal_widths(ddm::MetadataMaxima{value, value, value, value, value, 0});
        check(w.id == expected_width && w.type == expected_width && w.length == expected_width &&
                  w.reference == expected_width && w.offset == expected_width,
              "plan_minimal_widths matches exact byte boundary");
        const auto count_only = ddm::plan_minimal_widths(ddm::MetadataMaxima{1, 1, 1, 1, 1, value});
        check(count_only.id == 1 && count_only.length == expected_width,
              "max_count governs length_width independently");
    }

    // StandardDDM field length boundary 255 -> 256 and 65535 -> 65536.
    const std::array std_defs{
        ddm::FieldDefinition{1, "text", ddm::ValueType::string},
        ddm::FieldDefinition{2, "blob", ddm::ValueType::bytes},
    };
    constexpr std::array one_byte{B{0x41}};
    const auto base_std = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        std_defs, std::array{ddm::FieldInput{1, one_byte}}, {1, 1, 1, 1, 1}));

    const std::vector<B> str_255(255, B{'a'});
    const std::array mut_255{ddm::FieldMutation{1, str_255}};
    const auto plan_255 = std::get<ddm::WidthPlanOutcome>(ddm::plan_standard_fields_widths(
        base_std, {}, {}, mut_255, ddm::WidthGrowthPolicy::reencode));
    check(plan_255.action == ddm::WidthPlanAction::unchanged && !plan_255.length_widened &&
              plan_255.planned_widths.length == 1,
          "255-byte string stays unchanged at length_width=1");

    const std::vector<B> str_256(256, B{'a'});
    const std::array mut_256{ddm::FieldMutation{1, str_256}};
    const auto plan_256 = std::get<ddm::WidthPlanOutcome>(ddm::plan_standard_fields_widths(
        base_std, {}, {}, mut_256, ddm::WidthGrowthPolicy::reencode));
    check(plan_256.action == ddm::WidthPlanAction::reencode && plan_256.length_widened &&
              !plan_256.id_widened && !plan_256.type_widened && plan_256.planned_widths.length == 2,
          "256-byte string triggers independent length_width=2 plan");
    const auto reject_256 = std::get<ddm::WidthPlanOutcome>(ddm::plan_standard_fields_widths(
        base_std, {}, {}, mut_256, ddm::WidthGrowthPolicy::reject));
    check(reject_256.action == ddm::WidthPlanAction::reject && reject_256.reason &&
              reject_256.reason->code == DocumentErrorCode::invalid_width,
          "reject policy exposes WidthPlanAction::reject with invalid_width");

    const std::vector<B> bytes_65536(65536, B{0x11});
    const std::array mut_65536{ddm::FieldMutation{2, bytes_65536}};
    const auto plan_65536 = std::get<ddm::WidthPlanOutcome>(ddm::plan_standard_fields_widths(
        base_std, {}, {}, mut_65536, ddm::WidthGrowthPolicy::reencode));
    check(plan_65536.action == ddm::WidthPlanAction::reencode && plan_65536.length_widened &&
              plan_65536.planned_widths.length == 3,
          "65536-byte payload plans length_width=3");

    // Fixed-point nested cascade: widening id_width expands nested RECORD past 255 -> widens length_width.
    {
        const std::array cascade_defs{
            ddm::FieldDefinition{1, "outer", ddm::ValueType::record},
            ddm::FieldDefinition{2, "pad", ddm::ValueType::bytes},
            ddm::FieldDefinition{3, "tag", ddm::ValueType::unsigned_integer},
        };
        // Record with 2 members: id=2 (len 248 -> 1+1+248=250) + id=3 (len 1 -> 1+1+1=3), count=1B => 254B total (fits 1B len!).
        // Widening id_width 1->2 (via declaring field id 256) grows outer record by 2 bytes -> 256B -> forces length_width=2!
        std::vector<B> rec{B{2}, B{2}, B{248}};
        rec.insert(rec.end(), 248, B{0x55});
        rec.insert(rec.end(), {B{3}, B{1}, B{9}});
        check(rec.size() == 254, "construct 254-byte nested record");
        const auto rec_doc = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
            cascade_defs, std::array{ddm::FieldInput{1, rec}}, {1, 1, 1, 1, 1}));
        const std::array new_decl{ddm::FieldDefinition{256, "wide", ddm::ValueType::unsigned_integer}};
        const auto cascade = std::get<ddm::WidthPlanOutcome>(ddm::plan_standard_fields_widths(
            rec_doc, new_decl, {}, {}, ddm::WidthGrowthPolicy::reencode));
        check(cascade.action == ddm::WidthPlanAction::reencode && cascade.id_widened &&
                  cascade.length_widened && cascade.planned_widths.id == 2 &&
                  cascade.planned_widths.length == 2,
              "fixed-point iteration catches length overflow triggered by id widening");
    }

    // Opaque feature envelope or opaque value blocks widening in planner.
    {
        const std::array opaque_feat{ddm::FeatureEnvelope{620, false, {B{1}}}};
        const auto feat_doc = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
            std_defs, std::array{ddm::FieldInput{1, one_byte}}, {1, 1, 1, 1, 1}, opaque_feat));
        const auto blocked = std::get<ddm::WidthPlanOutcome>(ddm::plan_standard_fields_widths(
            feat_doc, {}, {}, mut_256, ddm::WidthGrowthPolicy::reencode));
        check(blocked.action == ddm::WidthPlanAction::reject && blocked.reason &&
                  blocked.reason->code == DocumentErrorCode::unsupported_feature,
              "planner rejects widening when opaque optional FeatureEnvelope exists");

        const std::array opaque_defs{
            ddm::FieldDefinition{1, "opaque", ddm::ValueType::opaque},
            ddm::FieldDefinition{2, "text", ddm::ValueType::string},
        };
        const auto opq_doc = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
            opaque_defs, std::array{ddm::FieldInput{1, one_byte}}, {1, 1, 1, 1, 1}));
        const auto opq_blocked = std::get<ddm::WidthPlanOutcome>(ddm::plan_standard_fields_widths(
            opq_doc, {}, {}, std::array{ddm::FieldMutation{2, str_256}}, ddm::WidthGrowthPolicy::reencode));
        check(opq_blocked.action == ddm::WidthPlanAction::reject && opq_blocked.reason &&
                  opq_blocked.reason->code == DocumentErrorCode::unsupported_feature,
              "planner rejects widening when ValueType::opaque exists");
    }

    // Container independent offset_width vs length_width vs id_width widening.
    {
        const std::vector<B> unit_sec(16, B{0xaa});
        std::vector<ddm::ContainerSection> small_sections;
        for (std::uint64_t i = 1; i <= 18; ++i) {
            small_sections.push_back({i, 255, false, unit_sec});
        }
        const auto offset_plan = std::get<ddm::WidthPlanOutcome>(ddm::plan_container_widths(
            small_sections, {}, std::nullopt, ddm::WidthGrowthPolicy::reencode));
        check(offset_plan.action == ddm::WidthPlanAction::reencode && offset_plan.offset_widened &&
                  !offset_plan.length_widened && !offset_plan.id_widened &&
                  offset_plan.planned_widths.offset == 2 && offset_plan.planned_widths.length == 1 &&
                  !offset_plan.affected_sections.empty(),
              "container widens offset_width=2 independently of length_width=1");
        const auto encoded_dir = std::get<std::vector<B>>(ddm::encode_container(small_sections));
        const auto dir_reader = std::get<DocumentReader>(DocumentReader::open_memory(encoded_dir));
        check(dir_reader.info().offset_width == 2 && dir_reader.info().length_width == 1 &&
                  encoded_dir.size() == offset_plan.total_bytes,
              "encode_container uses planned fixed-point widths and exact total bytes");

        const std::vector<B> big_sec(65536, B{0xbb});
        const std::array big_one{ddm::ContainerSection{256, 255, false, big_sec}};
        const auto big_plan_one = std::get<ddm::WidthPlanOutcome>(ddm::plan_container_widths(
            big_one, {}, std::nullopt, ddm::WidthGrowthPolicy::reencode));
        check(big_plan_one.planned_widths.id == 2 && big_plan_one.planned_widths.length == 3 &&
                  big_plan_one.planned_widths.offset == 1,
              "single large section keeps offset_width=1 while length_width=3");

        const std::array big_two{ddm::ContainerSection{256, 255, false, big_sec},
                                 ddm::ContainerSection{257, 255, false, unit_sec}};
        const auto big_plan = std::get<ddm::WidthPlanOutcome>(ddm::plan_container_widths(
            big_two, {}, std::nullopt, ddm::WidthGrowthPolicy::reencode));
        check(big_plan.planned_widths.id == 2 && big_plan.planned_widths.length == 3 &&
                  big_plan.planned_widths.offset == 3,
              "two-section container handles >65535 offset with id=2, len=3, offset=3");

        const auto rejected_plan = std::get<ddm::WidthPlanOutcome>(ddm::plan_container_widths(
            big_two, {}, ddm::MetadataWidths{1, 1, 1, 1, 1}, ddm::WidthGrowthPolicy::reject));
        check(rejected_plan.action == ddm::WidthPlanAction::reject && rejected_plan.reason &&
                  rejected_plan.reason->code == DocumentErrorCode::invalid_width,
              "container reject policy reports invalid_width when growth needed");
    }
}

void test_lazy_composite_and_streaming_canonical() {
    const auto push_u16 = [](std::vector<B>& out, std::uint16_t v) {
        out.push_back(static_cast<B>(v & 0xffu));
        out.push_back(static_cast<B>((v >> 8) & 0xffu));
    };
    const auto push_u32 = [](std::vector<B>& out, std::uint32_t v) {
        for (unsigned i = 0; i < 4; ++i) {
            out.push_back(static_cast<B>((v >> (i * 8u)) & 0xffu));
        }
    };
    const auto typed_item2 = [&](std::uint16_t type, std::span<const B> payload) {
        std::vector<B> out;
        push_u16(out, type);
        push_u16(out, static_cast<std::uint16_t>(payload.size()));
        out.insert(out.end(), payload.begin(), payload.end());
        return out;
    };
    const auto rec_field2 = [&](std::uint8_t id, std::span<const B> payload) {
        std::vector<B> out;
        out.push_back(static_cast<B>(id));
        push_u16(out, static_cast<std::uint16_t>(payload.size()));
        out.insert(out.end(), payload.begin(), payload.end());
        return out;
    };
    const auto make_seq2 = [&](std::span<const std::vector<B>> items, bool is_map = false) {
        std::vector<B> out;
        push_u16(out, static_cast<std::uint16_t>(is_map ? items.size() / 2 : items.size()));
        for (const auto& item : items) {
            out.insert(out.end(), item.begin(), item.end());
        }
        return out;
    };

    constexpr ddm::TypeRegistryIdentity catalog{{B{1}, B{2}}, 1};
    const std::array custom_types{
        ddm::TypeDefinition{0x0100, {B{9}}, 3, ddm::ValueType::unsigned_integer, "demo", "counter"},
    };
    const auto type_env = std::get<ddm::FeatureEnvelope>(ddm::encode_type_registry(catalog, custom_types));
    const std::array features{type_env};
    std::vector<std::string> extra_names;
    extra_names.reserve(24);
    std::vector<ddm::FieldDefinition> defs;
    defs.push_back({1, "root", ddm::ValueType::record});
    defs.push_back({2, "dyn", ddm::ValueType::dynamic});
    defs.push_back({3, "mp", ddm::ValueType::map});
    defs.push_back({4, "lst", ddm::ValueType::list});
    defs.push_back({5, "txt", ddm::ValueType::string});
    defs.push_back({6, "uni", ddm::ValueType::union_value});
    defs.push_back({7, "cu", static_cast<ddm::ValueType>(0x0100)});
    for (std::uint64_t fid = 8; fid <= 30; ++fid) {
        const auto& name = extra_names.emplace_back("u" + std::to_string(fid));
        defs.push_back({fid, name, ddm::ValueType::unsigned_integer});
    }

    const auto x_bytes = std::as_bytes(std::span{"x", 1});
    const auto y_bytes = std::as_bytes(std::span{"y", 1});
    const auto a_bytes = std::as_bytes(std::span{"a", 1});
    const auto b_bytes = std::as_bytes(std::span{"b", 1});
    const std::array inner_list_items{
        typed_item2(static_cast<std::uint16_t>(ddm::ValueType::string), x_bytes),
        typed_item2(static_cast<std::uint16_t>(ddm::ValueType::string), y_bytes),
    };
    const auto inner_list = make_seq2(inner_list_items);
    const std::array seven_bytes{B{7}};
    const std::array map_items{
        typed_item2(static_cast<std::uint16_t>(ddm::ValueType::string), b_bytes),
        typed_item2(static_cast<std::uint16_t>(ddm::ValueType::list), inner_list),
        typed_item2(static_cast<std::uint16_t>(ddm::ValueType::string), a_bytes),
        typed_item2(static_cast<std::uint16_t>(ddm::ValueType::unsigned_integer), seven_bytes),
    };
    const auto map_val = make_seq2(map_items, true);
    constexpr std::array bool_one{B{1}};
    constexpr std::array raw_ab{B{0xaa}, B{0xbb}};
    const std::array tuple_items{
        typed_item2(static_cast<std::uint16_t>(ddm::ValueType::boolean), bool_one),
        typed_item2(static_cast<std::uint16_t>(ddm::ValueType::bytes), raw_ab),
    };
    const auto tuple_val = make_seq2(tuple_items);
    const auto uni_val = typed_item2(static_cast<std::uint16_t>(ddm::ValueType::tuple), tuple_val);
    constexpr std::array cu_val{B{9}, B{0}};
    std::vector<B> dyn_list_payload;
    push_u16(dyn_list_payload, 0x0100);
    dyn_list_payload.insert(dyn_list_payload.end(), cu_val.begin(), cu_val.end());

    const std::array root_fields{
        rec_field2(6, uni_val),
        rec_field2(3, map_val),
        rec_field2(2, dyn_list_payload),
        rec_field2(5, std::as_bytes(std::span{"hello", 5})),
    };
    const auto root_bytes = make_seq2(root_fields);
    const auto doc = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        defs, std::array{ddm::FieldInput{1, root_bytes}}, {1, 2, 2, 1, 1}, features));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(doc));
    check(!reader.validate_all(), "validate lazy/streaming test fixture");

    // 1. Zero-copy borrowed views and bounds checks.
    const auto root_view = std::get<std::optional<ddm::FieldValueView>>(reader.field_view(1));
    check(root_view.has_value(), "load root field_view zero-copy");
    const auto root_span = root_view->payload.bytes();
    const ddm::BorrowedFieldValue root_borrowed{root_view->type, root_span};
    const auto within_root = [&](std::span<const B> s) {
        return !s.empty() && s.data() >= root_span.data() &&
               s.data() + s.size() <= root_span.data() + root_span.size();
    };
    const auto mv = std::get<std::optional<ddm::BorrowedFieldValue>>(reader.nested_field_view(root_borrowed, 3));
    check(mv && within_root(mv->bytes), "nested_field_view borrows zero-copy span inside parent");
    const auto me0 = std::get<std::optional<ddm::BorrowedMapEntry>>(reader.map_entry_view(*mv, 0));
    check(me0 && within_root(me0->key.bytes) && within_root(me0->value.bytes) &&
              std::ranges::equal(me0->key.bytes, b_bytes),
          "map_entry_view borrows key and composite value spans zero-copy");
    std::size_t pairs = 0;
    check(!reader.visit_map(*mv, [&](auto i, const auto& pair) {
        const auto direct = std::get<std::optional<ddm::BorrowedMapEntry>>(reader.map_entry_view(*mv, i));
        check(i == pairs++ && direct && pair.key.bytes.data() == direct->key.bytes.data() &&
                  pair.value.bytes.data() == direct->value.bytes.data(), "map visitor borrows both payloads");
        return true;
    }) && pairs == 2, "visit every map pair");
    const ddm::BorrowedFieldValue short_map{mv->type, mv->bytes.first(mv->bytes.size() - 1)};
    check(!reader.visit_map(short_map, [](auto, const auto&) { return false; }) &&
          reader.visit_map(short_map, [](auto, const auto&) { return true; }).has_value(),
          "early stop leaves truncated map tail unread");
    const auto elem1 = std::get<std::optional<ddm::BorrowedFieldValue>>(reader.nested_at_view(me0->value, 1));
    check(elem1 && within_root(elem1->bytes) && std::ranges::equal(elem1->bytes, y_bytes),
          "nested_at_view borrows list element span zero-copy");
    const auto cu_v = std::get<std::optional<ddm::BorrowedFieldValue>>(reader.nested_field_view(root_borrowed, 2));
    check(cu_v && static_cast<unsigned>(cu_v->type) == 0x0100 && std::ranges::equal(cu_v->bytes, cu_val),
          "nested_field_view unwraps dynamic custom scalar zero-copy");
    const auto uv = std::get<std::optional<ddm::BorrowedFieldValue>>(reader.nested_field_view(root_borrowed, 6));
    const auto u_tup = std::get<std::optional<ddm::BorrowedFieldValue>>(reader.nested_at_view(*uv, 0));
    const auto u_b = std::get<std::optional<ddm::BorrowedFieldValue>>(reader.nested_at_view(*u_tup, 1));
    check(u_b && within_root(u_b->bytes) && std::ranges::equal(u_b->bytes, raw_ab),
          "nested_at_view traverses union and tuple zero-copy");
    check(!std::get<std::optional<ddm::BorrowedFieldValue>>(reader.nested_field_view(root_borrowed, 99)),
          "absent nested field view returns nullopt");
    check(!std::get<std::optional<ddm::BorrowedFieldValue>>(reader.nested_at_view(me0->value, 99)),
          "out-of-bounds nested_at_view returns nullopt");
    check(!std::get<std::optional<ddm::BorrowedMapEntry>>(reader.map_entry_view(*mv, 99)),
          "out-of-bounds map_entry_view returns nullopt");
    check(std::get<DocumentError>(reader.nested_at_view(root_borrowed, 0)).code == DocumentErrorCode::invalid_structure &&
          std::get<DocumentError>(reader.nested_field_view(*mv, 1)).code == DocumentErrorCode::invalid_structure &&
          std::get<DocumentError>(reader.map_entry_view(root_borrowed, 0)).code == DocumentErrorCode::invalid_structure,
          "wrong container type fails cleanly in borrowed views");

    // Lazy skipping of unrequested invalid trailing element and early-stop traversal.
    const std::array bad_tail_items{
        typed_item2(static_cast<std::uint16_t>(ddm::ValueType::string), a_bytes),
        typed_item2(static_cast<std::uint16_t>(ddm::ValueType::string), std::array{B{0xff}}),
    };
    const auto bad_list = make_seq2(bad_tail_items);
    const ddm::BorrowedFieldValue bad_borrowed{ddm::ValueType::list, bad_list};
    check(std::ranges::equal(
              std::get<std::optional<ddm::BorrowedFieldValue>>(reader.nested_at_view(bad_borrowed, 0))->bytes, a_bytes),
          "nested_at_view returns index 0 without validating invalid element 1");
    check(std::get<DocumentError>(reader.nested_at_view(bad_borrowed, 1)).code == DocumentErrorCode::invalid_utf8,
          "nested_at_view rejects malformed requested element");

    // 2. Iterative composite traversal order, early stop, depth/node/cancellation limits.
    std::vector<std::uint64_t> visit_depths;
    std::vector<bool> map_flags;
    check(!reader.visit_composite_iterative(root_borrowed, [&](const ddm::CompositeNodeView& node) {
        visit_depths.push_back(node.depth);
        if (node.container_type == ddm::ValueType::map) {
            map_flags.push_back(node.is_map_key);
        }
        return true;
    }),
          "iterative traversal succeeds across mixed nested composites");
    check(visit_depths.front() == 0 && !visit_depths.empty() &&
              std::ranges::count(map_flags, true) == 2 && std::ranges::count(map_flags, false) == 2,
          "visit_composite_iterative tracks depth and map key/value flags");
    std::size_t stopped_count = 0;
    check(!reader.visit_composite_iterative(bad_borrowed, [&](const ddm::CompositeNodeView&) {
        ++stopped_count;
        return stopped_count < 2;
    }) && stopped_count == 2,
          "visit_composite_iterative stops cleanly before invalid sibling on early false");

    ddm::ReadLimits shallow_limits;
    shallow_limits.max_value_depth = 1;
    const auto shallow_reader = std::get<DocumentReader>(DocumentReader::open_memory(doc, shallow_limits));
    check(shallow_reader.visit_composite_iterative(root_borrowed, [](const ddm::CompositeNodeView&) { return true; })
              ->code == DocumentErrorCode::resource_limit,
          "visit_composite_iterative enforces max_value_depth");

    const auto node_ctx = ddm::OperationContext::create({.max_nodes = 2});
    ddm::ReadLimits node_limits;
    node_limits.context = node_ctx;
    const auto node_reader = std::get<DocumentReader>(DocumentReader::open_memory(doc, node_limits));
    check(node_reader.visit_composite_iterative(root_borrowed, [](const ddm::CompositeNodeView&) { return true; })
              ->code == DocumentErrorCode::resource_limit,
          "visit_composite_iterative enforces OperationLimits::max_nodes");

    const auto cancel_ctx = ddm::OperationContext::create();
    ddm::ReadLimits cancel_limits;
    cancel_limits.context = cancel_ctx;
    const auto cancel_reader = std::get<DocumentReader>(DocumentReader::open_memory(doc, cancel_limits));
    check(cancel_reader.visit_composite_iterative(root_borrowed, [&](const ddm::CompositeNodeView&) {
        cancel_ctx->cancel();
        return true;
    })->code == DocumentErrorCode::cancelled,
          "visit_composite_iterative observes mid-traversal cancellation");

    // 3. Streaming canonical parity across all scalar types, unsorted composites, and >8-item batched sorting.
    const auto stream_collect = [&](const DocumentReader& r, ddm::BorrowedFieldValue v) {
        std::vector<B> collected;
        const auto err = r.stream_canonical_bytes(v, [&](std::span<const B> chunk) {
            collected.insert(collected.end(), chunk.begin(), chunk.end());
            return true;
        });
        check(!err, "stream_canonical_bytes succeeds");
        return collected;
    };
    const auto assert_canonical_parity = [&](const ddm::FieldValue& fv, const char* label) {
        const auto expected = std::get<std::vector<B>>(reader.canonical_bytes(fv));
        const auto actual = stream_collect(reader, {fv.type, fv.bytes});
        check(actual == expected, label);
    };

    const float fneg0 = -0.0f;
    const float f1 = 1.5f;
    const std::uint32_t snan32 = 0x7f800001u;
    const double dneg0 = -0.0;
    const auto as_vec = [](auto val) {
        const auto bytes = std::as_bytes(std::span{&val, 1});
        return std::vector<B>(bytes.begin(), bytes.end());
    };
    assert_canonical_parity({ddm::ValueType::null, {}}, "canonical stream parity: null");
    assert_canonical_parity({ddm::ValueType::boolean, {B{1}}}, "canonical stream parity: bool");
    assert_canonical_parity({ddm::ValueType::integer, {B{0x80}, B{0xff}}}, "canonical stream parity: negative trimmed int");
    assert_canonical_parity({ddm::ValueType::integer, {B{0x7f}, B{0x00}, B{0x00}}}, "canonical stream parity: positive padded int");
    assert_canonical_parity({ddm::ValueType::unsigned_integer, {B{1}, B{0}, B{0}}}, "canonical stream parity: uint padded");
    assert_canonical_parity({ddm::ValueType::timestamp, {B{0x10}, B{0}}}, "canonical stream parity: timestamp");
    assert_canonical_parity({ddm::ValueType::duration, {B{0xff}, B{0xff}}}, "canonical stream parity: duration");
    assert_canonical_parity({ddm::ValueType::floating, as_vec(fneg0)}, "canonical stream parity: float32 -0.0");
    assert_canonical_parity({ddm::ValueType::floating, as_vec(f1)}, "canonical stream parity: float32 1.5");
    assert_canonical_parity({ddm::ValueType::floating, as_vec(snan32)}, "canonical stream parity: float32 NaN");
    assert_canonical_parity({ddm::ValueType::floating, as_vec(dneg0)}, "canonical stream parity: float64 -0.0");
    assert_canonical_parity({ddm::ValueType::decimal, {B{1}, B{0}, B{120}, B{2}, B{0}, B{0xfe}, B{0xff}}},
                            "canonical stream parity: decimal");
    assert_canonical_parity({ddm::ValueType::string, {B{'d'}, B{'d'}, B{'m'}}}, "canonical stream parity: string");
    assert_canonical_parity({ddm::ValueType::bytes, {B{0}, B{0xff}, B{1}}}, "canonical stream parity: bytes");
    assert_canonical_parity({static_cast<ddm::ValueType>(0x0100), {B{9}, B{0}}},
                            "canonical stream parity: custom scalar 0x0100");
    assert_canonical_parity(std::get<std::optional<ddm::FieldValue>>(reader.field(1)).value(),
                            "canonical stream parity: nested composite root");

    // Multi-batch (> 8 items) unsorted RECORD, SET, and MAP parity + late duplicate rejection.
    std::vector<std::vector<B>> many_rec_fields;
    std::vector<std::vector<B>> many_set_items;
    std::vector<std::vector<B>> many_map_items;
    for (int i = 20; i >= 1; --i) {
        const std::array val_b{static_cast<B>(i)};
        many_rec_fields.push_back(rec_field2(static_cast<std::uint8_t>(i + 7), val_b));
        const std::vector<B> key_bytes = i == 1 ? std::vector<B>{B{0}, B{1}} : std::vector<B>{static_cast<B>(i)};
        many_set_items.push_back(typed_item2(static_cast<std::uint16_t>(ddm::ValueType::unsigned_integer), key_bytes));
        many_map_items.push_back(typed_item2(static_cast<std::uint16_t>(ddm::ValueType::unsigned_integer), key_bytes));
        many_map_items.push_back(typed_item2(static_cast<std::uint16_t>(ddm::ValueType::list), inner_list));
    }
    const auto big_rec = make_seq2(many_rec_fields);
    const auto big_set = make_seq2(many_set_items);
    const auto big_map = make_seq2(many_map_items, true);
    assert_canonical_parity({ddm::ValueType::record, big_rec}, "canonical stream parity: 20-entry unsorted RECORD");
    assert_canonical_parity({ddm::ValueType::set, big_set}, "canonical stream parity: 20-entry unsorted SET");
    assert_canonical_parity({ddm::ValueType::map, big_map}, "canonical stream parity: 20-entry unsorted MAP");

    auto dup_set_items = many_set_items;
    dup_set_items[18] = typed_item2(static_cast<std::uint16_t>(ddm::ValueType::unsigned_integer), std::array{B{20}});
    const auto dup_set = make_seq2(dup_set_items);
    std::size_t dup_emitted = 0;
    const auto dup_err = reader.stream_canonical_bytes(
        ddm::BorrowedFieldValue{ddm::ValueType::set, dup_set},
        [&](std::span<const B>) { ++dup_emitted; return true; });
    check(dup_err && dup_err->code == DocumentErrorCode::invalid_structure && dup_emitted == 0,
          "multi-batch unsorted SET duplicate fails before streaming any bytes");

    std::size_t stream_stops = 0;
    check(!reader.stream_canonical_bytes(root_borrowed, [&](std::span<const B>) {
        ++stream_stops;
        return false;
    }) && stream_stops == 1,
          "stream_canonical_bytes stops cleanly when sink returns false");

    check(reader.stream_canonical_bytes(
              ddm::BorrowedFieldValue{ddm::ValueType::opaque, bool_one}, [](std::span<const B>) { return true; })
              ->code == DocumentErrorCode::unsupported_feature &&
          reader.stream_canonical_bytes(
              ddm::BorrowedFieldValue{ddm::ValueType::reference, bool_one}, [](std::span<const B>) { return true; })
              ->code == DocumentErrorCode::unsupported_feature,
          "stream_canonical_bytes rejects opaque and reference types");

    const auto streamed_digest = reader.canonical_sha256(root_borrowed);
    if (ddm::aes_gcm_available()) {
        check(std::get<ddm::Sha256Digest>(streamed_digest) ==
                  std::get<ddm::Sha256Digest>(reader.canonical_hash(
                      std::get<std::optional<ddm::FieldValue>>(reader.field(1)).value())),
              "canonical_sha256 matches canonical_hash without materializing buffer");
    } else {
        check(std::get<DocumentError>(streamed_digest).code == DocumentErrorCode::provider_unavailable,
              "canonical_sha256 reports provider_unavailable when SHA-256 disabled");
    }

    // 4. < 4096 peak allocated bytes on 32+ KiB nested composite payload.
    std::vector<B> large_doc;
    {
        const std::vector<B> chunk_2k(2048, B{'k'});
        std::vector<B> big_list_bytes;
        push_u32(big_list_bytes, 16);
        for (int i = 0; i < 16; ++i) {
            std::vector<B> rec_inner;
            push_u32(rec_inner, 1);
            rec_inner.push_back(B{2});  // field id 2 = BYTES
            push_u32(rec_inner, static_cast<std::uint32_t>(chunk_2k.size()));
            rec_inner.insert(rec_inner.end(), chunk_2k.begin(), chunk_2k.end());
            push_u16(big_list_bytes, static_cast<std::uint16_t>(ddm::ValueType::record));
            push_u32(big_list_bytes, static_cast<std::uint32_t>(rec_inner.size()));
            big_list_bytes.insert(big_list_bytes.end(), rec_inner.begin(), rec_inner.end());
        }
        const std::array ldefs{
            ddm::FieldDefinition{1, "big", ddm::ValueType::list},
            ddm::FieldDefinition{2, "buf", ddm::ValueType::bytes},
        };
        large_doc = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
            ldefs, std::array{ddm::FieldInput{1, big_list_bytes}}, {1, 2, 4, 1, 1}));
    }
    const auto unlim_reader = std::get<DocumentReader>(DocumentReader::open_memory(large_doc));
    const auto unlim_view = std::get<std::optional<ddm::FieldValueView>>(unlim_reader.field_view(1));
    check(unlim_view.has_value() && unlim_view->payload.size() > 32 * 1024, "32 KiB+ zero-copy nested field view");
    const ddm::BorrowedFieldValue large_borrowed{unlim_view->type, unlim_view->payload.bytes()};
    const auto bounded_ctx = ddm::OperationContext::create({
        .max_allocated_bytes = 4096,
        .max_live_allocated_bytes = 4096,
        .max_materialized_bytes = 4096,
    });
    {
        ddm::ReadLimits tight_limits;
        tight_limits.context = bounded_ctx;
        const auto large_reader = std::get<DocumentReader>(DocumentReader::open_memory(large_doc, tight_limits));
        const auto before = bounded_ctx->usage();
        std::size_t visited_large = 0;
        check(!large_reader.visit_composite_iterative(large_borrowed, [&](const ddm::CompositeNodeView&) {
            ++visited_large;
            return true;
        }) && visited_large == 33,
              "iterative traversal visits all 33 nodes under 4096-byte cap");
        std::size_t streamed_total = 0;
        check(!large_reader.stream_canonical_bytes(large_borrowed, [&](std::span<const B> chunk) {
            streamed_total += chunk.size();
            return true;
        }) && streamed_total > 32 * 1024,
              "stream_canonical_bytes processes 32 KiB+ tree under 4096-byte allocation/materialization caps");
        const auto during = bounded_ctx->usage();
        check(during.peak_allocated_bytes < 4096 &&
                  during.live_allocated_bytes == before.live_allocated_bytes &&
                  during.materialized_bytes == before.materialized_bytes,
              "32 KiB+ lazy/streaming canonical operations stay under 4096 peak bytes with zero materialization");
    }
    check(bounded_ctx->usage().live_allocated_bytes == 0,
          "all operation allocations are released after reader destruction");

    if (ddm::aes_gcm_available()) {
        const auto sha_ctx = ddm::OperationContext::create({
            .max_allocated_bytes = 4096,
            .max_live_allocated_bytes = 4096,
            .max_materialized_bytes = 4096,
        });
        {
            ddm::ReadLimits sha_limits;
            sha_limits.context = sha_ctx;
            const auto sha_reader = std::get<DocumentReader>(DocumentReader::open_memory(large_doc, sha_limits));
            const auto sha_before = sha_ctx->usage();
            const auto large_sha = sha_reader.canonical_sha256(large_borrowed);
            check(std::holds_alternative<ddm::Sha256Digest>(large_sha),
                  "canonical_sha256 hashes 32 KiB+ tree under 4096-byte allocation cap");
            const auto unlim_val = std::get<std::optional<ddm::FieldValue>>(unlim_reader.field(1));
            check(std::get<ddm::Sha256Digest>(large_sha) ==
                      std::get<ddm::Sha256Digest>(unlim_reader.canonical_hash(*unlim_val)),
                  "bounded canonical_sha256 matches unlimited canonical_hash on 32 KiB+ payload");
            const auto sha_during = sha_ctx->usage();
            check(sha_during.peak_allocated_bytes < 4096 &&
                      sha_during.live_allocated_bytes == sha_before.live_allocated_bytes &&
                      sha_during.materialized_bytes == sha_before.materialized_bytes,
                  "canonical_sha256 stays under 4096 peak bytes with zero materialization");
        }
        check(sha_ctx->usage().live_allocated_bytes == 0,
              "all sha_ctx operation allocations are released after reader destruction");
    }
}

void test_standard_nested_and_list_mutations() {
    auto make_rec_1 = [&](std::span<const std::pair<std::uint8_t, std::vector<B>>> entries) {
        std::vector<B> out{static_cast<B>(entries.size())};
        for (const auto& [id, payload] : entries) {
            out.push_back(static_cast<B>(id));
            out.push_back(static_cast<B>(payload.size()));
            out.insert(out.end(), payload.begin(), payload.end());
        }
        return out;
    };
    auto make_typed_seq_1 = [&](std::span<const std::pair<ddm::ValueType, std::vector<B>>> items,
                                bool is_map = false) {
        std::vector<B> out{static_cast<B>(is_map ? items.size() / 2 : items.size())};
        for (const auto& [t, payload] : items) {
            out.push_back(static_cast<B>(static_cast<unsigned>(t)));
            out.push_back(static_cast<B>(payload.size()));
            out.insert(out.end(), payload.begin(), payload.end());
        }
        return out;
    };
    auto make_union_1 = [&](ddm::ValueType t, std::span<const B> payload) {
        std::vector<B> out{static_cast<B>(static_cast<unsigned>(t)), static_cast<B>(payload.size())};
        out.insert(out.end(), payload.begin(), payload.end());
        return out;
    };
    auto make_dyn_1 = [&](ddm::ValueType t, std::span<const B> payload) {
        std::vector<B> out{static_cast<B>(static_cast<unsigned>(t))};
        out.insert(out.end(), payload.begin(), payload.end());
        return out;
    };
    auto str_bytes = [](std::string_view s) {
        const auto sp = std::as_bytes(std::span{s.data(), s.size()});
        return std::vector<B>(sp.begin(), sp.end());
    };

    // 6.1.7.1 & 6.1.7.2 & 6.1.7.3 & 6.1.7.4 via mutate_standard_nested:
    const std::array defs{
        ddm::FieldDefinition{1, "root", ddm::ValueType::record},
        ddm::FieldDefinition{2, "lst", ddm::ValueType::list},
        ddm::FieldDefinition{3, "mp", ddm::ValueType::map},
        ddm::FieldDefinition{4, "st", ddm::ValueType::set},
        ddm::FieldDefinition{5, "tup", ddm::ValueType::tuple},
        ddm::FieldDefinition{6, "uni", ddm::ValueType::union_value},
        ddm::FieldDefinition{7, "dyn", ddm::ValueType::dynamic},
        ddm::FieldDefinition{8, "txt", ddm::ValueType::string},
        ddm::FieldDefinition{9, "num", ddm::ValueType::unsigned_integer},
        ddm::FieldDefinition{10, "extra", ddm::ValueType::string},
        ddm::FieldDefinition{11, "op", ddm::ValueType::opaque},
    };

    const auto tup_val = make_typed_seq_1(std::array{
        std::pair{ddm::ValueType::string, str_bytes("zero")},
        std::pair{ddm::ValueType::unsigned_integer, std::vector<B>{B{1}}},
    });
    const auto nested_list = make_typed_seq_1(std::array{
        std::pair{ddm::ValueType::tuple, tup_val},
    });
    const auto str_list = make_typed_seq_1(std::array{
        std::pair{ddm::ValueType::string, str_bytes("b")},
        std::pair{ddm::ValueType::string, str_bytes("c")},
    });
    const auto mp_val = make_typed_seq_1(
        std::array{
            std::pair{ddm::ValueType::unsigned_integer, std::vector<B>{B{1}}},
            std::pair{ddm::ValueType::list, nested_list},
            std::pair{ddm::ValueType::string, str_bytes("alpha")},
            std::pair{ddm::ValueType::unsigned_integer, std::vector<B>{B{7}, B{0}}},
        },
        true);
    const auto st_val = make_typed_seq_1(std::array{
        std::pair{ddm::ValueType::unsigned_integer, std::vector<B>{B{5}}},
        std::pair{ddm::ValueType::string, str_bytes("keep")},
    });
    const auto uni_val = make_union_1(ddm::ValueType::string, str_bytes("u0"));
    const std::array<B, 1> num9_val{B{9}};
    const auto dyn_val = make_dyn_1(ddm::ValueType::unsigned_integer, num9_val);
    const auto root_rec = make_rec_1(std::array{
        std::pair<std::uint8_t, std::vector<B>>{2, str_list},
        std::pair<std::uint8_t, std::vector<B>>{3, mp_val},
        std::pair<std::uint8_t, std::vector<B>>{4, st_val},
        std::pair<std::uint8_t, std::vector<B>>{6, uni_val},
        std::pair<std::uint8_t, std::vector<B>>{7, dyn_val},
    });
    const auto base_doc = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        defs, std::array{ddm::FieldInput{1, root_rec}}, {1, 1, 1, 1, 1}));

    {
        const auto doc = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
            defs, std::array{ddm::FieldInput{2, str_list}}, {1, 1, 1, 1, 1}));
        const std::array path{ddm::NestedPathSegment{ddm::PathSegmentKind::field_name, 0, "lst"}};
        const std::array guarded{ddm::NestedMutation{
            .path = path, .kind = ddm::NestedMutationKind::list_clear,
            .expected = ddm::TypedValueInput{ddm::ValueType::list, str_list}}};
        const auto clear = [&](std::uint64_t cap) {
            return ddm::mutate_standard_nested(doc, guarded, ddm::WidthGrowthPolicy::reencode,
                                                4096, {.max_canonical_work = cap});
        };
        // Type + length + count, then two ten-byte canonical strings.
        check(std::holds_alternative<std::vector<B>>(clear(37)), "exact composite comparison budget");
        const auto short_result = clear(36);
        check(std::holds_alternative<DocumentError>(short_result) &&
                  std::get<DocumentError>(short_result).code == DocumentErrorCode::resource_limit,
              "reject composite comparison even when individual leaves fit");
    }

    // 1. Positive comprehensive multi-mutation batch across mixed paths & canonical guards:
    const std::array root_name_path{ddm::NestedPathSegment{ddm::PathSegmentKind::field_name, 0, "root"}};
    const std::array lst_path{
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_name, 0, "root"},
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_name, 0, "lst"},
    };
    const std::array mp_path{
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_id, 1},
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_id, 3},
    };
    const auto b_bytes = str_bytes("b");
    const auto a_bytes = str_bytes("a");
    const auto d_bytes = str_bytes("d");
    const auto B_bytes = str_bytes("B");
    const auto c_bytes = str_bytes("c");
    const auto one_u_padded = std::array{B{1}, B{0}};
    const auto seven_u_min = std::array{B{7}};
    const auto eight_u = std::array{B{8}};
    const auto nine_u_padded = std::array{B{9}, B{0}};
    const auto five_u_padded = std::array{B{5}, B{0}};
    const auto bool_one = std::array{B{1}};
    const auto fortytwo_u = std::array{B{42}};
    const auto beta_k = str_bytes("beta");
    const auto alpha_k = str_bytes("alpha");
    const auto gamma_k = str_bytes("gamma");
    const auto added_set = str_bytes("added");
    const auto uni_rep = str_bytes("u1");
    const auto dyn_rep = std::array{B{99}};
    const auto extra_v = str_bytes("opt");
    const auto tup_rep = str_bytes("updated");
    const auto zero_s = str_bytes("zero");
    const auto now_str = str_bytes("now_str");

    const std::array deep_tuple_path{
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_name, 0, "root"},
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_name, 0, "mp"},
        ddm::NestedPathSegment{ddm::PathSegmentKind::map_key, 0, {}, {ddm::ValueType::unsigned_integer, one_u_padded}},
        ddm::NestedPathSegment{ddm::PathSegmentKind::index, 0},
    };
    const std::array st_path{
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_id, 1},
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_id, 4},
    };
    const std::array uni_inner_path{
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_id, 1},
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_name, 0, "uni"},
        ddm::NestedPathSegment{ddm::PathSegmentKind::union_branch, 0, {}, {}, ddm::ValueType::string},
    };
    const std::array dyn_inner_path{
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_id, 1},
        ddm::NestedPathSegment{ddm::PathSegmentKind::field_id, 7},
        ddm::NestedPathSegment{ddm::PathSegmentKind::dynamic_inner, 0, {}, {}, ddm::ValueType::unsigned_integer},
    };

    const std::array batch_muts{
        ddm::NestedMutation{
            .path = lst_path,
            .kind = ddm::NestedMutationKind::list_insert,
            .index = 0,
            .value = {ddm::ValueType::string, a_bytes},
        },
        ddm::NestedMutation{
            .path = lst_path,
            .kind = ddm::NestedMutationKind::list_append,
            .value = {ddm::ValueType::string, d_bytes},
        },
        ddm::NestedMutation{
            .path = lst_path,
            .kind = ddm::NestedMutationKind::list_replace,
            .index = 1,
            .value = {ddm::ValueType::string, B_bytes},
            .expected = ddm::TypedValueInput{ddm::ValueType::string, b_bytes},
        },
        ddm::NestedMutation{
            .path = lst_path,
            .kind = ddm::NestedMutationKind::list_move,
            .index = 3,
            .destination = 0,
        },
        ddm::NestedMutation{
            .path = mp_path,
            .kind = ddm::NestedMutationKind::map_insert,
            .key = {ddm::ValueType::string, beta_k},
            .value = {ddm::ValueType::unsigned_integer, eight_u},
        },
        ddm::NestedMutation{
            .path = mp_path,
            .kind = ddm::NestedMutationKind::map_replace,
            .key = {ddm::ValueType::string, alpha_k},
            .value = {ddm::ValueType::unsigned_integer, fortytwo_u},
            .expected = ddm::TypedValueInput{ddm::ValueType::unsigned_integer, seven_u_min},
        },
        ddm::NestedMutation{
            .path = mp_path,
            .kind = ddm::NestedMutationKind::map_upsert,
            .key = {ddm::ValueType::string, gamma_k},
            .value = {ddm::ValueType::boolean, bool_one},
        },
        ddm::NestedMutation{
            .path = mp_path,
            .kind = ddm::NestedMutationKind::map_erase,
            .key = {ddm::ValueType::string, beta_k},
            .expected = ddm::TypedValueInput{ddm::ValueType::unsigned_integer, eight_u},
        },
        ddm::NestedMutation{
            .path = st_path,
            .kind = ddm::NestedMutationKind::set_insert,
            .value = {ddm::ValueType::string, added_set},
        },
        ddm::NestedMutation{
            .path = st_path,
            .kind = ddm::NestedMutationKind::set_erase,
            .value = {ddm::ValueType::unsigned_integer, five_u_padded},
        },
        ddm::NestedMutation{
            .path = deep_tuple_path,
            .kind = ddm::NestedMutationKind::tuple_replace,
            .index = 0,
            .value = {ddm::ValueType::string, tup_rep},
            .expected = ddm::TypedValueInput{ddm::ValueType::string, zero_s},
        },
        ddm::NestedMutation{
            .path = uni_inner_path,
            .kind = ddm::NestedMutationKind::replace,
            .value = {ddm::ValueType::string, uni_rep},
        },
        ddm::NestedMutation{
            .path = dyn_inner_path,
            .kind = ddm::NestedMutationKind::replace,
            .value = {ddm::ValueType::unsigned_integer, dyn_rep},
        },
        ddm::NestedMutation{
            .path = root_name_path,
            .kind = ddm::NestedMutationKind::record_set,
            .member_name = "extra",
            .value = {ddm::ValueType::string, extra_v},
        },
    };
    const auto batch_res = ddm::mutate_standard_nested(base_doc, batch_muts);
    check(std::holds_alternative<std::vector<B>>(batch_res), "comprehensive mutate_standard_nested succeeds");
    const auto batch_reader = std::get<DocumentReader>(
        DocumentReader::open_memory(std::get<std::vector<B>>(batch_res)));
    check(!batch_reader.validate_all(), "mutated nested document passes full validate_all");
    const auto rfield = std::get<std::optional<ddm::FieldValue>>(batch_reader.field(1)).value();
    const auto r_lst = std::get<std::optional<ddm::FieldValue>>(batch_reader.nested_field(rfield, 2)).value();
    check(std::get<std::optional<ddm::FieldValue>>(batch_reader.nested_at(r_lst, 0))->bytes == d_bytes &&
              std::get<std::optional<ddm::FieldValue>>(batch_reader.nested_at(r_lst, 1))->bytes == a_bytes &&
              std::get<std::optional<ddm::FieldValue>>(batch_reader.nested_at(r_lst, 2))->bytes == B_bytes &&
              std::get<std::optional<ddm::FieldValue>>(batch_reader.nested_at(r_lst, 3))->bytes == c_bytes,
          "nested list insert/append/replace/move preserves expected element order");
    const auto r_mp = std::get<std::optional<ddm::FieldValue>>(batch_reader.nested_field(rfield, 3)).value();
    const auto find_map_val = [&](ddm::ValueType kt, std::span<const B> kb) -> std::optional<ddm::FieldValue> {
        const auto want = std::get<std::vector<B>>(
            batch_reader.canonical_bytes(ddm::FieldValue{kt, {kb.begin(), kb.end()}}));
        for (std::uint64_t idx = 0;; ++idx) {
            const auto kv = batch_reader.map_entry(r_mp, idx);
            if (const auto* entry = std::get_if<std::optional<ddm::MapEntry>>(&kv)) {
                if (!entry->has_value()) {
                    return std::nullopt;
                }
                const auto cur = std::get<std::vector<B>>(batch_reader.canonical_bytes((*entry)->key));
                if (cur == want) {
                    return (*entry)->value;
                }
            } else {
                return std::nullopt;
            }
        }
    };
    const auto alpha_entry = find_map_val(ddm::ValueType::string, alpha_k);
    check(alpha_entry && std::ranges::equal(alpha_entry->bytes, fortytwo_u),
          "map_replace updates value via canonical expected check");
    check(!find_map_val(ddm::ValueType::string, beta_k).has_value(),
          "map_erase removes inserted key");
    const auto tup_holder = find_map_val(ddm::ValueType::unsigned_integer, one_u_padded);
    const auto tup_elem = std::get<std::optional<ddm::FieldValue>>(
        batch_reader.nested_at(
            std::get<std::optional<ddm::FieldValue>>(batch_reader.nested_at(*tup_holder, 0)).value(), 0));
    check(tup_elem && tup_elem->bytes == tup_rep, "tuple_replace traverses map_key and list index");
    const auto r_extra = std::get<std::optional<ddm::FieldValue>>(batch_reader.nested_field(rfield, 10)).value();
    check(r_extra.bytes == extra_v, "record_set inserts new member by field name");

    // 2. record_set on dynamic member + record_erase + list_clear + heterogeneous list conversion:
    const std::array dyn_rec_set_mut{
        ddm::NestedMutation{
            .path = root_name_path,
            .kind = ddm::NestedMutationKind::record_set,
            .index = 7,
            .value = {ddm::ValueType::string, now_str},
            .expected = ddm::TypedValueInput{ddm::ValueType::unsigned_integer, nine_u_padded},
        },
        ddm::NestedMutation{
            .path = root_name_path,
            .kind = ddm::NestedMutationKind::record_erase,
            .member_name = "uni",
        },
        ddm::NestedMutation{
            .path = lst_path,
            .kind = ddm::NestedMutationKind::list_clear,
        },
    };
    const auto clear_res = ddm::mutate_standard_nested(base_doc, dyn_rec_set_mut);
    check(std::holds_alternative<std::vector<B>>(clear_res), "record_set(dynamic)/record_erase/list_clear succeed");
    const auto clear_reader = std::get<DocumentReader>(
        DocumentReader::open_memory(std::get<std::vector<B>>(clear_res)));
    const auto cr = std::get<std::optional<ddm::FieldValue>>(clear_reader.field(1)).value();
    check(!std::get<std::optional<ddm::FieldValue>>(clear_reader.nested_field(cr, 6)).has_value() &&
              std::get<std::optional<ddm::FieldValue>>(clear_reader.nested_field(cr, 7))->type == ddm::ValueType::string,
          "record_erase removes member and record_set wraps dynamic field");

    // 3. Negative nested checks (bounds, homogeneous guard vs explicit hetero, duplicate map/set keys, expected conflict, ambiguity):
    check(std::get<DocumentError>(ddm::mutate_standard_nested(base_doc, std::array{
              ddm::NestedMutation{.path = lst_path, .kind = ddm::NestedMutationKind::list_insert, .index = 3, .value = {ddm::ValueType::string, a_bytes}}
          })).code == DocumentErrorCode::invalid_structure, "list_insert OOB rejected");
    check(std::get<DocumentError>(ddm::mutate_standard_nested(base_doc, std::array{
              ddm::NestedMutation{.path = lst_path, .kind = ddm::NestedMutationKind::list_append, .value = {ddm::ValueType::unsigned_integer, eight_u}}
          })).code == DocumentErrorCode::invalid_structure, "nested list append rejects heterogeneous type by default");
    check(std::holds_alternative<std::vector<B>>(ddm::mutate_standard_nested(base_doc, std::array{
              ddm::NestedMutation{.path = lst_path, .kind = ddm::NestedMutationKind::list_append, .value = {ddm::ValueType::unsigned_integer, eight_u}, .allow_heterogeneous_conversion = true}
          })), "nested list append succeeds with allow_heterogeneous_conversion");
    check(std::get<DocumentError>(ddm::mutate_standard_nested(base_doc, std::array{
              ddm::NestedMutation{.path = mp_path, .kind = ddm::NestedMutationKind::map_insert, .key = {ddm::ValueType::unsigned_integer, one_u_padded}, .value = {ddm::ValueType::unsigned_integer, eight_u}}
          })).code == DocumentErrorCode::conflict, "map_insert detects canonical duplicate key");
    check(std::get<DocumentError>(ddm::mutate_standard_nested(base_doc, std::array{
              ddm::NestedMutation{.path = st_path, .kind = ddm::NestedMutationKind::set_insert, .value = {ddm::ValueType::unsigned_integer, std::array{B{5}, B{0}}}}
          })).code == DocumentErrorCode::conflict, "set_insert detects canonical duplicate integer");
    check(std::get<DocumentError>(ddm::mutate_standard_nested(base_doc, std::array{
              ddm::NestedMutation{.path = mp_path, .kind = ddm::NestedMutationKind::map_replace, .key = {ddm::ValueType::string, alpha_k}, .value = {ddm::ValueType::unsigned_integer, eight_u}, .expected = ddm::TypedValueInput{ddm::ValueType::unsigned_integer, eight_u}}
          })).code == DocumentErrorCode::conflict, "map_replace rejects mismatched expected value with conflict");
    check(std::get<DocumentError>(ddm::mutate_standard_nested(base_doc, std::array{
              ddm::NestedMutation{.path = std::array{
                  ddm::NestedPathSegment{ddm::PathSegmentKind::field_id, 1},
                  ddm::NestedPathSegment{ddm::PathSegmentKind::field_id, 6},
                  ddm::NestedPathSegment{ddm::PathSegmentKind::union_branch, 0, {}, {}, ddm::ValueType::boolean},
              }, .kind = ddm::NestedMutationKind::replace, .value = {ddm::ValueType::string, uni_rep}}
          })).code == DocumentErrorCode::conflict, "union_branch rejects unexpected branch type with conflict");
    check(std::get<DocumentError>(ddm::mutate_standard_nested(base_doc, std::array{
              ddm::NestedMutation{.path = lst_path, .kind = ddm::NestedMutationKind::list_append, .value = {ddm::ValueType::string, std::array{B{0xff}}}}
          })).code == DocumentErrorCode::invalid_utf8, "reject malformed UTF-8 replacement payload");

    // Ambiguous field name rejection:
    const std::array dup_defs{
        ddm::FieldDefinition{1, "dup", ddm::ValueType::record},
        ddm::FieldDefinition{2, "dup", ddm::ValueType::string},
    };
    const auto dup_doc = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        dup_defs, std::array{ddm::FieldInput{1, make_rec_1(std::array{std::pair<std::uint8_t, std::vector<B>>{2, str_bytes("x")}})}},
        {1, 1, 1, 1, 1}));
    check(std::get<DocumentError>(ddm::mutate_standard_nested(dup_doc, std::array{
              ddm::NestedMutation{.path = std::array{ddm::NestedPathSegment{ddm::PathSegmentKind::field_name, 0, "dup"}}, .kind = ddm::NestedMutationKind::record_erase, .index = 2}
          })).code == DocumentErrorCode::invalid_structure, "ambiguous duplicate field_name rejected");

    // 4. Nested 1->2B width growth vs reject policy & opaque protection:
    const std::vector<B> wide_str(280, B{'w'});
    const auto grow_mut = std::array{ddm::NestedMutation{
        .path = lst_path,
        .kind = ddm::NestedMutationKind::list_append,
        .value = {ddm::ValueType::string, wide_str},
    }};
    check(std::get<DocumentError>(ddm::mutate_standard_nested(base_doc, grow_mut, ddm::WidthGrowthPolicy::reject)).code ==
              DocumentErrorCode::invalid_width,
          "nested 1->2B length growth fails under WidthGrowthPolicy::reject");
    const auto grown = std::get<std::vector<B>>(
        ddm::mutate_standard_nested(base_doc, grow_mut, ddm::WidthGrowthPolicy::reencode));
    const auto grown_reader = std::get<DocumentReader>(DocumentReader::open_memory(grown));
    check(!grown_reader.validate_all() && grown_reader.info().length_width == 2,
          "nested 1->2B length growth succeeds under reencode and validates");

    const auto op_doc = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        defs, std::array{ddm::FieldInput{1, root_rec}, ddm::FieldInput{11, std::array{B{0xaa}, B{0xbb}}}},
        {1, 1, 1, 1, 1}));
    check(std::get<DocumentError>(ddm::mutate_standard_nested(op_doc, grow_mut, ddm::WidthGrowthPolicy::reencode)).code ==
              DocumentErrorCode::unsupported_feature,
          "reject nested widening when document contains opaque payload");

    {
        using Layout = ddm::SequenceLayout;
        using Type = ddm::ValueType;
        using Profile = ddm::Profile;
        auto empty = std::get<std::vector<B>>(ddm::encode_sequence(
            Profile::standard, Layout::variable, Type::string, {}, {1, 2, 1, 1, 1}));
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(empty));
        const auto packed = std::get<std::vector<B>>(ddm::repack_sequence(reader, Profile::packed, Layout::fixed));
        const auto packed_reader = std::get<DocumentReader>(DocumentReader::open_memory(packed));
        check(packed_reader.list_element_type() == Type::string &&
                  std::get<std::vector<B>>(ddm::repack_sequence(packed_reader, Profile::standard,
                                                                Layout::variable)) == empty,
              "typed empty sequence retains wide descriptor across packed conversion");

        const std::array nulls{ddm::RecordValueInput{Type::null, {}}, ddm::RecordValueInput{Type::null, {}}};
        const auto offsets = std::get<std::vector<B>>(ddm::encode_sequence(
            Profile::standard, Layout::offsets, Type::string, nulls, {1, 1, 1, 1, 1}));
        const auto nullable = std::get<DocumentReader>(DocumentReader::open_memory(offsets));
        check(nullable.list_element_type() == Type::string &&
                  std::get<std::vector<B>>(ddm::repack_sequence(nullable, Profile::standard, Layout::offsets)) == offsets,
              "all-NULL offset repack preserves validity bits and declared type");
        check(std::get<DocumentError>(ddm::repack_sequence(nullable, Profile::packed, Layout::variable)).code ==
                  DocumentErrorCode::invalid_structure,
              "all-NULL typed sequence requires a nullable homogeneous layout");

        auto unknown = empty;
        unknown.back() = B{0x7f};
        const auto invalid = std::get<DocumentReader>(DocumentReader::open_memory(unknown));
        check(!invalid.list_element_type() &&
                  std::get<DocumentError>(ddm::repack_sequence(invalid, Profile::standard, Layout::variable)).code ==
                      DocumentErrorCode::unsupported_feature,
              "unknown empty list descriptors cannot be silently replaced with NULL");
    }

    // 5. mutate_standard_list across variable, fixed, adaptive, offsets, heterogeneous, and 1.0 + registry:
    const std::vector<ddm::RecordValueInput> var_items{
        {ddm::ValueType::string, std::as_bytes(std::span{"one", 3})},
        {ddm::ValueType::string, std::as_bytes(std::span{"two", 3})},
    };
    const auto var_doc = std::get<std::vector<B>>(ddm::encode_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::variable, ddm::ValueType::string, var_items, {1, 1, 1, 1, 1}));
    const auto var_mut = std::get<std::vector<B>>(ddm::mutate_standard_list(
        var_doc, std::array{
            ddm::ListMutation{.kind = ddm::ListMutationKind::insert, .index = 0, .value = {ddm::ValueType::string, std::as_bytes(std::span{"zero", 4})}},
            ddm::ListMutation{.kind = ddm::ListMutationKind::move, .index = 2, .destination = 0},
        }));
    const auto var_vals = std::get<std::vector<ddm::FieldValue>>(
        std::get<DocumentReader>(DocumentReader::open_memory(var_mut)).list_values());
    check(var_vals.size() == 3 && var_vals[0].bytes == str_bytes("two") &&
              var_vals[1].bytes == str_bytes("zero") && var_vals[2].bytes == str_bytes("one"),
          "mutate_standard_list variable insert and move preserve exact elements");

    // Homogeneous guard vs allow_heterogeneous_conversion -> mode 0:
    check(std::get<DocumentError>(ddm::mutate_standard_list(var_doc, std::array{
              ddm::ListMutation{.kind = ddm::ListMutationKind::append, .value = {ddm::ValueType::unsigned_integer, eight_u}}
          })).code == DocumentErrorCode::invalid_structure,
          "mutate_standard_list rejects incompatible element type without heterogeneous conversion");
    const auto hetero_doc = std::get<std::vector<B>>(ddm::mutate_standard_list(
        var_doc, std::array{ddm::ListMutation{
                     .kind = ddm::ListMutationKind::append,
                     .value = {ddm::ValueType::unsigned_integer, eight_u},
                     .allow_heterogeneous_conversion = true,
                 }}));
    const auto hetero_r = std::get<DocumentReader>(DocumentReader::open_memory(hetero_doc));
    check(!hetero_r.validate_all() &&
              hetero_doc[static_cast<std::size_t>(hetero_r.info().header_bytes)] == B{0} &&
              std::get<std::vector<ddm::FieldValue>>(hetero_r.list_values()).size() == 3,
          "allow_heterogeneous_conversion converts standalone list to mode 0");

    // Fixed stride check & adaptive run regrouping:
    const auto fixed_doc = std::get<std::vector<B>>(ddm::encode_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::fixed, ddm::ValueType::string, var_items, {1, 1, 1, 1, 1}));
    check(std::get<DocumentError>(ddm::mutate_standard_list(fixed_doc, std::array{
              ddm::ListMutation{.kind = ddm::ListMutationKind::append, .value = {ddm::ValueType::string, str_bytes("four")}}
          })).code == DocumentErrorCode::invalid_width,
          "fixed list rejects mismatched stride");

    const std::vector<ddm::RecordValueInput> adapt_items{
        {ddm::ValueType::string, std::as_bytes(std::span{"aa", 2})},
        {ddm::ValueType::string, std::as_bytes(std::span{"b", 1})},
    };
    const auto adapt_doc = std::get<std::vector<B>>(ddm::encode_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::adaptive, ddm::ValueType::string, adapt_items, {1, 1, 1, 1, 1}));
    const auto adapt_mut = std::get<std::vector<B>>(ddm::mutate_standard_list(
        adapt_doc, std::array{
            ddm::ListMutation{.kind = ddm::ListMutationKind::insert, .index = 1, .value = {ddm::ValueType::string, std::as_bytes(std::span{"cc", 2})}},
        }));
    const auto adapt_r = std::get<DocumentReader>(DocumentReader::open_memory(adapt_mut));
    check(!adapt_r.validate_all() &&
              adapt_mut[static_cast<std::size_t>(adapt_r.info().header_bytes)] == B{3} &&
              std::get<std::vector<ddm::FieldValue>>(adapt_r.list_values()).size() == 3,
          "adaptive list preserves mode 3 across inserts");

    // Offsets mode (nullability + offset_width 1->2 growth):
    const std::vector<ddm::RecordValueInput> off_items{
        {ddm::ValueType::string, std::as_bytes(std::span{"hi", 2})},
        {ddm::ValueType::null, {}},
    };
    const auto off_doc = std::get<std::vector<B>>(ddm::encode_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::offsets, ddm::ValueType::string, off_items, {1, 1, 1, 1, 1}));
    const std::vector<B> big_s(280, B{'z'});
    check(std::get<DocumentError>(ddm::mutate_standard_list(
              off_doc, std::array{ddm::ListMutation{.kind = ddm::ListMutationKind::append, .value = {ddm::ValueType::string, big_s}}},
              ddm::WidthGrowthPolicy::reject)).code == DocumentErrorCode::invalid_width,
          "offsets list offset growth rejected under WidthGrowthPolicy::reject");
    const auto off_grown = std::get<std::vector<B>>(ddm::mutate_standard_list(
        off_doc, std::array{
            ddm::ListMutation{.kind = ddm::ListMutationKind::append, .value = {ddm::ValueType::string, big_s}},
            ddm::ListMutation{.kind = ddm::ListMutationKind::insert, .index = 1, .value = {ddm::ValueType::null, {}}},
        },
        ddm::WidthGrowthPolicy::reencode));
    const auto off_r = std::get<DocumentReader>(DocumentReader::open_memory(off_grown));
    const auto off_vals = std::get<std::vector<ddm::FieldValue>>(off_r.list_values());
    check(!off_r.validate_all() &&
              off_grown[static_cast<std::size_t>(off_r.info().header_bytes)] == B{4} &&
              off_r.info().offset_width == 2 &&
              off_vals.size() == 4 && off_vals[1].type == ddm::ValueType::null && off_vals[3].bytes.size() == 280,
          "offsets list preserves nullability and widens offset_width to 2");

    // Empty offsets list preserves element_type after clear and accepts matching append:
    const auto cleared_off = std::get<std::vector<B>>(ddm::mutate_standard_list(
        off_doc, std::array{ddm::ListMutation{.kind = ddm::ListMutationKind::clear}}));
    check(std::holds_alternative<std::vector<B>>(ddm::mutate_standard_list(
        cleared_off, std::array{ddm::ListMutation{.kind = ddm::ListMutationKind::append, .value = {ddm::ValueType::string, std::as_bytes(std::span{"back", 4})}}})),
          "cleared empty offsets list preserves declared element type");

    // Registered sequence preserves list_registry_feature when widening 1->2B (count >= 256):
    const std::array reg_defs{ddm::FieldDefinition{1, "msg", ddm::ValueType::string}};
    const auto reg_rec = make_rec_1(std::array{std::pair<std::uint8_t, std::vector<B>>{1, str_bytes("init")}});
    const auto reg_doc = std::get<std::vector<B>>(ddm::encode_registered_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::variable, ddm::ValueType::record,
        std::array{ddm::RecordValueInput{ddm::ValueType::record, reg_rec}}, reg_defs, {1, 1, 1, 1, 1}));
    std::vector<ddm::ListMutation> reg_appends(255, ddm::ListMutation{
        .kind = ddm::ListMutationKind::append,
        .value = {ddm::ValueType::record, reg_rec},
    });
    check(std::get<DocumentError>(ddm::mutate_standard_list(reg_doc, reg_appends, ddm::WidthGrowthPolicy::reject)).code ==
              DocumentErrorCode::invalid_width,
          "registered list count 256 rejected under WidthGrowthPolicy::reject");
    const auto reg_widened = std::get<std::vector<B>>(ddm::mutate_standard_list(
        reg_doc, reg_appends, ddm::WidthGrowthPolicy::reencode));
    const auto reg_r = std::get<DocumentReader>(DocumentReader::open_memory(reg_widened));
    check(!reg_r.validate_all() && reg_r.info().length_width == 2 && reg_r.field_registry().size() == 1 &&
              std::get<std::vector<ddm::FieldValue>>(reg_r.list_values()).size() == 256,
          "mutate_standard_list widens registered sequence preserving list_registry_feature");

    // mutate_standard_list replace/erase/expected guards & 1.0 version preservation:
    constexpr std::array item_one_pad{B{1}, B{0}};
    constexpr std::array item_two{B{2}};
    const std::vector<ddm::RecordValueInput> v11_items{
        {ddm::ValueType::unsigned_integer, item_one_pad},
        {ddm::ValueType::unsigned_integer, item_two},
    };
    const auto v11_var = std::get<std::vector<B>>(ddm::encode_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::variable, ddm::ValueType::unsigned_integer,
        v11_items, {1, 1, 1, 1, 1}));
    const auto one_u_min = std::array{B{1}};
    check(std::get<DocumentError>(ddm::mutate_standard_list(v11_var, std::array{
              ddm::ListMutation{
                  .kind = ddm::ListMutationKind::replace,
                  .index = 0,
                  .value = {ddm::ValueType::unsigned_integer, eight_u},
                  .expected = ddm::RecordValueInput{ddm::ValueType::unsigned_integer, eight_u},
              }})).code == DocumentErrorCode::conflict,
          "mutate_standard_list replace rejects wrong expected value with conflict");
    const auto rep_erased = std::get<std::vector<B>>(ddm::mutate_standard_list(v11_var, std::array{
        ddm::ListMutation{
            .kind = ddm::ListMutationKind::replace,
            .index = 0,
            .value = {ddm::ValueType::unsigned_integer, eight_u},
            .expected = ddm::RecordValueInput{ddm::ValueType::unsigned_integer, one_u_min},
        },
        ddm::ListMutation{
            .kind = ddm::ListMutationKind::erase,
            .index = 1,
        },
    }));
    const auto rep_vals = std::get<std::vector<ddm::FieldValue>>(
        std::get<DocumentReader>(DocumentReader::open_memory(rep_erased)).list_values());
    check(rep_vals.size() == 1 && std::ranges::equal(rep_vals[0].bytes, eight_u),
          "mutate_standard_list replace (canonical expected) and erase succeed");

    // 1.0 StandardDDM list retains format version 1.0 after mutation:
    auto v10_raw = v11_var;
    v10_raw[5] = B{0};  // minor = 0 (1.0)
    const auto v10_mut = std::get<std::vector<B>>(ddm::mutate_standard_list(
        v10_raw, std::array{ddm::ListMutation{.kind = ddm::ListMutationKind::append, .value = {ddm::ValueType::unsigned_integer, eight_u}}}));
    const auto v10_r = std::get<DocumentReader>(DocumentReader::open_memory(v10_mut));
    check(!v10_r.validate_all() && v10_r.version().minor == 0 &&
              std::get<std::vector<ddm::FieldValue>>(v10_r.list_values()).size() == 3,
          "mutate_standard_list preserves 1.0 format version");
}

void test_container_growth_and_mixed_profiles() {
    // 9.1.8: Required mixed-profile Standard (1.0 & 1.1 with REFERENCE), Schema, Packed, opaque optional & AES-GCM sections.
    const std::array schema_fields{
        ddm::SchemaFieldInput{1, ddm::ValueType::unsigned_integer, 2, false, false},
        ddm::SchemaFieldInput{2, ddm::ValueType::string, 0, false, false},
    };
    constexpr std::array s_id_val{B{0x2a}, B{0x00}};
    const auto s_name_str = std::string_view{"alpha"};
    const auto s_name_bytes = std::as_bytes(std::span{s_name_str.data(), s_name_str.size()});
    const std::array schema_row{
        std::optional<ddm::RecordValueInput>{{ddm::ValueType::unsigned_integer, s_id_val}},
        std::optional<ddm::RecordValueInput>{{ddm::ValueType::string, s_name_bytes}},
    };
    const std::array schema_rows{ddm::RecordInput{schema_row}};
    const auto schema_doc = std::get<std::vector<B>>(ddm::encode_schema_records(
        ddm::SchemaInfo{42, 1}, schema_fields, schema_rows, ddm::SchemaLayout::inline_fields, {1, 1, 1, 1, 1}));

    constexpr std::array pk_v0{B{1}, B{0}};
    constexpr std::array pk_v1{B{2}, B{0}};
    const std::array packed_items{
        ddm::RecordValueInput{ddm::ValueType::unsigned_integer, pk_v0},
        ddm::RecordValueInput{ddm::ValueType::unsigned_integer, pk_v1},
    };
    const auto packed_doc = std::get<std::vector<B>>(ddm::encode_sequence(
        ddm::Profile::packed, ddm::SequenceLayout::fixed, ddm::ValueType::unsigned_integer,
        packed_items, {1, 1, 1, 1, 1}));

    constexpr std::array opaque_payload{B{0xde}, B{0xad}, B{0xbe}, B{0xef}};
    const auto std11_plain_defs = std::array{ddm::FieldDefinition{1, "v", ddm::ValueType::string}};
    const auto hello_str = std::string_view{"hello"};
    const auto std11_plain = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        std11_plain_defs,
        std::array{ddm::FieldInput{1, std::as_bytes(std::span{hello_str.data(), hello_str.size()})}},
        {1, 1, 1, 1, 1}));

    ddm::Aes256Key aes_key{};
    for (std::size_t i = 0; i < aes_key.size(); ++i) {
        aes_key[i] = static_cast<B>(i + 1u);
    }
    ddm::ReadLimits key_limits;
    key_limits.section_key = [&](std::uint64_t key_id) -> std::optional<ddm::Aes256Key> {
        return key_id == 77 ? std::optional{aes_key} : std::nullopt;
    };

    std::vector<B> encrypted_sec;
    std::vector<ddm::ContainerSection> mixed_secs{
        {1, 1, true, fixture},
        {3, 2, true, schema_doc},
        {4, 3, true, packed_doc},
        {5, 0xfe, false, opaque_payload},
    };
    if (ddm::aes_gcm_available()) {
        encrypted_sec = std::get<std::vector<B>>(
            ddm::encode_encrypted_section({6, 1, true, std11_plain}, 77, aes_key));
        mixed_secs.push_back({6, 1, true, encrypted_sec, true});
    }

    constexpr std::array ref_to_schema_le2{B{3}, B{0}};
    const std::array ref_defs{ddm::FieldDefinition{1, "target", ddm::ValueType::reference}};
    const std::array ref_vals{ddm::FieldInput{1, ref_to_schema_le2}};
    const std::array child_fields{ddm::ContainerFieldSection{2, true, ref_defs, ref_vals, {2, 1, 2, 2, 1}}};

    const auto mixed = std::get<std::vector<B>>(ddm::encode_container_with_fields(
        mixed_secs, child_fields, 64 * 1024 * 1024, key_limits));
    const auto mixed_r = std::get<DocumentReader>(DocumentReader::open_memory(mixed, key_limits));
    check(!mixed_r.validate_all(), "mixed-profile cross-version container passes validate_all");

    const auto s1 = std::get<std::optional<DocumentReader>>(mixed_r.section(1));
    const auto s2 = std::get<std::optional<DocumentReader>>(mixed_r.section(2));
    const auto s3 = std::get<std::optional<DocumentReader>>(mixed_r.section(3));
    const auto s4 = std::get<std::optional<DocumentReader>>(mixed_r.section(4));
    const auto s5_bytes = std::get<std::optional<ddm::ByteView>>(mixed_r.section_bytes(5));
    check(s1 && s1->version().minor == 0 && s1->profile() == ddm::Profile::standard &&
              s2 && s2->version().minor == 1 && s2->info().ref_width == 2 &&
              s3 && s3->profile() == ddm::Profile::schema &&
              s4 && s4->profile() == ddm::Profile::packed &&
              s5_bytes && std::ranges::equal(s5_bytes->bytes(), opaque_payload),
          "mixed-profile sections retain child-local versions, widths, profiles and opaque bytes");
    const auto target_ref = std::get<std::optional<ddm::FieldValue>>(s2->field(1)).value();
    const auto resolved_s3 = std::get<DocumentReader>(s2->resolve_reference(target_ref));
    check(resolved_s3.profile() == ddm::Profile::schema && !resolved_s3.validate_all(),
          "1.1 child resolves 2-byte REFERENCE to SchemaDDM section");
    if (ddm::aes_gcm_available()) {
        const auto s6 = std::get<std::optional<DocumentReader>>(mixed_r.section(6));
        check(s6 && !s6->validate_all(), "encrypted section decrypts and validates inside mixed container");
    }

    // Section-local mutation preserves all unaffected sibling/opaque/encrypted bytes verbatim:
    const auto updated_text = std::string_view{"updated"};
    const auto local_edited_s1 = std::get<std::vector<B>>(ddm::mutate_standard_fields(
        fixture, std::array{ddm::FieldMutation{3, std::as_bytes(std::span{updated_text.data(), updated_text.size()})}}));
    const auto local_plan = std::get<ddm::WidthPlanOutcome>(ddm::plan_container_mutation(
        mixed, std::array{ddm::ContainerMutation{1, ddm::ContainerSection{1, 1, true, local_edited_s1}}},
        {}, ddm::WidthGrowthPolicy::reencode, 64 * 1024 * 1024, key_limits));
    const auto local_rebuilt = std::get<std::vector<B>>(ddm::mutate_container(
        mixed, std::array{ddm::ContainerMutation{1, ddm::ContainerSection{1, 1, true, local_edited_s1}}},
        {}, ddm::WidthGrowthPolicy::reencode, 64 * 1024 * 1024, key_limits));
    check(local_rebuilt.size() == local_plan.total_bytes, "section-local rebuild matches planned total_bytes");
    const auto rebuilt_r = std::get<DocumentReader>(DocumentReader::open_memory(local_rebuilt, key_limits));
    check(!rebuilt_r.validate_all(), "section-local rebuild validates cleanly");
    for (std::uint64_t sid : {2ULL, 3ULL, 4ULL, 5ULL}) {
        const auto before_b = std::get<std::optional<ddm::ByteView>>(mixed_r.section_bytes(sid));
        const auto after_b = std::get<std::optional<ddm::ByteView>>(rebuilt_r.section_bytes(sid));
        check(before_b && after_b && std::ranges::equal(before_b->bytes(), after_b->bytes()),
              "section-local mutation preserves sibling section bytes verbatim");
    }
    if (ddm::aes_gcm_available()) {
        const auto before_enc = std::get<std::optional<ddm::ByteView>>(mixed_r.section_bytes(6));
        const auto after_enc = std::get<std::optional<ddm::ByteView>>(rebuilt_r.section_bytes(6));
        check(before_enc && after_enc && std::ranges::equal(before_enc->bytes(), after_enc->bytes()),
              "section-local mutation preserves encrypted ciphertext bytes verbatim");
    }

    // 9.1.6: Directory 1->2B and 2->3B width growth under WidthGrowthPolicy::reject vs reencode:
    std::vector<B> small_enc_sec;
    std::vector<ddm::ContainerSection> small_secs{
        {1, 1, true, std11_plain},
        {2, 0xfe, false, opaque_payload},
    };
    if (ddm::aes_gcm_available()) {
        small_enc_sec = std::get<std::vector<B>>(
            ddm::encode_encrypted_section({3, 1, true, std11_plain}, 77, aes_key));
        small_secs.push_back({3, 1, true, small_enc_sec, true});
    }
    const auto small_c = std::get<std::vector<B>>(
        ddm::encode_container(small_secs, 64 * 1024 * 1024, key_limits));
    const auto small_r = std::get<DocumentReader>(DocumentReader::open_memory(small_c, key_limits));
    check(small_r.info().id_width == 1 && small_r.info().length_width == 1 && small_r.info().offset_width == 1,
          "initial small container uses 1-byte directory widths");

    const std::vector<B> big_blob_280(280, B{'d'});
    const auto doc_280 = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        std11_plain_defs, std::array{ddm::FieldInput{1, big_blob_280}}, {1, 1, 2, 1, 1}));
    const std::array grow_to_2b{
        ddm::ContainerMutation{300, ddm::ContainerSection{300, 1, true, doc_280}},
        ddm::ContainerMutation{301, ddm::ContainerSection{301, 1, true, std11_plain}},
    };
    const auto rej_plan = std::get<ddm::WidthPlanOutcome>(ddm::plan_container_mutation(
        small_c, grow_to_2b, {}, ddm::WidthGrowthPolicy::reject, 64 * 1024 * 1024, key_limits));
    check(rej_plan.action == ddm::WidthPlanAction::reject &&
              rej_plan.reason && rej_plan.reason->code == DocumentErrorCode::invalid_width &&
              rej_plan.id_widened && rej_plan.length_widened && rej_plan.offset_widened &&
              !rej_plan.affected_sections.empty(),
          "plan_container_mutation reports reject outcome and widened flags under policy::reject");
    check(std::get<DocumentError>(ddm::mutate_container(
              small_c, grow_to_2b, {}, ddm::WidthGrowthPolicy::reject, 64 * 1024 * 1024, key_limits)).code ==
              DocumentErrorCode::invalid_width,
          "mutate_container rejects 1->2B directory growth under WidthGrowthPolicy::reject");

    const auto ok_plan_2b = std::get<ddm::WidthPlanOutcome>(ddm::plan_container_mutation(
        small_c, grow_to_2b, {}, ddm::WidthGrowthPolicy::reencode, 64 * 1024 * 1024, key_limits));
    const auto grown_2b = std::get<std::vector<B>>(ddm::mutate_container(
        small_c, grow_to_2b, {}, ddm::WidthGrowthPolicy::reencode, 64 * 1024 * 1024, key_limits));
    check(ok_plan_2b.action == ddm::WidthPlanAction::reencode && grown_2b.size() == ok_plan_2b.total_bytes,
          "1->2B grown container matches planned total_bytes");
    const auto r_2b = std::get<DocumentReader>(DocumentReader::open_memory(grown_2b, key_limits));
    check(!r_2b.validate_all() && r_2b.info().id_width == 2 && r_2b.info().length_width == 2 &&
              r_2b.info().offset_width == 2,
          "1->2B container directory widens id, length, and offset widths to 2");
    check(std::ranges::equal(std::get<std::optional<ddm::ByteView>>(r_2b.section_bytes(2))->bytes(), opaque_payload),
          "opaque optional section preserved byte-for-byte across 1->2B directory growth");
    if (ddm::aes_gcm_available()) {
        check(std::ranges::equal(std::get<std::optional<ddm::ByteView>>(r_2b.section_bytes(3))->bytes(), small_enc_sec),
              "encrypted section preserved byte-for-byte across 1->2B directory growth");
    }

    // 2->3B directory growth (> 65535 bytes & section id >= 65536):
    const std::vector<B> big_blob_70k(70000, B{'h'});
    const auto doc_70k = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        std11_plain_defs, std::array{ddm::FieldInput{1, big_blob_70k}}, {1, 1, 3, 1, 1}));
    const std::array grow_to_3b{
        ddm::ContainerMutation{70000, ddm::ContainerSection{70000, 1, true, doc_70k}},
        ddm::ContainerMutation{70001, ddm::ContainerSection{70001, 1, true, std11_plain}},
    };
    check(std::get<DocumentError>(ddm::mutate_container(
              grown_2b, grow_to_3b, {}, ddm::WidthGrowthPolicy::reject, 64 * 1024 * 1024, key_limits)).code ==
              DocumentErrorCode::invalid_width,
          "mutate_container rejects 2->3B directory growth under WidthGrowthPolicy::reject");
    const auto ok_plan_3b = std::get<ddm::WidthPlanOutcome>(ddm::plan_container_mutation(
        grown_2b, grow_to_3b, {}, ddm::WidthGrowthPolicy::reencode, 64 * 1024 * 1024, key_limits));
    const auto grown_3b = std::get<std::vector<B>>(ddm::mutate_container(
        grown_2b, grow_to_3b, {}, ddm::WidthGrowthPolicy::reencode, 64 * 1024 * 1024, key_limits));
    const auto r_3b = std::get<DocumentReader>(DocumentReader::open_memory(grown_3b, key_limits));
    check(!r_3b.validate_all() && grown_3b.size() == ok_plan_3b.total_bytes &&
              r_3b.info().id_width == 3 && r_3b.info().length_width == 3 && r_3b.info().offset_width == 3,
          "2->3B container directory widens id, length, and offset widths to 3 cleanly");

    // Negative container checks (overlap, wrong profile, unknown required, dangling ref, missing/bad enc key):
    {
        auto overlap = small_c;
        const auto s1_off = static_cast<std::size_t>(small_r.sections()[0].offset);
        // Overwrite section 2's directory offset to collide with section 1:
        const std::size_t dir_s2_off = static_cast<std::size_t>(small_r.info().header_bytes) + 1 + (1 + 2 + 1 + 1) + 1 + 2;
        overlap[dir_s2_off] = static_cast<B>(s1_off);
        const auto overlap_r = DocumentReader::open_memory(overlap, key_limits);
        if (const auto* r = std::get_if<DocumentReader>(&overlap_r)) {
            check(r->validate_all()->code == DocumentErrorCode::invalid_structure,
                  "reject overlapping directory section extents");
        } else {
            check(std::get<DocumentError>(overlap_r).code == DocumentErrorCode::invalid_structure,
                  "reject overlapping directory section extents on open");
        }
    }
    check(std::get<DocumentError>(ddm::encode_container(std::array{
              ddm::ContainerSection{1, 1, true, schema_doc},
          })).code == DocumentErrorCode::invalid_structure,
          "reject declared child profile mismatch");
    check(std::get<DocumentError>(ddm::encode_container(std::array{
              ddm::ContainerSection{1, 0xfe, true, opaque_payload},
          })).code == DocumentErrorCode::unsupported_feature,
          "reject unknown required section profile");
    check(std::get<DocumentError>(ddm::mutate_container(
              mixed, std::array{ddm::ContainerMutation{3, std::nullopt}},
              {}, ddm::WidthGrowthPolicy::reencode, 64 * 1024 * 1024, key_limits)).code ==
              DocumentErrorCode::invalid_structure,
          "reject dangling REFERENCE when deleting referenced section");
    if (ddm::aes_gcm_available()) {
        check(std::holds_alternative<DocumentReader>(DocumentReader::open_memory(mixed)),
              "open mixed header");
        check(std::get<DocumentReader>(DocumentReader::open_memory(mixed)).validate_all()->code ==
                  DocumentErrorCode::key_unavailable,
              "encrypted section reports key_unavailable without section_key callback");
        const auto sec6 = std::ranges::find(mixed_r.sections(), 6, &ddm::SectionInfo::id);
        check(sec6 != mixed_r.sections().end(), "mixed container lists encrypted section 6");
        auto bad_tag = mixed;
        bad_tag[static_cast<std::size_t>(sec6->offset + sec6->length - 1)] ^= B{1};
        const auto tag_r = std::get<DocumentReader>(DocumentReader::open_memory(bad_tag, key_limits));
        check(tag_r.validate_all()->code == DocumentErrorCode::integrity_failure,
              "tampered AES-GCM tag inside mixed container reports integrity_failure");
    }
}

void test_automatic_width_growth(const std::filesystem::path& path) {
    // 6.1.6.1: Automatic 255->256 and 65535->65536 LEN growth via mutate_standard_fields.
    const std::array defs{
        ddm::FieldDefinition{1, "text", ddm::ValueType::string},
        ddm::FieldDefinition{2, "rec", ddm::ValueType::record},
        ddm::FieldDefinition{3, "lst", ddm::ValueType::list},
        ddm::FieldDefinition{4, "tup", ddm::ValueType::tuple},
        ddm::FieldDefinition{5, "st", ddm::ValueType::set},
        ddm::FieldDefinition{6, "mp", ddm::ValueType::map},
        ddm::FieldDefinition{7, "uni", ddm::ValueType::union_value},
        ddm::FieldDefinition{8, "dyn", ddm::ValueType::dynamic},
        ddm::FieldDefinition{9, "dec", ddm::ValueType::decimal},
        ddm::FieldDefinition{10, "tag", ddm::ValueType::unsigned_integer},
    };
    constexpr std::array dec_bytes{B{1}, B{5}, B{1}, B{0xfe}};
    constexpr std::array lst_bytes{B{1}, B{3}, B{1}, B{42}};
    constexpr std::array tup_bytes{B{2}, B{3}, B{1}, B{7}, B{5}, B{1}, B{'a'}};
    constexpr std::array set_bytes{B{1}, B{3}, B{1}, B{9}};
    constexpr std::array map_bytes{B{1}, B{5}, B{1}, B{'k'}, B{3}, B{1}, B{12}};
    constexpr std::array uni_bytes{B{3}, B{1}, B{99}};
    constexpr std::array dyn_bytes{B{7}, B{1}, B{5}, B{1}, B{0xfe}};
    constexpr std::array nested_rec{
        B{1}, B{2}, B{8}, B{2}, B{1}, B{2}, B{'h'}, B{'i'}, B{10}, B{1}, B{42},
    };
    constexpr std::array init_text{B{'o'}, B{'k'}};
    const std::array initial_fields{
        ddm::FieldInput{1, init_text},
        ddm::FieldInput{2, nested_rec},
        ddm::FieldInput{3, lst_bytes},
        ddm::FieldInput{4, tup_bytes},
        ddm::FieldInput{5, set_bytes},
        ddm::FieldInput{6, map_bytes},
        ddm::FieldInput{7, uni_bytes},
        ddm::FieldInput{8, dyn_bytes},
        ddm::FieldInput{9, dec_bytes},
    };
    const auto base = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
        defs, initial_fields, {1, 1, 1, 1, 1}));

    // Mutate to 255 bytes keeps length_width=1.
    const std::vector<B> text_255(255, B{'a'});
    const auto kept = std::get<std::vector<B>>(ddm::mutate_standard_fields(
        base, std::array{ddm::FieldMutation{1, text_255}}, ddm::WidthGrowthPolicy::reencode));
    check(std::get<DocumentReader>(DocumentReader::open_memory(kept)).info().length_width == 1,
          "255-byte mutation keeps length_width=1 under reencode policy");

    // Mutate to 256 bytes rejects under reject policy, auto-widens to length_width=2 under reencode.
    const std::vector<B> text_256(256, B{'b'});
    const std::array mut_256{ddm::FieldMutation{1, text_256}};
    check(std::get<DocumentError>(ddm::mutate_standard_fields(
                                      base, mut_256, ddm::WidthGrowthPolicy::reject))
                  .code == DocumentErrorCode::invalid_width,
          "reject policy blocks 255->256 transition");
    const auto grown_256 = std::get<std::vector<B>>(ddm::mutate_standard_fields(
        base, mut_256, ddm::WidthGrowthPolicy::reencode));
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(grown_256));
        check(!reader.validate_all() && reader.info().length_width == 2 && reader.info().id_width == 1,
              "auto-growth widens length_width=2 at 256 bytes and passes full validation");
        const auto txt = std::get<std::optional<ddm::FieldValue>>(reader.field(1));
        check(txt && txt->bytes == text_256, "256-byte string preserved verbatim");
        const auto dec = std::get<std::optional<ddm::FieldValue>>(reader.field(9));
        check(dec && dec->bytes.size() == 6, "DECIMAL byte length widened");
        const auto dec_parts = std::get<ddm::DecimalParts>(reader.decimal_parts(*dec));
        check(std::ranges::equal(dec_parts.coefficient, std::array{B{5}}) &&
                  std::ranges::equal(dec_parts.exponent, std::array{B{0xfe}}),
              "DECIMAL metadata re-encoded cleanly during automatic width growth");
        const auto dyn = std::get<std::optional<ddm::FieldValue>>(reader.field(8));
        check(dyn && dyn->type == ddm::ValueType::decimal, "DYNAMIC unwraps to DECIMAL");
        const auto dyn_parts = std::get<ddm::DecimalParts>(reader.decimal_parts(*dyn));
        check(std::ranges::equal(dyn_parts.coefficient, std::array{B{5}}) &&
                  std::ranges::equal(dyn_parts.exponent, std::array{B{0xfe}}),
              "DYNAMIC wrapping DECIMAL re-encoded cleanly");
        const auto mp = std::get<std::optional<ddm::FieldValue>>(reader.field(6));
        const auto entry = std::get<std::optional<ddm::MapEntry>>(reader.map_entry(*mp, 0));
        check(entry && entry->key.type == ddm::ValueType::string && entry->value.bytes == std::vector{B{12}},
              "MAP composite migrated cleanly");
        const auto lst = std::get<std::optional<ddm::FieldValue>>(reader.field(3));
        const auto elem = std::get<std::optional<ddm::FieldValue>>(reader.nested_at(*lst, 0));
        check(elem && elem->bytes == std::vector{B{42}}, "LIST composite migrated cleanly");
        const auto tup = std::get<std::optional<ddm::FieldValue>>(reader.field(4));
        const auto t1 = std::get<std::optional<ddm::FieldValue>>(reader.nested_at(*tup, 1));
        check(t1 && t1->type == ddm::ValueType::string && t1->bytes == std::vector{B{'a'}},
              "TUPLE composite migrated cleanly");
    }

    // Mutate to 65536 bytes auto-widens to length_width=3.
    const std::vector<B> text_65536(65536, B{'c'});
    const auto grown_65536 = std::get<std::vector<B>>(ddm::mutate_standard_fields(
        base, std::array{ddm::FieldMutation{1, text_65536}}, ddm::WidthGrowthPolicy::reencode));
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(grown_65536));
        check(!reader.validate_all() && reader.info().length_width == 3,
              "auto-growth widens length_width=3 at 65536 bytes");
    }

    // 6.1.6.2 & 6.1.6.3.1: Nested replace_standard_record_field triggering width growth + ID widening.
    {
        const std::vector<B> nested_253(253, B{'z'});
        constexpr std::array<std::uint64_t, 3> rec_path{2, 2, 1};
        check(std::get<DocumentError>(ddm::replace_standard_record_field(
                                          base, rec_path, nested_253, ddm::WidthGrowthPolicy::reject))
                      .code == DocumentErrorCode::invalid_width,
              "nested replace reject policy refuses length overflow");
        const auto nested_grown = std::get<std::vector<B>>(ddm::replace_standard_record_field(
            base, rec_path, nested_253, ddm::WidthGrowthPolicy::reencode));
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(nested_grown));
        check(!reader.validate_all() && reader.info().length_width == 2,
              "nested replace auto-widens length_width=2 and migrates outer RECORD framing");
        const auto f2 = std::get<std::optional<ddm::FieldValue>>(reader.field(2));
        const auto sub2 = std::get<std::optional<ddm::FieldValue>>(reader.nested_field(*f2, 2));
        const auto sub1 = std::get<std::optional<ddm::FieldValue>>(reader.nested_field(*sub2, 1));
        const auto sib = std::get<std::optional<ddm::FieldValue>>(reader.nested_field(*sub2, 10));
        check(sub1 && sub1->bytes == nested_253 && sib && sib->bytes == std::vector{B{42}},
              "nested RECORD replacement preserves untouched sibling and updates ancestor lengths");

        // Independent ID widening via declaring ID 256 alongside renames/mutations.
        constexpr std::array wide_u{B{17}};
        const std::array new_decl{ddm::FieldDefinition{256, "wide_id", ddm::ValueType::unsigned_integer}};
        const std::array rename_ten{ddm::FieldRename{10, "renamed_tag"}};
        const std::array set_wide{ddm::FieldMutation{256, wide_u}};
        const auto id_grown = std::get<std::vector<B>>(ddm::edit_standard_fields(
            base, new_decl, rename_ten, set_wide, ddm::WidthGrowthPolicy::reencode));
        const auto id_reader = std::get<DocumentReader>(DocumentReader::open_memory(id_grown));
        check(!id_reader.validate_all() && id_reader.info().id_width == 2 &&
                  id_reader.info().length_width == 1 && id_reader.info().type_width == 1 &&
                  id_reader.field_definition(10)->name == "renamed_tag" &&
                  std::get<std::optional<ddm::FieldValue>>(id_reader.field(256))->bytes == std::vector{B{17}},
              "edit_standard_fields independently widens id_width=2 while preserving composites");

        // Custom type > 255 preserved while id_width widens independently.
        constexpr ddm::TypeRegistryIdentity catalog{{B{1}}, 1};
        const std::array custom_types{
            ddm::TypeDefinition{0x0100, {B{2}}, 1, ddm::ValueType::unsigned_integer, "ns", "cu"}};
        const auto type_env = std::get<ddm::FeatureEnvelope>(ddm::encode_type_registry(catalog, custom_types));
        const std::array type_feats{type_env};
        const std::array custom_defs{ddm::FieldDefinition{1, "c", static_cast<ddm::ValueType>(0x0100)}};
        const auto custom_doc = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
            custom_defs, std::array{ddm::FieldInput{1, wide_u}}, {1, 2, 1, 1, 1}, type_feats));
        const std::array decl_custom_257{ddm::FieldDefinition{257, "c2", static_cast<ddm::ValueType>(0x0100)}};
        const auto custom_widened = std::get<std::vector<B>>(ddm::edit_standard_fields(
            custom_doc, decl_custom_257, {}, std::array{ddm::FieldMutation{257, wide_u}},
            ddm::WidthGrowthPolicy::reencode));
        const auto cw_reader = std::get<DocumentReader>(DocumentReader::open_memory(custom_widened));
        check(!cw_reader.validate_all() && cw_reader.info().id_width == 2 &&
                  cw_reader.info().type_width == 2 &&
                  std::get<std::optional<ddm::FieldValue>>(cw_reader.field(257))->bytes == std::vector{B{17}},
              "custom type definitions >255 survive automatic id_width growth");
    }

    // 6.1.6.3.2: REFERENCE width migration via reencode_container_section.
    {
        constexpr std::array ref_payload{B{9}};
        const std::array ref_defs{ddm::FieldDefinition{1, "target_sec", ddm::ValueType::reference}};
        const std::array ref_vals{ddm::FieldInput{1, ref_payload}};
        const std::array ref_sections{ddm::ContainerFieldSection{7, true, ref_defs, ref_vals, {1, 1, 1, 1, 1}}};
        const std::array target_sections{ddm::ContainerSection{9, 1, true, fixture}};
        const auto container = std::get<std::vector<B>>(
            ddm::encode_container_with_fields(target_sections, ref_sections));

        const auto widened_container = std::get<std::vector<B>>(
            ddm::reencode_container_section(container, 7, {2, 1, 1, 2, 1}));
        const auto cr = std::get<DocumentReader>(DocumentReader::open_memory(widened_container));
        check(!cr.validate_all(), "reencoded REFERENCE container validates completely");
        const auto sec7 = std::get<std::optional<DocumentReader>>(cr.section(7));
        check(sec7 && sec7->info().ref_width == 2 && sec7->info().id_width == 2,
              "section 7 migrated to id_width=2, ref_width=2");
        const auto rval = std::get<std::optional<ddm::FieldValue>>(sec7->field(1));
        check(rval && rval->type == ddm::ValueType::reference &&
                  rval->bytes == std::vector{B{9}, B{0}},
              "REFERENCE ID bytes re-encoded cleanly from 1 byte to 2 bytes");
        const auto resolved = std::get<DocumentReader>(sec7->resolve_reference(*rval));
        check_document(resolved);

        check(std::get<DocumentError>(ddm::reencode_container_section(container, 999, {2, 1, 1, 2, 1})).code ==
                  DocumentErrorCode::invalid_structure,
              "reencode_container_section rejects absent section");
    }

    // 6.1.6.3.3 & 6.1.6.4: Reject unknown context-dependent framing and preserve existing file on failure.
    {
        const std::array opq_defs{
            ddm::FieldDefinition{1, "opq", ddm::ValueType::opaque},
            ddm::FieldDefinition{2, "s", ddm::ValueType::string},
        };
        const auto opq_doc = std::get<std::vector<B>>(ddm::encode_standard_document_v1_1(
            opq_defs, std::array{ddm::FieldInput{1, init_text}}, {1, 1, 1, 1, 1}));
        check(std::get<DocumentError>(ddm::mutate_standard_fields(
                                          opq_doc, std::array{ddm::FieldMutation{2, text_256}},
                                          ddm::WidthGrowthPolicy::reencode))
                      .code == DocumentErrorCode::unsupported_feature,
              "auto-growth rejects widening when ValueType::opaque exists");

        const auto dest = path.parent_path() / "ddm-auto-growth-atomic.ddm";
        std::filesystem::remove(dest);
        check(!ddm::publish_document(dest, base), "publish baseline standard document");
        const auto failed = ddm::mutate_standard_fields(
            base, mut_256, ddm::WidthGrowthPolicy::reject);
        check(std::holds_alternative<DocumentError>(failed), "rejected growth returns error");
        std::ifstream verify(dest, std::ios::binary);
        const std::vector<char> chars{std::istreambuf_iterator<char>(verify), std::istreambuf_iterator<char>()};
        verify.close();
        const auto disk_bytes = std::as_bytes(std::span{chars});
        check(std::ranges::equal(disk_bytes, base),
              "rejected or failed auto-growth leaves published destination file intact");
        std::filesystem::remove(dest);
    }
}

void test_persistent_type_registry() {
    constexpr ddm::TypeRegistryIdentity catalog{{B{1}}, 4};
    const auto make = [&](std::uint16_t id, std::string_view space, std::string_view name,
                          std::uint64_t revision, std::span<const B> payload) {
        const std::array types{ddm::TypeDefinition{id, {B{2}}, revision, ddm::ValueType::unsigned_integer,
                                                  space, name}};
        const auto descriptor = std::get<ddm::FeatureEnvelope>(ddm::encode_type_registry(catalog, types));
        const std::array fields{ddm::StandardField{1, "number", static_cast<ddm::ValueType>(id), payload}};
        return ddm::encode_standard_fields_v1_1(fields, std::array{descriptor}, {1, 2, 1, 1, 1});
    };
    constexpr std::array wide{B{42}, B{0}};
    constexpr std::array narrow{B{42}};
    const auto first = std::get<std::vector<B>>(make(300, "example.telemetry", "Count", 1, wide));
    const auto second = std::get<std::vector<B>>(make(400, "example.telemetry", "Total", 1, narrow));
    const auto distinct = std::get<std::vector<B>>(make(300, "example.billing", "Count", 1, narrow));
    const auto newer = std::get<std::vector<B>>(make(300, "example.telemetry", "Count", 2, narrow));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(first));
    const auto other = std::get<DocumentReader>(DocumentReader::open_memory(second));
    const auto foreign = std::get<DocumentReader>(DocumentReader::open_memory(distinct));
    const auto revision = std::get<DocumentReader>(DocumentReader::open_memory(newer));
    const auto definition = reader.type_definition(300);
    check(!reader.validate_all() && reader.type_registry()->revision == 4 && definition &&
          definition->name == "Count" && definition->name_space == "example.telemetry" &&
          definition->base == ddm::ValueType::unsigned_integer, "read persistent custom type declarations");
    const auto canonical = [](const DocumentReader& input) {
        const auto value = std::get<std::optional<ddm::FieldValue>>(input.field(1));
        return std::get<std::vector<B>>(input.canonical_bytes(*value));
    };
    check(canonical(reader) == canonical(other) && canonical(reader) != canonical(foreign) &&
          canonical(reader) != canonical(revision), "use stable type identity instead of local ID or display name");
    const auto widened = std::get<std::vector<B>>(ddm::reencode_standard_fields(first, {2, 3, 3, 2, 2}));
    const auto widened_reader = std::get<DocumentReader>(DocumentReader::open_memory(widened));
    check(canonical(widened_reader) == canonical(reader) &&
          widened_reader.features()[0].payload == reader.features()[0].payload,
          "preserve fixed-framing type descriptors during width changes");
    check(std::get<DocumentError>(ddm::reencode_standard_fields(first, {1, 1, 1, 1, 1})).code ==
          DocumentErrorCode::invalid_width, "reject narrowing that cannot represent a registered type ID");
    check(std::get<DocumentError>(make(300, "example.telemetry", "Count", 1, {})).code ==
          DocumentErrorCode::invalid_structure, "validate a custom value using its base type");
    const std::array duplicate{
        ddm::TypeDefinition{300, {B{2}}, 1, ddm::ValueType::string, "example", "Text"},
        ddm::TypeDefinition{400, {B{2}}, 1, ddm::ValueType::string, "example", "Other"},
    };
    check(std::get<DocumentError>(ddm::encode_type_registry(catalog, duplicate)).code ==
          DocumentErrorCode::invalid_structure, "reject duplicate logical type identity");
}

// 6.2.7. Independent variable and fixed vectors in standard-list.md.
void test_list_conversion_batch() {
    using Bytes = std::vector<B>;
    using Layout = ddm::SequenceLayout;
    using Kind = ddm::ListMutationKind;
    using Edit = ddm::ListMutation;
    using Type = ddm::ValueType;
    using Code = DocumentErrorCode;
    const Bytes header{B{68},B{68},B{77},B{0},B{1},B{0},B{1},B{0},B{1},B{1},
                       B{2},B{1},B{2},B{1},B{18},B{0},B{0},B{0}};
    auto variable = header, fixed = header;
    variable.insert(variable.end(),{B{1},B{2},B{0},B{3},B{1},B{0},B{255},B{2},B{0},B{0},B{1}});
    fixed.insert(fixed.end(),{B{2},B{2},B{0},B{3},B{3},B{0},B{255},B{0},B{0},B{0},B{0},B{1}});
    const auto uint = Type::unsigned_integer;
    const Bytes a{B{255}}, b{B{0},B{1}}, padded{B{255},B{0},B{0}}, large{B{0},B{0},B{1}};
    const std::array edits{Edit{Kind::replace,0,0,{uint,padded}},
                           Edit{Kind::replace,1,0,{uint,large},ddm::RecordValueInput{uint,b}}};
    const auto original = variable;
    ddm::SequenceBudgets caps{2*sizeof(ddm::FieldValue)+3,fixed.size()};
    check(std::get<Bytes>(ddm::mutate_standard_list_as(variable,edits,Layout::fixed,caps))==fixed,
          "independent fixed encoding at exact caps");
    for (int mode=0; mode<4; ++mode) {
        auto limits = caps;
        if (mode==0) --limits.max_output_bytes;
        if (mode==1) --limits.max_materialized_bytes;
        ddm::ReadLimits read;
        read.context = ddm::OperationContext::create({.max_work=mode==2 ? 0u : UINT64_MAX});
        if (mode==3) read.context->cancel();
        auto result = ddm::mutate_standard_list_as(variable,edits,Layout::fixed,limits,
            ddm::WidthGrowthPolicy::reject,read);
        check(std::get<DocumentError>(result).code==(mode==3 ? Code::cancelled : Code::resource_limit) &&
              !read.context->usage().live_allocated_bytes && variable==original,"conversion failure cleanup");
    }
    const Bytes longer{B{1},B{2},B{3},B{4}};
    const std::array append{Edit{Kind::append,0,0,{uint,longer}}};
    check(std::get<DocumentError>(ddm::mutate_standard_list(fixed,append)).code==Code::invalid_width,
          "implicit fixed edit preserves stride");
    auto result = std::get<Bytes>(ddm::mutate_standard_list_as(fixed,append,Layout::variable));
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(result));
    check(result[18]==B{1} && !reader.validate_all() &&
          std::get<std::optional<ddm::FieldValue>>(reader.at(2))->bytes==longer,"fixed to variable");
    const Edit mixed{Kind::append,0,0,{Type::string,b},{},true};
    const std::array repair{mixed,Edit{Kind::erase,2,0,{},mixed.value}};
    check(std::get<Bytes>(ddm::mutate_standard_list_as(variable,repair,Layout::variable))==variable,
          "guard sees transient value");
    auto stale = repair;
    stale[1].expected = ddm::RecordValueInput{uint,a};
    check(std::get<DocumentError>(ddm::mutate_standard_list_as(variable,stale,Layout::variable)).code==
          Code::conflict && variable==original,"late conflict");
    check(std::get<DocumentError>(ddm::mutate_standard_list_as(variable,std::array{mixed},Layout::variable)).code==
          Code::invalid_structure,"explicit target wins over fallback");
    check(std::get<DocumentError>(ddm::mutate_standard_list_as(variable,{},Layout::dictionary)).code==
          Code::unsupported_feature,"reject packed target");
    fixed.pop_back();
    check(std::holds_alternative<DocumentError>(ddm::mutate_standard_list_as(fixed,
          std::array{Edit{Kind::clear}},Layout::variable)),"clear cannot hide invalid input");
}

// 6.2.7.1. Independent list-registry.md and an ordered envelope derivative.
void test_ordered_list_edits() {
    using Bytes = std::vector<B>;
    using Layout = ddm::SequenceLayout;
    using Kind = ddm::ListMutationKind;
    using Type = ddm::ValueType;
    constexpr auto golden = std::to_array<unsigned char>({
        68,68,77,0,1,1,1,0,1,1,1,1,1,1,34,0,0,
        1,0,1,10,0,0,0,1,2,5,5,1,115,9,3,1,110,
        0,1,16,8,2,9,2,0,1,5,1,65});
    const auto bytes = std::as_bytes(std::span{golden});
    const Bytes original(bytes.begin(),bytes.end());
    check(std::get<Bytes>(ddm::mutate_standard_list(original,{}))==original,"list registry fixture");
    Bytes ordered=original;
    const Bytes before{B{254},B{255},B{0},B{2},B{0},B{0},B{0},B{0},B{255}};
    const Bytes after{B{8},B{0},B{0},B{0},B{0},B{0},B{0}};
    ordered.insert(ordered.begin()+34,after.begin(),after.end());
    ordered.insert(ordered.begin()+17,before.begin(),before.end());
    ordered[14]=B{50};
    check(std::get<Bytes>(ddm::mutate_standard_list(ordered,{}))==ordered,"ordered list no-op");
    const auto source=std::get<DocumentReader>(DocumentReader::open_memory(ordered));
    const ddm::SequenceBudgets precise{sizeof(ddm::FieldValue)+8,ordered.size()};
    check(std::get<Bytes>(ddm::repack_sequence_bounded(source,ddm::Profile::standard,
          Layout::heterogeneous,precise))==ordered &&
          std::get<Bytes>(ddm::mutate_standard_list_bounded(ordered,{},precise))==ordered,
          "bounded registry metadata");
    Bytes first(original.end()-8,original.end()), second=first;
    second.back()=B{66};
    const std::array append{ddm::ListMutation{Kind::append,0,0,{Type::record,second}}};
    for (auto mode : {Layout::heterogeneous,Layout::variable,Layout::fixed,Layout::adaptive,Layout::offsets}) {
        auto packed=std::get<Bytes>(ddm::repack_sequence(source,ddm::Profile::standard,mode));
        auto edited=std::get<Bytes>(ddm::mutate_standard_list(packed,append));
        for (auto target : {Layout::heterogeneous,Layout::variable,Layout::fixed,Layout::adaptive,Layout::offsets}) {
            const auto before = packed;
            const auto converted = std::get<Bytes>(ddm::mutate_standard_list_as(packed,append,target));
            auto result = std::get<DocumentReader>(DocumentReader::open_memory(converted));
            auto rows = std::get<std::vector<ddm::FieldValue>>(result.list_values());
            check(packed==before && converted[50]==static_cast<B>(target) &&
                  std::equal(ordered.begin(),ordered.begin()+50,converted.begin()) &&
                  !result.validate_all() && rows.size()==2 && rows[0].type==Type::record &&
                  rows[1].type==Type::record && rows[0].bytes==first && rows[1].bytes==second,
                  "6.2.7 atomic registered conversion");
            if (target==mode) check(converted==edited,"explicit source layout");
        }
        check(edited.size()>50 && std::equal(ordered.begin(),ordered.begin()+50,edited.begin()) &&
              edited[50]==static_cast<B>(mode),"ordered list edit header");
        auto reader=std::get<DocumentReader>(DocumentReader::open_memory(edited));
        auto values=std::get<std::vector<ddm::FieldValue>>(reader.list_values());
        check(!reader.validate_all() && values.size()==2 && values[0].bytes==first &&
              values[1].bytes==second && values[1].type==Type::record,"ordered list items");
        if (mode==Layout::heterogeneous) {
            auto expected=ordered;
            expected[51]=B{2};
            expected.insert(expected.end(),{B{16},B{8}});
            expected.insert(expected.end(),second.begin(),second.end());
            check(edited==expected,"ordered list full bytes");
        }
    }
    auto malformed=ordered;
    malformed[34]=B{3}; // descriptor declaration count exceeds available bytes
    check(std::holds_alternative<DocumentError>(ddm::mutate_standard_list(malformed,append)),
          "malformed ordered metadata");
    const std::array types{ddm::TypeDefinition{300,{B{2}},1,Type::unsigned_integer,"org.test","Count"}};
    const auto catalog=std::get<ddm::FeatureEnvelope>(ddm::encode_type_registry({{B{1}},4},types));
    const ddm::FeatureEnvelope registry{1,true,{B{1},B{2},B{5},B{5},B{0},B{1},B{115},
                                                B{9},B{3},B{0},B{1},B{110}}};
    const std::vector<ddm::RecordValueInput> full(255,{Type::record,first});
    auto make_full=[&](std::span<const ddm::FeatureEnvelope> features) {
        return std::get<Bytes>(ddm::encode_sequence(ddm::Profile::standard,Layout::variable,
            Type::record,full,{1,2,1,1,1},65536,features));
    };
    auto narrow=make_full(std::array{catalog,registry});
    check(std::get<DocumentError>(ddm::mutate_standard_list(narrow,append,ddm::WidthGrowthPolicy::reject)).code==
          DocumentErrorCode::invalid_width,"ordered reject growth");
    const auto grown=std::get<Bytes>(ddm::mutate_standard_list(narrow,append));
    auto widened=std::get<DocumentReader>(DocumentReader::open_memory(grown));
    auto sequence=widened.features();
    const Bytes descriptor{B{1},B{2},B{0},B{5},B{5},B{0},B{1},B{0},B{115},
                           B{9},B{3},B{0},B{1},B{0},B{110}};
    auto values=std::get<std::vector<ddm::FieldValue>>(widened.list_values());
    check(!widened.validate_all() && widened.info().length_width==2 && sequence.size()==2 &&
          sequence[0].id==2 && sequence[0].required && sequence[0].payload==catalog.payload &&
          sequence[1].id==1 && sequence[1].required && sequence[1].payload==descriptor &&
          values.size()==256 && values.front().bytes.back()==B{65} && values.back().bytes.back()==B{66},
          "ordered registry growth");
    auto opaque=make_full(std::array{ddm::FeatureEnvelope{17,false,{}},registry});
    check(std::get<DocumentError>(ddm::mutate_standard_list(opaque,append)).code==
          DocumentErrorCode::unsupported_feature,"opaque growth rejected");
    check(std::get<DocumentError>(ddm::mutate_standard_list_as(opaque,append,Layout::variable)).code==
          DocumentErrorCode::unsupported_feature,"opaque conversion growth rejected");
    const std::array empty{ddm::RecordValueInput{Type::string,{}}};
    const auto text = std::get<Bytes>(ddm::encode_sequence(ddm::Profile::standard,Layout::variable,
        Type::string,empty,{1,1,1,1,1}));
    const std::array add_null{ddm::ListMutation{Kind::append,0,0,{Type::null,{}}}};
    const auto nullable = std::get<Bytes>(ddm::mutate_standard_list_as(text,add_null,Layout::offsets));
    auto valid = std::get<DocumentReader>(DocumentReader::open_memory(nullable));
    auto slots = std::get<std::vector<ddm::FieldValue>>(valid.list_values());
    check(slots.size()==2 && slots[0].type==Type::string && slots[0].bytes.empty() &&
          slots[1].type==Type::null && !valid.validate_all(),"empty and null remain distinct");
    check(std::get<DocumentError>(ddm::mutate_standard_list_as(nullable,{},Layout::variable)).code==
          DocumentErrorCode::invalid_structure,"nullable requires bitmap");
    for (auto kind : {Kind::clear,Kind::erase}) {
        const std::array remove{ddm::ListMutation{kind}};
        const auto typed = std::get<Bytes>(ddm::mutate_standard_list_as(nullable,remove,Layout::offsets));
        auto retained = std::get<DocumentReader>(DocumentReader::open_memory(typed));
        check(retained.list_element_type()==Type::string && !retained.validate_all() &&
              std::get<DocumentError>(ddm::mutate_standard_list_as(nullable,remove,Layout::heterogeneous)).code==
                  DocumentErrorCode::invalid_structure,"preserve empty or all-null declaration");
    }
}

// 6.2.7.2. Equal output lengths isolate the cost of shifting item views.
void test_list_edit_budgets() {
    using Bytes = std::vector<B>;
    using Kind = ddm::ListMutationKind;
    using Edit = ddm::ListMutation;
    using Type = ddm::ValueType;
    using Code = DocumentErrorCode;
    using Policy = ddm::WidthGrowthPolicy;
    const Bytes text{B{'A'}}, other{B{'B'}};
    const std::vector<ddm::RecordValueInput> items(128,{Type::string,text});
    const auto source=std::get<Bytes>(ddm::encode_sequence(ddm::Profile::standard,
        ddm::SequenceLayout::variable,Type::string,items,{1,1,1,1,1}));
    const auto saved=source;
    auto run=[&](std::span<const Edit> edits,ddm::OperationLimits caps={},
                 std::optional<Code> failure={},bool cancel=false) {
        ddm::ReadLimits limits;
        limits.max_value_bytes=1;
        limits.context=ddm::OperationContext::create(caps);
        if (cancel) limits.context->cancel();
        auto result=ddm::mutate_standard_list(source,edits,Policy::reencode,65536,limits);
        const auto usage=limits.context->usage();
        check(!usage.live_allocated_bytes && source==saved,"list edit release and immutability");
        if (failure) {
            const auto* error=std::get_if<DocumentError>(&result);
            check(error && error->code==*failure,"list edit rejection");
        } else check(std::holds_alternative<Bytes>(result),"list edit success");
        return usage;
    };
    const std::array same{Edit{Kind::move,0,0}};
    const std::array far{Edit{Kind::move,0,127}};
    const auto base=run(same);
    const auto moved=run(far);
    check(moved.work==base.work+127 && run(std::array{Edit{Kind::move,127,0}}).work==moved.work &&
          run(std::array{Edit{Kind::move,0,1}}).work==base.work+1,"list shift budget");
    run(far,{.max_work=moved.work-1},Code::resource_limit);
    run(far,{.max_work=moved.work});
    run(far,{},Code::cancelled,true);
    const std::array insert{Edit{Kind::insert,0,0,{Type::string,other}}};
    const auto peak=run(insert);
    check(peak.work==run(std::array{Edit{Kind::insert,128,0,{Type::string,other}}}).work+128 &&
          run(std::array{Edit{Kind::erase,0}}).work==run(std::array{Edit{Kind::erase,127}}).work+127,
          "list insert and erase costs");
    run(insert,{.max_live_allocated_bytes=peak.peak_allocated_bytes-1},Code::resource_limit);
    run(insert,{.max_live_allocated_bytes=peak.peak_allocated_bytes});
    run(insert,{.max_output_bytes=source.size()},Code::resource_limit);
    run(std::array{insert[0],Edit{Kind::move,0,129}},{},Code::invalid_structure);
    run(std::array{Edit{static_cast<Kind>(255)}},{},Code::invalid_structure);
    const Bytes large{B{'A'},B{'B'}};
    run(std::array{Edit{Kind::erase,0,0,{},ddm::RecordValueInput{Type::string,large}}},
        {},Code::resource_limit);
    const std::array batch{insert[0],Edit{Kind::move,0,126},Edit{Kind::move,126,3},
                           Edit{Kind::erase,1}};
    auto edited=std::get<Bytes>(ddm::mutate_standard_list(source,batch));
    auto reader=std::get<DocumentReader>(DocumentReader::open_memory(edited));
    auto values=std::get<std::vector<ddm::FieldValue>>(reader.list_values());
    check(values.size()==128 && values[2].bytes==other && values[3].bytes==text,"list move order");
}

// 6.2.7.3. Independent packed-dictionary.md and packed-rle.md vectors.
void test_sequence_budgets() {
    using Bytes = std::vector<B>;
    using Layout = ddm::SequenceLayout;
    using Profile = ddm::Profile;
    using Code = DocumentErrorCode;
    auto wire=[](unsigned profile,std::initializer_list<unsigned> body) {
        Bytes result{B{68},B{68},B{77},B{0},B{1},B{1},static_cast<B>(profile),B{0},
                     B{1},B{1},B{2},B{1},B{2},B{1},B{18},B{0},B{0},B{0}};
        for (auto n : body) result.push_back(static_cast<B>(n));
        return result;
    };
    const auto dict=wire(3,{9,3,0,5,2,0,1,0,65,2,0,66,67,1,0,1});
    const auto offsets=wire(1,{4,3,0,5,0,0,0,2,0,3,0,5,0,66,67,65,66,67});
    const auto runs=wire(3,{7,5,0,3,2,0,3,0,1,0,42,2,0,2,0,0,1});
    auto source=std::get<DocumentReader>(DocumentReader::open_memory(dict));
    const auto clear=std::array{ddm::ListMutation{ddm::ListMutationKind::clear}};
    const auto empty=wire(1,{4,0,0,5,0,0,0});
    check(std::get<Bytes>(ddm::repack_sequence(source,Profile::standard,Layout::offsets))==offsets,
          "independent offset result");
    check(std::get<DocumentError>(ddm::repack_sequence(source,Profile::standard,Layout::offsets,
          offsets.size())).code==Code::resource_limit,"single cap repack");
    check(std::get<DocumentError>(ddm::mutate_standard_list(offsets,clear,ddm::WidthGrowthPolicy::reencode,
          empty.size())).code==Code::resource_limit,"single cap clear");
    using Limits = ddm::SequenceBudgets;
    const auto expanded=3*sizeof(ddm::FieldValue)+5;
    const Limits exact{expanded,offsets.size()};
    auto convert=[&](Limits caps,std::shared_ptr<ddm::OperationContext> ctx={}) {
        return ddm::repack_sequence_bounded(source,Profile::standard,Layout::offsets,caps,ctx);
    };
    auto ctx=ddm::OperationContext::create();
    check(std::get<Bytes>(convert(exact,ctx))==offsets && !ctx->usage().live_allocated_bytes &&
          ctx->usage().peak_allocated_bytes>=expanded+3*sizeof(ddm::RecordValueInput)+offsets.size(),
          "independent exact conversion");
    for (auto caps : {Limits{0,36},Limits{expanded-1,36},Limits{expanded,35},Limits{expanded,0}})
        check(std::get<DocumentError>(convert(caps)).code==Code::resource_limit,"independent limits");
    auto tight=ddm::OperationContext::create({.max_live_allocated_bytes=expanded});
    check(std::get<DocumentError>(convert(exact,tight)).code==Code::resource_limit &&
          !tight->usage().live_allocated_bytes,"decoded storage overlaps planning");
    ctx->cancel();
    check(std::get<DocumentError>(convert(exact,ctx)).code==Code::cancelled,"cancelled repack");
    auto rle=std::get<DocumentReader>(DocumentReader::open_memory(runs));
    check(std::get<Bytes>(ddm::repack_sequence_bounded(rle,Profile::packed,Layout::run_length,
          {5*sizeof(ddm::FieldValue)+7,runs.size()}))==runs,"independent run bytes");
    auto repeated=wire(3,{7,0,16,3,1,0,0,16,1,0,42});
    auto many=std::get<DocumentReader>(DocumentReader::open_memory(repeated));
    const auto need=4096*(sizeof(ddm::FieldValue)+1);
    check(std::get<DocumentError>(ddm::repack_sequence_bounded(many,Profile::packed,Layout::run_length,
          {need-1,repeated.size()})).code==Code::resource_limit &&
          std::get<Bytes>(ddm::repack_sequence_bounded(many,Profile::packed,Layout::run_length,
          {need,repeated.size()}))==repeated,"bounded repeated expansion");
    auto bad=dict;
    bad.back()=B{2};
    auto invalid=std::get<DocumentReader>(DocumentReader::open_memory(bad));
    check(std::holds_alternative<DocumentError>(ddm::repack_sequence_bounded(
          invalid,Profile::standard,Layout::offsets,exact)),"invalid dictionary reference");
    auto bad_run=runs;
    bad_run[24]=B{0};
    check(std::holds_alternative<DocumentError>(DocumentReader::open_memory(bad_run)),"zero run");
    check(std::get<Bytes>(ddm::mutate_standard_list_bounded(offsets,clear,{expanded,25}))==empty &&
          std::get<Bytes>(ddm::mutate_standard_list_bounded(empty,{},{0,25}))==empty,"empty list caps");
    const auto input=wire(1,{1,2,0,5,1,0,65,1,0,66});
    auto reader=std::get<DocumentReader>(DocumentReader::open_memory(input));
    const auto cost=2*(sizeof(ddm::FieldValue)+1);
    for (auto mode : {Layout::heterogeneous,Layout::variable,Layout::fixed,Layout::adaptive,Layout::offsets}) {
        auto bytes=std::get<Bytes>(ddm::repack_sequence(reader,Profile::standard,mode));
        const auto saved=bytes;
        const auto target=std::get<Bytes>(ddm::mutate_standard_list(bytes,clear));
        auto edit=[&](Limits caps, bool cancel=false) {
            ddm::ReadLimits limits;
            limits.context=ddm::OperationContext::create();
            if (cancel) limits.context->cancel();
            auto result=ddm::mutate_standard_list_bounded(bytes,clear,caps,ddm::WidthGrowthPolicy::reencode,limits);
            check(!limits.context->usage().live_allocated_bytes && bytes==saved,"edit release");
            return result;
        };
        check(std::get<DocumentError>(edit({cost-1,target.size()})).code==Code::resource_limit &&
              std::get<DocumentError>(edit({cost,target.size()-1})).code==Code::resource_limit &&
              std::get<DocumentError>(edit({cost,target.size()},true)).code==Code::cancelled &&
              std::get<Bytes>(edit({cost,target.size()}))==target,"bounded clear retry");
    }
    const Bytes wrong{B{67}};
    const std::array stale{ddm::ListMutation{ddm::ListMutationKind::erase,0,0,{},
        ddm::RecordValueInput{ddm::ValueType::string,wrong}}};
    check(std::get<DocumentError>(ddm::mutate_standard_list_bounded(input,stale,{cost,64})).code==
          Code::conflict,"bounded stale guard");
    auto nullable=wire(1,{4,2,0,5,1,2,0,0,0,0,0,0});
    auto mixed=std::get<DocumentReader>(DocumentReader::open_memory(nullable));
    check(std::get<Bytes>(ddm::repack_sequence_bounded(mixed,Profile::standard,Layout::offsets,
          {2*sizeof(ddm::FieldValue),nullable.size()}))==nullable,"NULL and empty remain distinct");
}

// 6.2.7.4. Compare identical cardinalities under different prefix costs.
void test_compressed_work() {
    using Bytes = std::vector<B>;
    using Layout = ddm::SequenceLayout;
    using Code = DocumentErrorCode;
    using Type = ddm::ValueType;
    auto encode=[](Layout mode,std::size_t size,ddm::OperationLimits caps={},
                   std::optional<Code> failure={}) {
        Bytes left(size,B{65}), right=left;
        right.back()=B{66};
        const ddm::RecordValueInput a{Type::bytes,left}, b{Type::bytes,right}, empty{Type::bytes,{}};
        const std::array values{b,b,a,b,empty,empty};
        auto ctx=ddm::OperationContext::create(caps);
        auto result=ddm::encode_sequence(ddm::Profile::packed,mode,Type::bytes,values,
                                         {1,1,2,1,2},65536,{},ctx);
        auto usage=ctx->usage();
        check(!usage.live_allocated_bytes,"compressed scratch release");
        if (failure) {
            const auto* error=std::get_if<DocumentError>(&result);
            check(error && error->code==*failure,"compressed cap rejection");
        } else {
            const auto& bytes=std::get<Bytes>(result);
            auto reader=std::get<DocumentReader>(DocumentReader::open_memory(bytes));
            auto stored=std::get<std::vector<ddm::FieldValue>>(reader.list_values());
            check(stored.size()==values.size() && bytes[22]==(mode==Layout::dictionary ? B{3} : B{4}),
                  "compressed cardinality");
            for (std::size_t i=0;i<values.size();++i)
                check(std::ranges::equal(values[i].bytes,stored[i].bytes),"compressed ordinal");
            if (mode==Layout::dictionary) {
                constexpr std::array indices{B{0},B{0},B{1},B{0},B{2},B{2}};
                check(std::equal(indices.begin(),indices.end(),bytes.end()-6),"first occurrence dictionary");
            }
        }
        return usage;
    };
    for (auto mode : {Layout::run_length,Layout::dictionary}) {
        const auto small=encode(mode,1);
        const auto large=encode(mode,4096);
        check(large.work>=small.work+3*4095,"compressed comparison charge");
        encode(mode,4096,{.max_work=large.work-1},Code::resource_limit);
        encode(mode,4096,{.max_work=large.work});
        encode(mode,4096,{.max_live_allocated_bytes=large.peak_allocated_bytes-1},Code::resource_limit);
        encode(mode,4096,{.max_live_allocated_bytes=large.peak_allocated_bytes});
    }
}

// 6.2.7.5. Independent ddm-conformance/fixtures/packed-bits.md.
void test_sequence_bits() {
    using Bytes = std::vector<B>;
    using Type = ddm::ValueType;
    using Layout = ddm::SequenceLayout;
    using Profile = ddm::Profile;
    using Item = ddm::RecordValueInput;
    constexpr auto mode = Layout::bit_packed;
    constexpr auto uint_type = Type::unsigned_integer;
    const Bytes golden{B{68},B{68},B{77},B{0},B{1},B{1},B{3},B{0},B{1},B{1},
        B{2},B{1},B{2},B{1},B{18},B{0},B{0},B{0},B{8},B{4},B{0},B{3},B{3},B{209},B{9}};
    const Bytes one{B{1}}, two{B{2}}, seven{B{7}}, four{B{4}};
    const std::array values{Item{uint_type,one},Item{uint_type,two},Item{uint_type,seven},Item{uint_type,four}};
    const ddm::MetadataWidths widths{1,1,2,1,2};
    auto direct=ddm::encode_sequence(Profile::packed,mode,uint_type,values,widths,golden.size());
    check(std::holds_alternative<Bytes>(direct) && std::get<Bytes>(direct)==golden,"independent mode 8 target");
    using Code = ddm::DocumentErrorCode;
    auto padded=golden;
    padded.back()|=B{128};
    check(std::get<DocumentError>(DocumentReader::open_memory(padded)).code==Code::invalid_structure &&
          std::get<DocumentError>(DocumentReader::open_memory(std::span{golden}.first(24))).code==
          Code::truncated_input,"mode 8 padding and extent");
    constexpr auto expansion=4*(sizeof(ddm::FieldValue)+1);
    const auto variable=std::get<Bytes>(ddm::encode_sequence(
        Profile::standard,Layout::variable,uint_type,values,widths));
    for (auto layout : {Layout::heterogeneous,Layout::variable,Layout::fixed,Layout::adaptive,
                        Layout::offsets,Layout::run_length,Layout::dictionary}) {
        const auto profile=layout==Layout::run_length || layout==Layout::dictionary ?
                           Profile::packed : Profile::standard;
        const auto bytes=std::get<Bytes>(ddm::encode_sequence(profile,layout,uint_type,values,widths));
        const auto source=std::get<DocumentReader>(DocumentReader::open_memory(bytes));
        auto limited=[&](ddm::SequenceBudgets caps) {
            return ddm::repack_sequence_bounded(source,Profile::packed,mode,caps);
        };
        check(std::get<DocumentError>(limited({expansion-1,25})).code==Code::resource_limit &&
              std::get<DocumentError>(limited({expansion,24})).code==Code::resource_limit &&
              std::get<Bytes>(limited({expansion,25}))==golden &&
              std::get<Bytes>(ddm::repack_sequence(source,Profile::packed,mode))==golden,
              "bounded conversion matrix");
        if (layout==Layout::dictionary) {
            auto bad=bytes;
            bad.back()=B{4};
            auto invalid=std::get<DocumentReader>(DocumentReader::open_memory(bad));
            check(std::holds_alternative<DocumentError>(ddm::repack_sequence(
                  invalid,Profile::packed,mode)),"mode 8 invalid source ordinal");
        }
    }
    const auto encoded=std::get<DocumentReader>(DocumentReader::open_memory(golden));
    check(std::get<Bytes>(ddm::repack_sequence(encoded,Profile::standard,Layout::variable))==variable,
          "unpack minimal UINT");
    auto attempt=[&](ddm::OperationLimits limits,std::optional<Code> failure={},bool cancel=false) {
        auto ctx=ddm::OperationContext::create(limits);
        if (cancel) ctx->cancel();
        auto result=ddm::encode_sequence(Profile::packed,mode,uint_type,values,widths,25,{},ctx);
        auto usage=ctx->usage();
        check(!usage.live_allocated_bytes,"mode 8 storage release");
        if (failure) {
            const auto* error=std::get_if<DocumentError>(&result);
            check(error && error->code==*failure,"mode 8 limit");
        } else check(std::get<Bytes>(result)==golden,"mode 8 fresh retry");
        return usage;
    };
    auto peak=attempt({});
    attempt({.max_work=peak.work-1},Code::resource_limit);
    attempt({.max_live_allocated_bytes=24},Code::resource_limit);
    attempt({.max_output_bytes=24},Code::resource_limit);
    attempt({},Code::cancelled,true);
    attempt({.max_output_bytes=25,.max_live_allocated_bytes=25,.max_work=peak.work});
    const std::array features{ddm::FeatureEnvelope{17,false,{B{255},B{0}}},
                              ddm::FeatureEnvelope{1,true,{B{1},B{1},B{0},B{9},B{3},B{1},B{0},B{110}}},
                              ddm::FeatureEnvelope{7,false,{}}};
    const auto input=std::get<Bytes>(ddm::encode_sequence(
        Profile::standard,Layout::variable,uint_type,values,widths,128,features));
    const auto saved=input;
    const auto original=std::get<DocumentReader>(DocumentReader::open_memory(input));
    const auto converted=std::get<Bytes>(ddm::repack_sequence(original,Profile::packed,mode));
    auto expected=input;
    expected[6]=B{3};
    expected.resize(static_cast<std::size_t>(original.info().header_bytes));
    expected.insert(expected.end(),golden.begin()+18,golden.end());
    check(input==saved && converted==expected,"mode 8 envelope order");
    for (auto id : {2,500}) {
        const std::array unsupported{ddm::FeatureEnvelope{static_cast<std::uint16_t>(id),true,{}}};
        check(std::holds_alternative<DocumentError>(ddm::encode_sequence(
              Profile::packed,mode,uint_type,values,widths,128,unsupported)),"mode 8 required metadata");
    }
}

void test_packed_widths() {
    using Bytes = std::vector<B>;
    using Type = ddm::ValueType;
    using Item = ddm::RecordValueInput;
    using Code = DocumentErrorCode;
    constexpr auto mode=ddm::SequenceLayout::bit_packed;
    constexpr auto profile=ddm::Profile::packed;
    constexpr auto u=Type::unsigned_integer;
    constexpr ddm::MetadataWidths narrow{1,1,1,1,1};
    for (unsigned bits=1;bits<=64;++bits) {
        const auto maximum=UINT64_MAX >> (64-bits);
        const std::array<std::uint64_t,5> numbers{maximum,0,1,maximum>>1,maximum};
        std::array<Bytes,5> storage;
        std::array<Item,5> values{};
        for (std::size_t i=0;i<numbers.size();++i) {
            auto value=numbers[i];
            do {
                storage[i].push_back(static_cast<B>(value & 255));
                value>>=8;
            } while (value);
            values[i]={u,storage[i]};
        }
        auto encoded=std::get<Bytes>(ddm::encode_sequence(profile,mode,u,values,narrow));
        const auto dedicated=std::get<ddm::EncodedPackedUInt>(ddm::encode_packed_uint(
            numbers,1024,{},{},ddm::PackedUIntLayout::bit_packed));
        check(encoded==dedicated.bytes && encoded[20]==static_cast<B>(bits) &&
              encoded.size()==21+(5*bits+7)/8,"all packed widths");
        auto reader=std::get<DocumentReader>(DocumentReader::open_memory(encoded));
        for (std::size_t i=0;i<values.size();++i) {
            auto item=std::get<std::optional<ddm::FieldValue>>(reader.at(i));
            check(item && item->type==u && item->bytes==storage[i],"packed minimal UINT");
        }
    }
    const Bytes zeros(17,B{0});
    const Item zero{u,zeros};
    std::vector<Item> many(255,zero);
    auto packed=std::get<Bytes>(ddm::encode_sequence(profile,mode,u,many,narrow));
    check(packed[20]==B{1} && packed.size()==53 && packed.back()==B{0},"padded zero");
    many.push_back(zero);
    check(std::get<DocumentError>(ddm::encode_sequence(profile,mode,u,many,narrow)).code==
          Code::invalid_width,"no implicit count growth");
    auto wide=std::get<Bytes>(ddm::encode_sequence(profile,mode,u,many,{3,3,3,3,3}));
    auto reader=std::get<DocumentReader>(DocumentReader::open_memory(wide));
    check(!reader.validate_all() && wide.size()==59 && wide[26]==B{1} &&
          std::get<std::optional<ddm::FieldValue>>(reader.at(255))->bytes==Bytes{B{0}},
          "non-native count and type");
    auto empty=std::get<Bytes>(ddm::encode_sequence(profile,mode,u,{},narrow));
    check(empty.size()==21 && empty.back()==B{1},"typed empty bits");
    Bytes excess(9,B{0});
    excess.back()=B{1};
    for (auto item : {Item{u,excess},Item{u,{}},Item{Type::null,{}},Item{Type::integer,zeros}}) {
        check(std::holds_alternative<DocumentError>(ddm::encode_sequence(
              profile,mode,u,std::array{zero,item},narrow)),"incompatible packed value");
    }
    check(std::holds_alternative<DocumentError>(ddm::encode_sequence(
          profile,mode,Type::string,{},narrow)) &&
          std::holds_alternative<DocumentError>(ddm::encode_sequence(
          ddm::Profile::standard,mode,u,{},narrow)),"unsupported packed target");
}

// 8.1.4.1. Independent packed-rle.md, packed-bits.md and packed-dictionary.md.
void test_packed_visits(std::filesystem::path file) {
    using Bytes = std::vector<B>;
    using Type = ddm::ValueType;
    using Code = DocumentErrorCode;
    auto packed=[](std::initializer_list<unsigned> body) {
        Bytes bytes{B{68},B{68},B{77},B{0},B{1},B{1},B{3},B{0},B{1},B{1},B{2},B{1},B{2},B{1},B{18},B{0},B{0},B{0}};
        for (auto n : body) bytes.push_back(static_cast<B>(n));
        return bytes;
    };
    const auto runs=packed({7,5,0,3,2,0,3,0,1,0,42,2,0,2,0,0,1});
    const auto bits=packed({8,4,0,3,3,209,9});
    const auto dict=packed({9,3,0,5,2,0,1,0,65,2,0,66,67,1,0,1});
    file += ".packed-visits";
    auto verify=[&](const Bytes& bytes,Type type,const std::vector<Bytes>& expected) {
        {
            std::ofstream out(file,std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
            check(out.good(),"packed visit file");
        }
        for (bool disk : {false,true}) {
            auto reader=std::get<DocumentReader>(disk ? DocumentReader::open_file(file) :
                                                       DocumentReader::open_memory(bytes));
            std::size_t count=0;
            auto error=reader.visit_list([&](auto i,const auto& value) {
                check(i==count && i<expected.size() && value.type==type && value.bytes==expected[count],
                      "packed visit ordinal");
                ++count;
                return true;
            });
            check(!error && count==expected.size(),"packed visit count");
        }
        check(std::filesystem::remove(file),"packed visit cleanup");
    };
    const Bytes a{B{42}}, b{B{0},B{1}};
    verify(runs,Type::unsigned_integer,{a,a,a,b,b});
    verify(bits,Type::unsigned_integer,{{B{1}},{B{2}},{B{7}},{B{4}}});
    verify(dict,Type::string,{{B{66},B{67}},{B{65}},{B{66},B{67}}});
    for (const auto* bytes : {&runs,&bits,&dict}) {
        auto reader=std::get<DocumentReader>(DocumentReader::open_memory(*bytes,{.max_validation_nodes=1}));
        std::size_t count=0;
        auto error=reader.visit_list([&](auto,const auto&) { ++count; return true; });
        check(error && error->code==Code::resource_limit && error->path.logical_index==1 && count==1,
              "packed visit nodes");
        check(!reader.visit_list([](auto,const auto&) { return false; }),"packed visit stop");
    }
    verify(packed({7,0,0,3,0,0}),Type::unsigned_integer,{});
    verify(packed({8,0,0,3,1}),Type::unsigned_integer,{});
    verify(packed({9,0,0,5,0,0}),Type::string,{});
    verify(packed({8,2,0,3,64,0,0,0,0,0,0,0,0,255,255,255,255,255,255,255,255}),
           Type::unsigned_integer,{{B{0}},Bytes(8,B{255})});
    auto late=[&](const Bytes& bytes,Code code,std::size_t ordinal) {
        auto reader=std::get<DocumentReader>(DocumentReader::open_memory(bytes));
        std::size_t count=0;
        check(!reader.visit_list([&](auto,const auto&) { return ++count<ordinal; }) && count==ordinal,
              "packed stop before corrupt tail");
        count=0;
        auto error=reader.visit_list([&](auto,const auto&) { ++count; return true; });
        check(error && error->code==code && error->path.logical_index==ordinal && count==ordinal,
              "packed corrupt tail ordinal");
    };
    auto broken=dict;
    broken.back()=B{2};
    late(broken,Code::invalid_structure,2);
    auto invalid=dict;
    invalid[26]=B{255};
    late(invalid,Code::invalid_utf8,1);
    auto text=runs;
    text[21]=B{5};
    text.back()=B{255};
    late(text,Code::invalid_utf8,3);
    auto unused=invalid;
    unused[32]=B{1};
    auto reader=std::get<DocumentReader>(DocumentReader::open_memory(unused));
    check(!reader.visit_list([](auto,const auto&) { return true; }) && reader.validate_all(),
          "unused entry requires full validation");
    for (const auto* bytes : {&runs,&bits,&dict}) {
        ddm::ReadLimits limits;
        limits.context=ddm::OperationContext::create();
        auto active=std::get<DocumentReader>(DocumentReader::open_memory(*bytes,limits));
        auto baseline=limits.context->usage().live_allocated_bytes;
        auto error=active.visit_list([&](auto i,const auto&) {
            check(i==0,"stop after cancellation");
            limits.context->cancel();
            return true;
        });
        check(error && error->code==Code::cancelled && error->path.logical_index==1 &&
              limits.context->usage().live_allocated_bytes==baseline,"packed cancellation release");
        const auto cap=bytes==&runs ? 3u : bytes==&bits ? 4u : 5u;
        for (auto budget : {cap-1,cap}) {
            auto limited=std::get<DocumentReader>(DocumentReader::open_memory(*bytes,
                {.max_validation_bytes=budget}));
            auto result=limited.visit_list([](auto,const auto&) { return true; });
            check(budget==cap ? !result : result && result->code==Code::resource_limit,
                  "packed cumulative bytes");
        }
    }
    auto repeated=packed({7,255,255,3,1,0,255,255,2,0,42,0});
    std::size_t reads=0, delivered=0;
    ddm::ReadLimits limits;
    limits.context=ddm::OperationContext::create({.max_live_allocated_bytes=16384});
    limits.trace_read=[&](auto offset,auto size) { if (offset==28 && size==2) ++reads; };
    auto large=std::get<DocumentReader>(DocumentReader::open_memory(repeated,limits));
    const auto baseline=limits.context->usage().live_allocated_bytes;
    const Bytes padded{B{42},B{0}};
    reads=0;
    auto error=large.visit_list([&](auto i,const auto& value) {
        check(i==delivered++ && value.bytes==padded &&
              limits.context->usage().live_allocated_bytes>=baseline+2,"live run value");
        return true;
    });
    check(!error && reads==1 && delivered==65535 &&
          limits.context->usage().live_allocated_bytes==baseline,"single run payload read");
}

void test_plan_uint() {
    using Layout = ddm::PackedUIntLayout;
    using Plan = ddm::PackedUIntPlan;
    using Code = DocumentErrorCode;
    using Context = ddm::OperationContext;
    const std::array<std::uint64_t, 4> values{1, 1, 256, 7};
    const auto plan = std::get<Plan>(ddm::plan_packed_uint(values));
    check(plan.fixed_bytes == 29 && plan.variable_bytes == 29 && plan.run_length_bytes == 31 &&
          plan.bit_packed_bytes == 26 && plan.layout == Layout::bit_packed,
          "independent packed-choice costs");
    const std::array feature{ddm::FeatureEnvelope{513, false, {B{1}, B{2}}}};
    check(std::get<Plan>(ddm::plan_packed_uint(values, 35, feature)).selected_bytes() == 35,
          "feature header and payload");
    const auto compare = [](std::span<const std::uint64_t> input,
                            std::span<const ddm::FeatureEnvelope> features = {}) {
        const auto automatic = std::get<Plan>(ddm::plan_packed_uint(input, 4096, features));
        for (auto mode : {Layout::fixed, Layout::variable, Layout::run_length, Layout::bit_packed}) {
            const auto cost = std::get<Plan>(ddm::plan_packed_uint(input, 4096, features, {}, mode));
            const auto length = cost.selected_bytes();
            const auto encoded = std::get<ddm::EncodedPackedUInt>(
                ddm::encode_packed_uint(input, length, features, {}, mode));
            check(cost.layout == mode && encoded.plan.layout == mode && encoded.bytes.size() == length &&
                  cost.fixed_bytes == automatic.fixed_bytes && cost.variable_bytes == automatic.variable_bytes &&
                  cost.bit_packed_bytes == automatic.bit_packed_bytes &&
                  cost.run_length_bytes == automatic.run_length_bytes, "forced cost and emission");
            check(std::holds_alternative<Plan>(ddm::plan_packed_uint(input, length, features, {}, mode)) &&
                  std::get<DocumentError>(ddm::plan_packed_uint(input, length - 1, features, {}, mode)).code ==
                      Code::resource_limit, "selected cap");
        }
        return automatic.layout;
    };
    check(compare({}) == Layout::fixed && compare(std::array<std::uint64_t, 1>{255}) == Layout::fixed,
          "empty and tied fixed");
    compare(values, feature);
    check(compare(std::array<std::uint64_t, 5>{1, 2, 3, 4, UINT64_MAX}) == Layout::variable,
          "variable outlier");
    for (auto count : {255u, 256u}) {
        check(compare(std::vector<std::uint64_t>(count, 256)) == Layout::run_length, "run count width");
    }
    const std::array invalid{ddm::FeatureEnvelope{0, false, {}}};
    check(std::get<DocumentError>(ddm::plan_packed_uint(values, 64, invalid)).code == Code::invalid_structure &&
          std::get<DocumentError>(ddm::plan_packed_uint(values, 64, {}, {}, static_cast<Layout>(9))).code ==
              Code::unsupported_feature, "invalid planning inputs");
    const std::vector<std::uint64_t> large(65536, 128);
    auto context = Context::create({.max_output_bytes = 0, .max_live_allocated_bytes = 0});
    check(std::get<Plan>(ddm::plan_packed_uint(large, 100000, {}, context, Layout::fixed)).selected_bytes()
              == 65563, "large fixed estimate");
    const auto usage = context->usage();
    check(usage.work == large.size() && !usage.output_bytes && !usage.peak_allocated_bytes &&
          std::get<DocumentError>(ddm::encode_packed_uint(large, 100000, {}, context, Layout::fixed)).code ==
              Code::resource_limit, "planning avoids emission budget");
    context = Context::create({.max_work = 3});
    check(std::get<DocumentError>(ddm::plan_packed_uint(values, 64, {}, context)).code ==
          Code::resource_limit, "short plan work");
    context->cancel();
    check(std::get<DocumentError>(ddm::plan_packed_uint({}, 64, {}, context)).code ==
          Code::cancelled, "cancel empty plan");
}

void test_reader_plan() {
    using Bytes = std::vector<B>;
    using Layout = ddm::PackedUIntLayout;
    using Plan = ddm::PackedUIntPlan;
    using Code = DocumentErrorCode;
    using Context = ddm::OperationContext;
    const auto open = [](const Bytes& data, ddm::ReadLimits limits = {}) {
        return std::get<DocumentReader>(DocumentReader::open_memory(data, limits));
    };
    const auto compare = [&](const Bytes& bytes, std::span<const std::uint64_t> values) {
        const auto reader = open(bytes);
        for (auto mode : std::array<std::optional<Layout>, 5>{
                 std::nullopt, Layout::fixed, Layout::variable, Layout::bit_packed, Layout::run_length}) {
            const auto expected = std::get<Plan>(ddm::plan_packed_uint(values, 4096, {}, {}, mode));
            const auto size = expected.selected_bytes();
            const auto actual = std::get<Plan>(ddm::plan_packed_uint_list(reader, size, mode));
            const auto encoded = std::get<ddm::EncodedPackedUInt>(
                ddm::encode_packed_uint(values, size, {}, {}, mode));
            const auto direct = std::get<ddm::EncodedPackedUInt>(
                ddm::encode_packed_uint_list(reader, size, mode));
            check(direct.bytes == encoded.bytes && direct.plan.layout == expected.layout &&
                  direct.plan.selected_bytes() == size, "reader emission parity");
            check(std::get<DocumentError>(ddm::encode_packed_uint_list(reader, size - 1, mode)).code ==
                  Code::resource_limit, "reader emission cap");
            check(actual.layout == expected.layout && actual.selected_bytes() == encoded.bytes.size() &&
                  actual.variable_bytes == expected.variable_bytes && actual.fixed_bytes == expected.fixed_bytes &&
                  actual.run_length_bytes == expected.run_length_bytes &&
                  actual.bit_packed_bytes == expected.bit_packed_bytes, "reader plan parity");
            check(std::get<DocumentError>(ddm::plan_packed_uint_list(reader, size - 1, mode)).code ==
                  Code::resource_limit, "reader plan cap");
        }
    };
    const std::array<std::uint64_t, 4> values{1, 1, 256, 7};
    auto list = [](std::initializer_list<unsigned> body) {
        Bytes bytes{B{68},B{68},B{77},B{0},B{1},B{1},B{3},B{0},B{1},B{1},B{1},B{1},B{1},B{1},B{17},B{0},B{0}};
        for (auto n : body) bytes.push_back(static_cast<B>(n));
        return bytes;
    };
    const auto bits = list({8,4,3,9,1,2,0,60,0});
    // The raw packing API does not extend the DDM 1.1 mode 8 descriptor.
    const auto wide = list({8,1,3,65,0,0,0,0,0,0,0,0,1});
    check(std::get<DocumentError>(DocumentReader::open_memory(wide)).code == Code::invalid_width,
          "reject 65-bit mode 8 even with a complete payload");
    const auto independent = std::get<Plan>(ddm::plan_packed_uint_list(open(bits)));
    check(independent.bit_packed_bytes == 26 && independent.fixed_bytes == 29 &&
          independent.variable_bytes == 29 && independent.run_length_bytes == 31,
          "independent reader costs");
    compare(bits, values);
    check(std::get<ddm::EncodedPackedUInt>(ddm::encode_packed_uint_list(open(bits))).bytes == bits,
          "independent mode 8 emission");
    compare(list({9,4,3,3,1,1,2,0,1,1,7,0,0,1,2}), values);
    compare(list({7,4,3,4,1,1,1,1,2,1,0,1,2,0,1,1,1,7}), values);
    auto standard = list({1,4,3,1,1,1,1,2,0,1,1,7});
    standard[6] = B{1};
    compare(standard, values);
    compare(list({1,0,3}), {});
    for (auto count : {255u, 256u}) {
        std::vector<std::uint64_t> input(count, 1);
        input.back() = UINT64_MAX;
        for (auto mode : {Layout::fixed, Layout::variable, Layout::run_length}) {
            compare(std::get<ddm::EncodedPackedUInt>(
                ddm::encode_packed_uint(input, 4096, {}, {}, mode)).bytes, input);
        }
    }
    for (const auto& invalid : {list({1,0,5}), list({1,1,5,1,65}), list({1,1,3,9,0,0,0,0,0,0,0,0,1})}) {
        check(std::get<DocumentError>(ddm::encode_packed_uint_list(open(invalid))).code ==
              Code::unsupported_feature, "unsupported emission type or width");
        check(std::get<DocumentError>(ddm::plan_packed_uint_list(open(invalid))).code ==
              Code::unsupported_feature, "unsupported reader type or width");
    }
    const std::array feature{ddm::FeatureEnvelope{513, false, {B{42}}}};
    const auto tagged = std::get<ddm::EncodedPackedUInt>(ddm::encode_packed_uint(values, 64, feature));
    check(std::get<DocumentError>(ddm::plan_packed_uint_list(open(tagged.bytes))).code == Code::unsupported_feature &&
          std::get<DocumentError>(ddm::plan_packed_uint_list(open(bits), 64, static_cast<Layout>(9))).code ==
              Code::unsupported_feature, "unsupported feature and request");
    const auto fields = std::get<DocumentReader>(DocumentReader::open_memory(fixture));
    check(std::get<DocumentError>(ddm::plan_packed_uint_list(fields)).code == Code::unsupported_feature,
          "unsupported reader root");
    const auto damaged = list({9,1,3,2,1,1,0,0});
    const auto unused = open(damaged);
    const auto corrupt = unused.validate_all();
    check(corrupt && std::get<DocumentError>(ddm::encode_packed_uint_list(unused)).code == corrupt->code,
          "reject unused dictionary entry before emission");
    check(corrupt && std::get<DocumentError>(ddm::plan_packed_uint_list(unused)).code == corrupt->code,
          "unused dictionary entry");
    const std::vector<std::uint64_t> repeated(65535, 42);
    const auto runs = std::get<ddm::EncodedPackedUInt>(ddm::encode_packed_uint(repeated));
    ddm::ReadLimits limits;
    limits.context = Context::create({.max_output_bytes = 0, .max_live_allocated_bytes = 16384});
    const auto reader = open(runs.bytes, limits);
    const auto baseline = limits.context->usage();
    const auto result = std::get<Plan>(ddm::plan_packed_uint_list(reader));
    const auto usage = limits.context->usage();
    check(result.selected_bytes() == runs.bytes.size() && !usage.output_bytes &&
          usage.live_allocated_bytes == baseline.live_allocated_bytes &&
          usage.work >= baseline.work + repeated.size(), "bounded reader plan");
    check(std::get<DocumentError>(ddm::encode_packed_uint_list(reader)).code == Code::resource_limit &&
          limits.context->usage().live_allocated_bytes == baseline.live_allocated_bytes,
          "reader emission output limit");
    limits.context->cancel();
    check(std::get<DocumentError>(ddm::encode_packed_uint_list(reader)).code == Code::cancelled,
          "cancel reader emission");
    check(std::get<DocumentError>(ddm::plan_packed_uint_list(reader)).code == Code::cancelled,
          "cancel reader plan");
    limits.context = Context::create({.max_output_bytes = runs.bytes.size(), .max_live_allocated_bytes = 16384});
    const auto bounded = open(runs.bytes, limits);
    const auto before = limits.context->usage();
    check(std::get<ddm::EncodedPackedUInt>(ddm::encode_packed_uint_list(bounded)).bytes == runs.bytes &&
          limits.context->usage().output_bytes == runs.bytes.size() &&
          limits.context->usage().live_allocated_bytes == before.live_allocated_bytes,
          "bounded reader emission");
    limits.context = Context::create({.max_work = usage.work});
    const auto short_work = open(runs.bytes, limits);
    check(std::get<DocumentError>(ddm::encode_packed_uint_list(short_work)).code == Code::resource_limit &&
          !limits.context->usage().output_bytes, "second pass work limit");
    limits.context = Context::create({.max_work = 1024});
    check(std::get<DocumentError>(ddm::plan_packed_uint_list(open(runs.bytes, limits))).code ==
          Code::resource_limit, "reader plan work");
}

void test_registered_sequence() {
    constexpr auto golden = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 30, 0,
        0, 1, 0, 1, 6, 0, 0, 0, 1, 1, 7, 3, 1, 'n',
        1, 1, 0x10, 4, 1, 7, 1, 42,
    });
    constexpr std::array record{B{1}, B{7}, B{1}, B{42}};
    const std::array items{ddm::RecordValueInput{ddm::ValueType::record, record}};
    const std::array registry{ddm::FieldDefinition{7, "n", ddm::ValueType::unsigned_integer}};
    const auto encoded = std::get<std::vector<B>>(ddm::encode_registered_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::variable, ddm::ValueType::record,
        items, registry, {1, 1, 1, 1, 1}));
    check(std::ranges::equal(encoded, std::as_bytes(std::span{golden})), "match list registry wire bytes");
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(encoded));
    check(!reader.validate_all() && reader.features()[0].required && reader.field_definition(7)->name == "n",
          "open the required list registry in its owning document");
    const auto outer = std::get<std::optional<ddm::FieldValue>>(reader.at(0));
    const auto nested = std::get<std::optional<ddm::FieldValue>>(reader.nested_field(*outer, 7));
    check(nested && nested->bytes == std::vector{B{42}}, "infer a nested field type from list context");

    auto invalid = encoded;
    invalid[24] = B{2};
    check(std::get<DocumentError>(DocumentReader::open_memory(invalid)).code ==
              DocumentErrorCode::unsupported_feature, "reject unknown registry descriptor version");
    invalid[24] = B{1};
    invalid[19] = B{0};
    const auto opaque = std::get<DocumentReader>(DocumentReader::open_memory(invalid));
    check(!opaque.features()[0].required && opaque.field_registry().empty() &&
          opaque.validate_all()->code == DocumentErrorCode::invalid_structure,
          "retain the optional envelope without resolving declarations");
    invalid[19] = B{1};
    invalid[25] = B{2};
    check(std::get<DocumentError>(DocumentReader::open_memory(invalid)).code ==
              DocumentErrorCode::truncated_input, "keep declarations within the feature extent");
}

void test_registry_only_definitions() {
    const std::array registry{ddm::FieldDefinition{1, "r", ddm::ValueType::record},
                              ddm::FieldDefinition{2, "n", ddm::ValueType::unsigned_integer},
                              ddm::FieldDefinition{3, "n", ddm::ValueType::boolean}};
    constexpr std::array record_bytes{B{1}, B{2}, B{1}, B{42}};
    const std::array values{ddm::FieldInput{1, record_bytes}};
    const auto output = std::get<std::vector<B>>(
        ddm::encode_standard_document_v1_1(registry, values, {1, 1, 1, 1, 1}));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(output));
    check(reader.info().entry_count == 1, "registry-only definition does not add a root field");
    const auto definitions = reader.field_registry();
    check(definitions.size() == 3 && definitions[0].name == "r" && definitions[1].id == 2,
          "enumerate declarations in wire order including nested-only fields");
    const auto* nested_definition = reader.field_definition(2);
    check(nested_definition && nested_definition->type_id == static_cast<unsigned>(ddm::ValueType::unsigned_integer) &&
          nested_definition->name == "n", "find an absent root field's declaration by ID");
    check(!reader.field_definition(4) && reader.field_ids("n") == std::vector<std::uint64_t>{2, 3},
          "preserve ambiguous names without changing stable IDs");
    check(reader.field_ids("absent").empty(), "report absent field names");
    const auto record = std::get<std::optional<ddm::FieldValue>>(reader.field(1)).value();
    const auto nested = std::get<std::optional<ddm::FieldValue>>(reader.nested_field(record, 2));
    check(nested && nested->bytes == std::vector{B{42}}, "write nested-only registered field");
    check(!std::get<std::optional<ddm::FieldValue>>(reader.field(2)), "preserve root absence");
    const auto failure = std::get<DocumentError>(ddm::encode_standard_document_v1_1(
        std::span{registry}.first(1), values, {1, 1, 1, 1, 1}));
    check(failure.code == DocumentErrorCode::invalid_structure, "reject unresolved nested definition");
}

}  // namespace

void test_authenticated_blob() {
    constexpr ddm::BlobIdentity identity{B{1}};
    constexpr ddm::Aes256Key key{B{42}};
    constexpr std::array first{B{1}, B{2}};
    constexpr std::array last{B{3}, B{4}};
    const std::array chunks{ddm::BlobCodecChunk{first},
                            ddm::BlobCodecChunk{last, ddm::zstd_available()
                                ? ddm::CompressionCodec::zstd : ddm::CompressionCodec::none}};
    auto encoded = ddm::encode_authenticated_blob(chunks, identity, 9, key, 255);
    if (!ddm::aes_gcm_available()) {
        check(std::get<DocumentError>(encoded).code == DocumentErrorCode::provider_unavailable,
              "authenticated blob needs an AES-GCM provider");
        return;
    }
    auto wire = std::get<std::vector<B>>(std::move(encoded));
    auto opened = DocumentReader::open_memory(wire);
    auto reader = std::get<DocumentReader>(std::move(opened));
    check(reader.blob_identity() == identity &&
          std::get<DocumentError>(reader.blob_range(0, 1)).code == DocumentErrorCode::key_unavailable,
          "inspect authenticated blob metadata without disclosing payload");
    ddm::ReadLimits limits;
    limits.blob_key = [](std::uint64_t id) -> std::optional<ddm::Aes256Key> {
        return id == 9 ? std::optional{ddm::Aes256Key{B{42}}} : std::nullopt;
    };
    reader = std::get<DocumentReader>(DocumentReader::open_memory(wire, limits));
    check(std::get<std::vector<B>>(reader.blob_range(1, 2)) == std::vector{B{2}, B{3}} &&
          !reader.validate_all(), "authenticate raw and compressed chunks before returning data");
    auto corrupted = wire;
    corrupted[19] ^= B{1}; // First identity byte is authenticated by each chunk.
    reader = std::get<DocumentReader>(DocumentReader::open_memory(corrupted, limits));
    check(std::get<DocumentError>(reader.blob_range(0, 1)).code == DocumentErrorCode::integrity_failure,
          "reject a changed blob identity despite a valid ciphertext CRC");
}

void test_hybrid_schema() {
    const auto bytes = std::to_array<unsigned char>({
        'D', 'D', 'M', 0, 1, 1, 2, 0, 1, 1, 1, 1, 1, 1, 17, 0, 0,
        12, 2, 7, 2, 2, 1, 0x1b, 2, 0x0b, 2, 3, 1, 5, 1, 42,
        15, 1, 1, 1, 4, 0, 0, 0, 0, 0, 0, 0, 5, 'A', 'B', 'C',
        11, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    });
    const auto wire = std::as_bytes(std::span{bytes});
    auto opened = DocumentReader::open_memory(wire);
    check(std::holds_alternative<DocumentReader>(opened), "open hybrid capacity schema");
    const auto& reader = std::get<DocumentReader>(opened);
    check(!reader.validate_all(), "validate hybrid record framing");
    const auto first = std::get<std::optional<ddm::FieldValue>>(reader.record_field(0, 1));
    const auto null = std::get<std::optional<ddm::FieldValue>>(reader.record_field(1, 1));
    const auto absent = std::get<std::optional<ddm::FieldValue>>(reader.record_field(0, 2));
    const auto resolved = std::get<std::optional<ddm::FieldValue>>(reader.resolved_record_field(1, 2));
    check(first && first->type == ddm::ValueType::string && first->bytes == std::vector{B{'A'}, B{'B'}, B{'C'}} &&
          null && null->type == ddm::ValueType::null && !absent && resolved &&
          resolved->bytes == std::vector{B{42}}, "preserve overflow, null, absence and defaults");
    constexpr std::array input{B{5}, B{'A'}, B{'B'}, B{'C'}};
    constexpr std::array default_bytes{B{42}};
    const std::array fields{
        ddm::SchemaFieldInput{1, ddm::ValueType::dynamic, 2, true, true, {}, true},
        ddm::SchemaFieldInput{2, ddm::ValueType::unsigned_integer, 1, true, false,
                              ddm::RecordValueInput{ddm::ValueType::unsigned_integer, default_bytes}},
    };
    const std::array first_row{std::optional{ddm::RecordValueInput{ddm::ValueType::dynamic, input}},
                               std::optional<ddm::RecordValueInput>{}};
    const std::array second_row{std::optional{ddm::RecordValueInput{ddm::ValueType::null, {}}},
                                std::optional<ddm::RecordValueInput>{}};
    const std::array rows{ddm::RecordInput{first_row}, ddm::RecordInput{second_row}};
    const auto encoded = ddm::encode_schema_records(
        {7, 2}, fields, rows, ddm::SchemaLayout::hybrid_capacity, {1, 1, 1, 1, 1});
    check(std::holds_alternative<std::vector<B>>(encoded) &&
          std::ranges::equal(std::get<std::vector<B>>(encoded), wire), "write the hybrid golden layout");
    auto invalid = bytes;
    invalid[43] = 1;  // First byte of the missing second slot's inline area.
    opened = DocumentReader::open_memory(std::as_bytes(std::span{invalid}));
    check(std::get<DocumentReader>(opened).validate_all()->code == DocumentErrorCode::invalid_structure,
          "reject nonzero padding in a missing hybrid slot");
}

void test_operation_context_and_diagnostics(const std::filesystem::path& path) {
    const auto dir = path.has_parent_path() ? path.parent_path() : std::filesystem::current_path();
    const auto mapped_path = dir / "context-mapped.ddm";
    const auto cancel_path = dir / "context-cancelled.ddm";
    std::filesystem::remove(mapped_path);
    std::filesystem::remove(cancel_path);

    // 2.3.3.1: aggregate input and node accounting across container sections.
    const std::array children{ddm::ContainerSection{1, 1, true, fixture},
                              ddm::ContainerSection{2, 1, true, fixture}};
    const auto encoded = std::get<std::vector<B>>(ddm::encode_container(children));
    ddm::OperationLimits cross_limits;
    cross_limits.max_input_bytes = 100'000;
    cross_limits.max_nodes = 100;
    auto cross_ctx = ddm::OperationContext::create(cross_limits);
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(encoded, {.context = cross_ctx}));
        check(!reader.validate_all(), "validate container under shared OperationContext");
        const auto usage = cross_ctx->usage();
        const auto rem = cross_ctx->remaining();
        check(usage.input_bytes > 0 && usage.nodes >= 8 &&
                  rem.input_bytes == cross_limits.max_input_bytes - usage.input_bytes &&
                  rem.nodes == cross_limits.max_nodes - usage.nodes,
              "account aggregate input, nodes, and remaining budget");
    }
    ddm::OperationLimits node_cap;
    node_cap.max_nodes = 5;
    auto short_nodes_ctx = ddm::OperationContext::create(node_cap);
    const auto short_nodes_reader =
        std::get<DocumentReader>(DocumentReader::open_memory(encoded, {.context = short_nodes_ctx}));
    const auto nodes_err = short_nodes_reader.validate_all();
    check(nodes_err && nodes_err->code == DocumentErrorCode::resource_limit &&
              nodes_err->offset >= short_nodes_reader.sections()[1].offset,
          "do not reset node budget at section boundary");

    ddm::OperationLimits tiny_in;
    tiny_in.max_input_bytes = 2;
    const auto in_res = DocumentReader::open_memory(encoded, {.context = ddm::OperationContext::create(tiny_in)});
    check(std::holds_alternative<DocumentError>(in_res) &&
              std::get<DocumentError>(in_res).code == DocumentErrorCode::resource_limit,
          "enforce max_input_bytes on open_memory");

    // 2.3.3.2 & 2.3.3.2.1-2.3.3.2.3: allocation and retained leases without double-counting.
    ddm::OperationLimits alloc_cap;
    alloc_cap.max_allocated_bytes = 1;
    check(std::get<DocumentError>(DocumentReader::open_memory(
              encoded, {.context = ddm::OperationContext::create(alloc_cap)})).code ==
              DocumentErrorCode::resource_limit,
          "reject metadata allocation before building indexes");

    auto alloc_ctx = ddm::OperationContext::create();
    {
        const auto r = std::get<DocumentReader>(DocumentReader::open_memory(encoded, {.context = alloc_ctx}));
        check(!r.validate_all() && alloc_ctx->usage().live_allocated_bytes > 0 &&
                  alloc_ctx->usage().peak_allocated_bytes > 0,
              "track live and peak allocated bytes during active reader lifetime");
    }
    check(alloc_ctx->usage().live_allocated_bytes == 0 &&
              alloc_ctx->usage().allocated_bytes >= alloc_ctx->usage().peak_allocated_bytes,
          "release live allocated bytes when reader is destroyed");

    auto shared_backing = std::make_shared<const std::vector<B>>(fixture.begin(), fixture.end());
    auto shared_ctx = ddm::OperationContext::create();
    {
        std::optional<ddm::ByteView> view_holder;
        {
            auto r1 = std::get<DocumentReader>(
                DocumentReader::open_shared_memory(shared_backing, {.context = shared_ctx}));
            check(shared_ctx->usage().retained_bytes == fixture.size(),
                  "open_shared_memory retains backing once");
            DocumentReader r2 = r1;
            view_holder = std::get<ddm::ByteView>(r2.byte_view(0, 16));
            check(shared_ctx->usage().retained_bytes == fixture.size(),
                  "copied reader and byte_view do not double-count shared backing");
        }
        check(shared_ctx->usage().retained_bytes == fixture.size(),
              "ByteView retains backing after readers drop");
    }
    check(shared_ctx->usage().retained_bytes == 0 &&
              shared_ctx->usage().peak_retained_bytes == fixture.size(),
          "release shared RetainedLease when last owner drops");

    {
        std::ofstream out(mapped_path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(fixture.data()), static_cast<std::streamsize>(fixture.size()));
        check(static_cast<bool>(out), "write mapped test file");
    }
    auto map_ctx = ddm::OperationContext::create();
    {
        std::optional<ddm::ByteView> mapped_view;
        std::size_t retained = 0;
        {
            auto r1 = std::get<DocumentReader>(DocumentReader::open_mapped(mapped_path, {.context = map_ctx}));
            check(map_ctx->usage().retained_bytes == (r1.is_mapped() ? fixture.size() : 0),
                  "only a mapping retains the whole file");
            DocumentReader r2 = r1;
            mapped_view = std::get<ddm::ByteView>(r2.byte_view(0, 16));
            retained = r1.is_mapped() ? fixture.size() : 16;
            check(map_ctx->usage().retained_bytes == retained,
                  "retain either the shared mapping or the requested buffered slice");
        }
        check(map_ctx->usage().retained_bytes == retained &&
                  std::ranges::equal(mapped_view->bytes(), std::span{fixture}.first(16)),
              "ByteView keeps its backing and lease alive after reader destruction");
    }
    check(map_ctx->usage().retained_bytes == 0, "mapped RetainedLease releases on final drop");

    ddm::OperationLimits view_lim;
    view_lim.max_retained_bytes = 5;
    auto view_ctx = ddm::OperationContext::create(view_lim);
    {
        const auto r = std::get<DocumentReader>(DocumentReader::open_memory(fixture, {.context = view_ctx}));
        check(view_ctx->usage().retained_bytes == 0, "borrowed open_memory retains zero bytes");
        check(std::get<DocumentError>(r.byte_view(4, 10)).code == DocumentErrorCode::resource_limit,
              "reject borrowed byte_view exceeding max_retained_bytes");
        {
            const auto ok_view = std::get<ddm::ByteView>(r.byte_view(4, 5));
            check(view_ctx->usage().retained_bytes == 5 && ok_view.bytes().size() == 5,
                  "borrowed byte_view charges copied span");
        }
        check(view_ctx->usage().retained_bytes == 0, "borrowed byte_view releases on drop");
    }

    // 2.3.3.3: canonicalization work, reference traversal steps, and recursion depth.
    auto work_ctx = ddm::OperationContext::create();
    {
        const auto r = std::get<DocumentReader>(DocumentReader::open_memory(fixture, {.context = work_ctx}));
        const auto val = std::get<std::optional<ddm::FieldValue>>(r.field(2)).value();
        const auto prev_work = work_ctx->usage().work;
        check(std::get<bool>(r.canonical_equal(val, val)) &&
                  std::holds_alternative<std::vector<B>>(r.canonical_bytes(val)) &&
                  work_ctx->usage().work > prev_work,
              "canonicalization charges OperationContext work");
    }
    ddm::OperationLimits zero_work;
    zero_work.max_work = 0;
    {
        const auto r = std::get<DocumentReader>(
            DocumentReader::open_memory(fixture, {.context = ddm::OperationContext::create(zero_work)}));
        const auto val = std::get<std::optional<ddm::FieldValue>>(r.field(2)).value();
        check(std::get<DocumentError>(r.canonical_bytes(val)).code == DocumentErrorCode::resource_limit,
              "zero max_work rejects canonicalization");
    }

    constexpr std::array ref_target{B{9}};
    const std::array ref_defs{ddm::FieldDefinition{1, "ref", ddm::ValueType::reference}};
    const std::array ref_fields{ddm::FieldInput{1, ref_target}};
    const std::array ref_child{ddm::ContainerFieldSection{7, true, ref_defs, ref_fields, {1, 1, 1, 1, 1}}};
    const std::array ref_secs{ddm::ContainerSection{9, 1, true, fixture}};
    const auto ref_container = std::get<std::vector<B>>(ddm::encode_container_with_fields(ref_secs, ref_child));
    auto ref_ctx = ddm::OperationContext::create();
    {
        const auto c = std::get<DocumentReader>(DocumentReader::open_memory(ref_container, {.context = ref_ctx}));
        const auto child = std::get<std::optional<DocumentReader>>(c.section(7)).value();
        const auto ref_val = std::get<std::optional<ddm::FieldValue>>(child.field(1)).value();
        check_document(std::get<DocumentReader>(child.resolve_reference(ref_val)));
        check(ref_ctx->usage().reference_steps >= 1 && ref_ctx->usage().work >= 1,
              "resolve_reference charges reference_steps and work");
    }
    ddm::OperationLimits zero_ref;
    zero_ref.max_reference_steps = 0;
    {
        const auto c = std::get<DocumentReader>(
            DocumentReader::open_memory(ref_container, {.context = ddm::OperationContext::create(zero_ref)}));
        const auto child = std::get<std::optional<DocumentReader>>(c.section(7)).value();
        const auto ref_val = std::get<std::optional<ddm::FieldValue>>(child.field(1)).value();
        check(std::get<DocumentError>(child.resolve_reference(ref_val)).code == DocumentErrorCode::resource_limit,
              "zero max_reference_steps rejects resolve_reference");
    }

    constexpr auto nested_raw = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 21, 0,
        1, 1, 0x11, 1, 0x78, 1, 1, 10,
        2, 3, 1, 0x2a, 0x14, 4, 1, 5, 1, 0x41,
    });
    ddm::OperationLimits rec_cap;
    rec_cap.max_recursion_depth = 1;
    auto rec_ctx = ddm::OperationContext::create(rec_cap);
    {
        const auto r = std::get<DocumentReader>(
            DocumentReader::open_memory(std::as_bytes(std::span{nested_raw}), {.context = rec_ctx}));
        const auto rec_err = r.validate_all();
        check(rec_err && rec_err->code == DocumentErrorCode::resource_limit &&
                  rec_ctx->usage().peak_recursion_depth >= 1,
              "OperationContext enforces max_recursion_depth and records peak depth");
    }

    // 2.3.3.4: whole-pipeline decompression byte and ratio ceilings.
    if (ddm::compression_available(ddm::CompressionCodec::deflate)) {
        const std::vector<B> zeros(4096, B{0});
        const std::array chunks{
            ddm::BlobCodecChunk{zeros, ddm::CompressionCodec::deflate},
            ddm::BlobCodecChunk{zeros, ddm::CompressionCodec::deflate},
        };
        const auto compressed_blob = std::get<std::vector<B>>(ddm::encode_blob_with_codecs(chunks));

        auto ok_blob_ctx = ddm::OperationContext::create();
        {
            const auto b = std::get<DocumentReader>(
                DocumentReader::open_memory(compressed_blob, {.context = ok_blob_ctx}));
            const auto out = std::get<std::vector<B>>(b.blob_range(0, 8192));
            check(out.size() == 8192 && ok_blob_ctx->usage().decompressed_bytes == 8192 &&
                      ok_blob_ctx->usage().compressed_input_bytes > 0,
                  "blob read accounts cumulative decompressed and compressed bytes");
        }
        ddm::OperationLimits pipe_cap;
        pipe_cap.max_decompressed_bytes = 5000;
        {
            const auto b = std::get<DocumentReader>(
                DocumentReader::open_memory(compressed_blob, {.context = ddm::OperationContext::create(pipe_cap)}));
            check(std::get<DocumentError>(b.blob_range(0, 8192)).code == DocumentErrorCode::resource_limit,
                  "whole-pipeline max_decompressed_bytes rejects second chunk");
        }
        ddm::OperationLimits ratio_cap;
        ratio_cap.max_decompression_ratio = 2;
        {
            const auto b = std::get<DocumentReader>(
                DocumentReader::open_memory(compressed_blob, {.context = ddm::OperationContext::create(ratio_cap)}));
            check(std::get<DocumentError>(b.blob_range(0, 4096)).code == DocumentErrorCode::resource_limit,
                  "max_decompression_ratio rejects deflate bomb chunk");
        }
    }

    // 2.3.3.5: shared OperationContext across writer, reader, mutation, optimizer, repack, container.
    auto pipe_ctx = ddm::OperationContext::create();
    {
        constexpr std::array one{B{1}};
        constexpr std::array two{B{2}};
        const std::array std_fields{ddm::StandardField{1, "a", ddm::ValueType::unsigned_integer, one}};
        const auto doc1 = std::get<std::vector<B>>(ddm::encode_standard_fields_v1_1(std_fields, {}, 64 * 1024, pipe_ctx));
        const std::array mutations{ddm::FieldMutation{1, std::span<const B>{two}}};
        const auto doc2 = std::get<std::vector<B>>(
            ddm::mutate_standard_fields(doc1, mutations, 64 * 1024, {.context = pipe_ctx}));
        const std::array nums{std::uint64_t{10}, std::uint64_t{11}, std::uint64_t{12}};
        const auto packed = std::get<ddm::EncodedPackedUInt>(ddm::encode_packed_uint(nums, 64 * 1024, {}, pipe_ctx));
        const auto packed_reader = std::get<DocumentReader>(
            DocumentReader::open_memory(packed.bytes, {.context = pipe_ctx}));
        const auto repacked = std::get<std::vector<B>>(
            ddm::repack_sequence(packed_reader, ddm::Profile::standard, ddm::SequenceLayout::variable, 64 * 1024, pipe_ctx));
        const std::array pipe_secs{
            ddm::ContainerSection{1, 1, true, doc2},
            ddm::ContainerSection{2, 1, true, repacked},
        };
        const auto bundled = std::get<std::vector<B>>(
            ddm::encode_container(pipe_secs, 64 * 1024, {.context = pipe_ctx}));
        check(!bundled.empty(), "pipeline container generated");
    }
    const auto pipe_usage = pipe_ctx->usage();
    check(pipe_usage.output_bytes > 0 && pipe_usage.input_bytes > 0 && pipe_usage.work > 0 &&
              pipe_usage.allocated_bytes > 0 && pipe_usage.live_allocated_bytes == 0 &&
              pipe_ctx->remaining().output_bytes ==
                  pipe_ctx->limits().max_output_bytes - pipe_usage.output_bytes,
          "pipeline charges output, input, work, allocations and releases live leases");

    ddm::OperationLimits tiny_out;
    tiny_out.max_output_bytes = 4;
    constexpr std::array bool_one{B{1}};
    const std::array small_field{ddm::StandardField{1, "k", ddm::ValueType::boolean, bool_one}};
    check(std::get<DocumentError>(
              ddm::encode_standard_fields_v1_1(small_field, {}, 64 * 1024, ddm::OperationContext::create(tiny_out)))
              .code == DocumentErrorCode::resource_limit,
          "writer rejects over max_output_bytes");
    check(std::get<DocumentError>(
              ddm::encode_container(children, 64 * 1024, {.context = ddm::OperationContext::create(tiny_out)}))
              .code == DocumentErrorCode::resource_limit,
          "container writer rejects over max_output_bytes");

    // 2.3.4: cancellation and expired deadline checkpoints.
    ddm::CancellationToken token;
    token.cancel();
    auto cancel_ctx = ddm::OperationContext::create({}, token);
    check(std::get<DocumentError>(DocumentReader::open_memory(fixture, {.context = cancel_ctx})).code ==
              DocumentErrorCode::cancelled,
          "cancelled open_memory returns cancelled");
    {
        auto tok2 = ddm::CancellationToken{};
        auto c2 = ddm::OperationContext::create({}, tok2);
        const auto r = std::get<DocumentReader>(DocumentReader::open_memory(fixture, {.context = c2}));
        tok2.cancel();
        check(r.validate_all()->code == DocumentErrorCode::cancelled,
              "cancelled validate_all returns cancelled");
    }
    check(std::get<DocumentError>(ddm::encode_standard_fields(small_field, 64 * 1024, cancel_ctx)).code ==
              DocumentErrorCode::cancelled,
          "cancelled encode_standard_fields returns cancelled");
    constexpr std::array packed_in{std::uint64_t{1}};
    check(std::get<DocumentError>(ddm::encode_packed_uint(packed_in, 64 * 1024, {}, cancel_ctx)).code ==
              DocumentErrorCode::cancelled,
          "cancelled encode_packed_uint returns cancelled");
    check(std::get<DocumentError>(ddm::encode_container(children, 64 * 1024, {.context = cancel_ctx})).code ==
              DocumentErrorCode::cancelled,
          "cancelled encode_container returns cancelled");
    const auto pub_cancel = ddm::publish_document(cancel_path, fixture, {.context = cancel_ctx});
    check(pub_cancel && pub_cancel->code == DocumentErrorCode::cancelled &&
              !std::filesystem::exists(cancel_path),
          "cancelled publish_document creates no target file");

    ddm::OperationLimits expired;
    expired.deadline = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    auto exp_ctx = ddm::OperationContext::create(expired);
    check(std::get<DocumentError>(DocumentReader::open_memory(fixture, {.context = exp_ctx})).code ==
              DocumentErrorCode::cancelled,
          "expired deadline fails open_memory with cancelled");
    check(std::get<DocumentError>(ddm::encode_standard_fields(small_field, 64 * 1024, exp_ctx)).code ==
              DocumentErrorCode::cancelled,
          "expired deadline fails encode_standard_fields with cancelled");
    {
        // Validate expired deadline through an already-open reader when deadline has passed.
        ddm::OperationLimits soon;
        soon.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
        auto soon_ctx = ddm::OperationContext::create(soon);
        const auto opened_soon = DocumentReader::open_memory(fixture, {.context = soon_ctx});
        if (const auto* r_ptr = std::get_if<DocumentReader>(&opened_soon)) {
            while (soon_ctx->checkpoint() == ddm::OperationStatus::ok) {
            }
            check(r_ptr->validate_all()->code == DocumentErrorCode::cancelled,
                  "expired deadline stops validate_all with cancelled");
        }
    }

    // 2.3.6 & 2.3.5: deterministic DiagnosticPath across Container -> Schema -> record 1 -> field 2,
    // and encrypted section isolation / bad_alloc translation.
    const std::string rec0_text = "ok";
    const std::string rec1_text = "xyz";
    const std::array diag_fields{ddm::SchemaFieldInput{2, ddm::ValueType::string, 0}};
    const std::array row0{std::optional{ddm::RecordValueInput{
        ddm::ValueType::string, std::as_bytes(std::span{rec0_text})}}};
    const std::array row1{std::optional{ddm::RecordValueInput{
        ddm::ValueType::string, std::as_bytes(std::span{rec1_text})}}};
    const std::array rows{ddm::RecordInput{row0}, ddm::RecordInput{row1}};
    const auto valid_schema = std::get<std::vector<B>>(ddm::encode_schema_records(
        {42, 3}, diag_fields, rows, ddm::SchemaLayout::inline_fields, {1, 1, 1, 1, 1}));
    const std::array schema_secs{
        ddm::ContainerSection{7, static_cast<std::uint8_t>(ddm::Profile::schema), true, valid_schema},
    };
    auto diag_container = std::get<std::vector<B>>(ddm::encode_container(schema_secs));
    constexpr std::array needle{B{'x'}, B{'y'}, B{'z'}};
    const auto hit = std::search(diag_container.begin(), diag_container.end(), needle.begin(), needle.end());
    check(hit != diag_container.end(), "locate second record payload in container");
    hit[2] = B{0xff};
    const auto diag_reader = std::get<DocumentReader>(DocumentReader::open_memory(diag_container));
    const auto diag_err = diag_reader.validate_all();
    check(diag_err && diag_err->code == DocumentErrorCode::invalid_utf8 &&
              diag_err->field_id == 2 && diag_err->path.field_id == 2 &&
              diag_err->path.logical_index == 1 &&
              diag_err->path.section_chain == std::vector<std::uint64_t>{7} &&
              diag_err->path.profile == ddm::Profile::schema &&
              diag_err->path.version == ddm::FormatVersion{1, 1} &&
              diag_err->path.schema && diag_err->path.schema->id == 42 &&
              diag_err->path.schema->revision == 3 &&
              diag_err->offset > diag_reader.sections()[0].offset,
          "report deterministic nested DiagnosticPath across Container and Schema");

    if (ddm::aes_gcm_available()) {
        auto bad_schema = valid_schema;
        const auto s_hit = std::search(bad_schema.begin(), bad_schema.end(), needle.begin(), needle.end());
        check(s_hit != bad_schema.end(), "locate second record payload in schema");
        s_hit[2] = B{0xff};
        constexpr ddm::Aes256Key key{B{77}};
        ddm::ReadLimits key_limits;
        key_limits.section_key = [key](std::uint64_t id) -> std::optional<ddm::Aes256Key> {
            return id == 11 ? std::optional{key} : std::nullopt;
        };
        const auto valid_enc_sec = std::get<std::vector<B>>(ddm::encode_encrypted_section(
            {9, static_cast<std::uint8_t>(ddm::Profile::schema), true, valid_schema}, 11, key));
        const auto bad_enc_sec = std::get<std::vector<B>>(ddm::encode_encrypted_section(
            {9, static_cast<std::uint8_t>(ddm::Profile::schema), true, bad_schema}, 11, key));
        check(valid_enc_sec.size() == bad_enc_sec.size(), "same-size encrypted section payloads");
        const std::array enc_secs{
            ddm::ContainerSection{9, static_cast<std::uint8_t>(ddm::Profile::schema), true, valid_enc_sec, true},
        };
        auto enc_container = std::get<std::vector<B>>(ddm::encode_container(enc_secs, 64 * 1024, key_limits));
        const auto base_enc_reader =
            std::get<DocumentReader>(DocumentReader::open_memory(enc_container, key_limits));
        const auto sec_off = static_cast<std::size_t>(base_enc_reader.sections()[0].offset);
        std::copy(bad_enc_sec.begin(), bad_enc_sec.end(), enc_container.begin() + static_cast<std::ptrdiff_t>(sec_off));

        const auto enc_reader = std::get<DocumentReader>(DocumentReader::open_memory(enc_container, key_limits));
        const auto enc_err = enc_reader.validate_all();
        check(enc_err && enc_err->code == DocumentErrorCode::invalid_utf8 &&
                  enc_err->offset == enc_reader.sections()[0].offset &&
                  enc_err->path.section_chain == std::vector<std::uint64_t>{9},
              "encrypted section failure clamps offset to outer section and keeps section_chain");

        ddm::ReadLimits bad_alloc_limits;
        bad_alloc_limits.section_key = [](std::uint64_t) -> std::optional<ddm::Aes256Key> {
            throw std::bad_alloc{};
        };
        const auto alloc_reader = std::get<DocumentReader>(DocumentReader::open_memory(enc_container, bad_alloc_limits));
        const auto sec_err = alloc_reader.validate_all();
        check(sec_err && sec_err->code == DocumentErrorCode::resource_limit &&
                  sec_err->offset == alloc_reader.sections()[0].offset &&
                  !sec_err->field_id &&
                  sec_err->path.section_chain == std::vector<std::uint64_t>{9},
              "translate std::bad_alloc in section key callback to resource_limit without leaking plaintext");
    }

    // 2.3.7: adversarial many-small-values and huge declared count attacks.
    const std::array<B, 1> item_byte{B{3}};
    std::vector<ddm::RecordValueInput> many_items(500, ddm::RecordValueInput{
        ddm::ValueType::unsigned_integer, item_byte});
    const auto many_list = std::get<std::vector<B>>(ddm::encode_sequence(
        ddm::Profile::standard, ddm::SequenceLayout::fixed, ddm::ValueType::unsigned_integer,
        many_items, {1, 1, 2, 1, 1}));
    auto many_ctx = ddm::OperationContext::create();
    check(!std::get<DocumentReader>(DocumentReader::open_memory(many_list, {.context = many_ctx})).validate_all(),
          "many-small-values document passes generous budget");
    ddm::OperationLimits node_bomb;
    node_bomb.max_nodes = 100;
    check(std::get<DocumentReader>(DocumentReader::open_memory(
              many_list, {.context = ddm::OperationContext::create(node_bomb)}))
              .validate_all()->code == DocumentErrorCode::resource_limit,
          "many-small-values hits max_nodes ceiling");
    ddm::OperationLimits work_bomb;
    work_bomb.max_work = 50;
    check(std::get<DocumentReader>(DocumentReader::open_memory(
              many_list, {.context = ddm::OperationContext::create(work_bomb)}))
              .validate_all()->code == DocumentErrorCode::resource_limit,
          "many-small-values hits max_work ceiling");

    constexpr auto huge_count_list = std::to_array<unsigned char>({
        'D', 'D', 'M', 0, 1, 1, 1, 0,
        1, 1, 4, 1, 1, 1, 20, 0, 0, 0, 0, 0,
        1, 0xff, 0xff, 0xff, 0x7f, 3,
    });
    ddm::OperationLimits huge_lim;
    huge_lim.max_allocated_bytes = 64 * 1024;
    auto huge_ctx = ddm::OperationContext::create(huge_lim);
    const auto huge_opened = DocumentReader::open_memory(
        std::as_bytes(std::span{huge_count_list}), {.context = huge_ctx});
    if (const auto* r = std::get_if<DocumentReader>(&huge_opened)) {
        const auto err = r->validate_all();
        check(err && (err->code == DocumentErrorCode::resource_limit ||
                      err->code == DocumentErrorCode::truncated_input),
              "reject huge declared list count during validation");
    } else {
        const auto err = std::get<DocumentError>(huge_opened);
        check(err.code == DocumentErrorCode::resource_limit || err.code == DocumentErrorCode::truncated_input,
              "reject huge declared list count during open");
    }
    check(huge_ctx->usage().peak_allocated_bytes < 4096,
          "huge declared count triggers rejection before large allocation");

    std::filesystem::remove(mapped_path);
    std::filesystem::remove(cancel_path);
}

int main(int argc, char** argv) {
    test_schema_records();
    test_packed_record_array();
    test_nullable_schema();
    test_standard_writer();
    test_format_features();
    test_nested_values();
    test_additional_scalars();
    test_nested_record_and_union();
    test_map_and_set();
    test_schema_defaults();
    test_schema_offset_tail();
    test_packed_uint_writer();
    test_blob_ranges();
    test_compressed_blob();
    test_profile_writers();
    test_container_mutation();
    test_container_scoped_writer();
    test_hybrid_schema();
    test_authenticated_blob();
    test_field_visits();
    test_field_index();
    test_list_checkpoints();
    test_list_visit();
    test_standard_mixed_writer();
    test_validation_budgets();
    test_schema_writer_layouts();
    test_encrypted_container();
    test_canonical_values();
    test_dynamic_and_opaque();
    test_unused_type_descriptors();
    test_general_sequence_writer();
    test_schema_capacity();
    test_registry_only_definitions();
    test_ordered_list_edits();
    test_list_conversion_batch();
    test_list_edit_budgets();
    test_sequence_budgets();
    test_compressed_work();
    test_sequence_bits();
    test_packed_widths();
    test_plan_uint();
    test_reader_plan();
    test_registered_sequence();
    test_standard_mutation();
    test_standard_registry_edits();
    test_nested_standard_edit();
    test_standard_width_reencoding();
    test_persistent_type_registry();
    test_feature_envelopes_and_repack();
    test_width_planning_and_boundaries();
    check(argc == 2, "test requires a temporary file path");
    const std::filesystem::path path(argv[1]);
    test_packed_visits(path);
    test_atomic_publication(path);
    test_durable_publication(path);
    test_automatic_width_growth(path);
#ifndef _WIN32
    test_interrupted_staging(path);
#endif
    test_snapshot_delta(path);
    test_persistent_delta(path);
    test_operation_context_and_diagnostics(path);
    test_lazy_composite_and_streaming_canonical();
    test_standard_nested_and_list_mutations();
    test_container_growth_and_mixed_profiles();
    test_streamed_container(path);
    test_forward_bytes_reader();
    test_streamed_bytes_writer();
    test_bytes_field_stream(path);
    test_section_stream(path);
    check_document(std::get<DocumentReader>(DocumentReader::open_memory(fixture)));
    {
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(fixture.data()), fixture.size());
        check(static_cast<bool>(output), "write fixture file");
    }
    check_document(std::get<DocumentReader>(DocumentReader::open_file(path)));
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_mapped(path));
#ifdef DDM_DISABLE_MMAP
        check(!reader.is_mapped(), "use buffered fallback when mapping is disabled");
#else
        check(reader.is_mapped(), "map a regular fixture file");
#endif
        const auto copy = reader;
        check_document(copy);
    }

    for (std::size_t length = 0; length < fixture.size(); ++length) {
        auto result = DocumentReader::open_memory(std::span{fixture}.first(length));
        if (auto* reader = std::get_if<DocumentReader>(&result)) {
            const auto error = reader->validate_all();
            check(error && error->code == DocumentErrorCode::truncated_input, "reject truncated body");
        } else {
            check(std::get<DocumentError>(result).code == DocumentErrorCode::truncated_input,
                  "reject truncated metadata");
        }
    }

    auto invalid = fixture;
    invalid.back() = B{0xff};
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(invalid));
    check(std::get<std::optional<ddm::FieldValue>>(reader.field(1)).has_value(),
          "field lookup skips later invalid payload");
    const auto error = reader.validate_all();
    check(error && error->code == DocumentErrorCode::invalid_utf8 && error->offset == 60 &&
              error->field_id == 3, "report invalid UTF-8 location");

    invalid = fixture;
    invalid[8] = B{0};
    check(std::get<DocumentError>(DocumentReader::open_memory(invalid)).code ==
              DocumentErrorCode::invalid_width, "reject invalid width");
    invalid = fixture;
    invalid[7] = B{1};
    check(std::get<DocumentError>(DocumentReader::open_memory(invalid)).code ==
              DocumentErrorCode::unsupported_feature, "reject unknown base flags");

    std::vector wide(fixture.begin(), fixture.begin() + 54);
    wide[51] = B{9};
    wide.resize(62, B{0});
    wide[53] = B{0};
    wide[61] = B{1};
    wide.insert(wide.end(), fixture.begin() + 54, fixture.end());
    const auto wide_reader = std::get<DocumentReader>(DocumentReader::open_memory(wide));
    const auto value = std::get<std::optional<ddm::FieldValue>>(wide_reader.field(2));
    check(value && value->bytes.size() == 9 && value->bytes.back() == B{1}, "preserve wide integer");
    ddm::ReadLimits limits;
    limits.max_value_bytes = 8;
    const auto limited = std::get<DocumentReader>(DocumentReader::open_memory(wide, limits));
    check(std::get<DocumentError>(limited.field(2)).code == DocumentErrorCode::resource_limit,
          "enforce value limit");
    check(std::get<std::optional<ddm::FieldValue>>(limited.field(3)).has_value(),
          "skip unrequested wide integer");
}
