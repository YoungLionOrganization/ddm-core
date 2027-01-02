// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/writer.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
using namespace ddm;
using B = std::byte;
using Bytes = std::vector<B>;
using Code = DocumentErrorCode;
using Type = ValueType;

void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "registry edit check failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)

Bytes bytes(std::span<const unsigned char> input) {
    const auto source = std::as_bytes(input);
    return {source.begin(), source.end()};
}

// ddm-conformance fixtures/list-registry.md
constexpr unsigned char registered[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x22, 0x00,
    0x00, 0x01, 0x00, 0x01, 0x0a, 0x00, 0x00, 0x00, 0x01, 0x02, 0x05, 0x05, 0x01, 0x73, 0x09, 0x03,
    0x01, 0x6e, 0x00, 0x01, 0x10, 0x08, 0x02, 0x09, 0x02, 0x00, 0x01, 0x05, 0x01, 0x41};

// ddm-conformance fixtures/complete-layouts.md — PackedDDM variable-width list
constexpr unsigned char packed[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x00, 0x03, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x00,
    0x00, 0x01, 0x03, 0x03, 0x01, 0xff, 0x02, 0x00, 0x01, 0x03, 0x00, 0x00, 0x01};

// ddm-conformance fixtures/feature-envelopes.md
constexpr unsigned char optional[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x1a, 0x00,
    0x00, 0x01, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 0xaa, 0xbb, 0x00};

constexpr std::array declarations{FieldDefinition{7, "b", Type::boolean}, FieldDefinition{8, "i", Type::integer}};
constexpr std::array renames{FieldRename{5, "str"}};

void ordered() {
    auto source = bytes(registered);
    const auto feature = bytes(optional);
    source.insert(source.begin() + 17, feature.begin() + 17, feature.begin() + 26);
    // Optional 0x0002 stays opaque, including its unparseable payload.
    source.insert(source.begin() + 43, {B{2}, B{0}, B{0}, B{1}, B{0}, B{0}, B{0}, B{0xff}});
    source[14] = B{51};
    auto expected = source;
    expected[14] = B{61};
    expected[29] = B{20};
    expected[34] = B{4};
    expected[37] = B{3};
    expected.insert(expected.begin() + 39, {B{'t'}, B{'r'}});
    expected.insert(expected.begin() + 45, {B{7}, B{1}, B{1}, B{'b'}, B{8}, B{2}, B{1}, B{'i'}});

    const auto original = source;
    const auto output = std::get<Bytes>(edit_list_registry(source, declarations, renames));
    CHECK(source == original && output == expected);
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(output));
    CHECK(reader.field_registry().size() == 4 && !reader.type_registry());
    CHECK(std::get<0>(reader.bind_field({PathSegmentKind::field_name, 0, "str"}))->id() == 5);
    CHECK(std::get<0>(reader.bind_field({PathSegmentKind::field_id, 7}))->declared_type() == Type::boolean);
    CHECK(std::get<Bytes>(edit_list_registry(output, {}, {})) == output);
    const auto shorter = std::get<Bytes>(edit_list_registry(output, {}, std::array{FieldRename{5, "s"}}));
    CHECK(shorter == std::get<Bytes>(edit_list_registry(source, declarations, {})));
}

void create() {
    auto source = bytes(packed);
    CHECK(std::get<DocumentError>(edit_list_registry(source, declarations, {})).code == Code::unsupported_feature);
    source[5] = B{1};  // Local 1.1 variant of the 1.0 packed input.
    CHECK(std::get<Bytes>(edit_list_registry(source, {}, {})) == source);
    auto expected = source;
    expected[14] = B{34};
    expected.insert(expected.begin() + 17, {B{1}, B{0}, B{1}, B{10}, B{0}, B{0}, B{0}, B{1}, B{2},
                                            B{7}, B{1}, B{1}, B{'b'}, B{8}, B{2}, B{1}, B{'i'}});
    CHECK(std::get<Bytes>(edit_list_registry(source, declarations, {})) == expected);
}

// ddm-conformance fixtures/type-registry.md
constexpr unsigned char custom[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x02, 0x01, 0x01, 0x01, 0x00, 0x62, 0x00,
    0x01, 0x01, 0x2c, 0x01, 0x01, 0x63, 0x02, 0x00, 0x01, 0x45, 0x00, 0x00, 0x00, 0x01, 0x10, 0x11,
    0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x07, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x2c, 0x01, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
    0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x03, 0x08, 0x05, 0x6f, 0x72, 0x67, 0x2e, 0x74, 0x65, 0x73, 0x74, 0x43, 0x6f, 0x75,
    0x6e, 0x74, 0x01, 0x01, 0x02, 0x2a, 0x00};

// ddm-conformance fixtures/schema-dynamic.md
constexpr unsigned char rows[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x02, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x00,
    0x00, 0x05, 0x02, 0x07, 0x01, 0x01, 0x04, 0x1b, 0x00, 0x03, 0x02, 0x03, 0x2a, 0x04, 0x03, 0x05,
    0x41, 0x42};

void reject(const DocumentResult<Bytes>& result, Code expected) {
    const auto* issue = std::get_if<DocumentError>(&result);
    if (!issue || issue->code != expected) {
        std::cerr << "expected " << static_cast<int>(expected) << ", got "
                  << (issue ? static_cast<int>(issue->code) : -1) << '\n';
        std::abort();
    }
}

void types_and_fields() {
    const auto field = bytes(custom);
    // Reuse the required type envelope and the UINT payload in a local
    // heterogeneous list with two-byte TYPE slots.
    auto source = field;
    source[13] = B{1};
    source[14] = B{93};
    source[16] = B{0};
    source.erase(source.begin() + 17, source.begin() + 22);
    source.resize(93);
    source.insert(source.end(), {B{0}, B{1}, B{44}, B{1}, B{2}, B{42}, B{0}});
    auto expected = source;
    expected[14] = B{107};
    expected.insert(expected.begin() + 93, {B{1}, B{0}, B{1}, B{7}, B{0}, B{0}, B{0}, B{1}, B{1},
                                             B{1}, B{44}, B{1}, B{1}, B{'c'}});
    const std::array addition{FieldDefinition{1, "c", static_cast<Type>(300)}};
    const auto result = std::get<Bytes>(edit_list_registry(source, addition, {}));
    CHECK(result == expected);
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(result));
    const auto bound = std::get<0>(reader.bind_field({PathSegmentKind::field_id, 1})).value();
    CHECK(bound.storage_type() == Type::unsigned_integer && bound.custom_type()->name_space == "org.test");
    CHECK(bound.type_registry()->revision == 7);
    reject(edit_list_registry(source, std::array{FieldDefinition{1, "c", static_cast<Type>(301)}}, {}),
           Code::unsupported_feature);
    source[24] = B{2};  // Unknown required type descriptor version.
    reject(edit_list_registry(source, addition, {}), Code::unsupported_feature);

    // Field roots keep their existing API. Put an opaque feature before
    // the required type table and rename a field without changing its ID.
    const auto feature = bytes(optional);
    auto extended = field;
    extended.insert(extended.begin() + 22, feature.begin() + 17, feature.begin() + 26);
    extended[14] = B{107};
    auto changed = extended;
    changed[21] = B{'d'};
    const std::array rename{FieldRename{1, "d"}};
    CHECK(std::get<Bytes>(edit_standard_fields(extended, {}, rename, {})) == changed);
    reject(edit_list_registry(extended, {}, rename), Code::unsupported_feature);
    extended[24] = B{1};
    reject(edit_standard_fields(extended, {}, rename, {}), Code::unsupported_feature);
    reject(edit_list_registry(bytes(rows), declarations, {}), Code::unsupported_feature);
}

void invalid() {
    const auto source = bytes(registered);
    const auto broken = [&](std::size_t offset, B value, Code code) {
        auto bad = source;
        bad[offset] = value;
        reject(edit_list_registry(bad, declarations, renames), code);
        reject(edit_list_registry(bad, {}, {}), code);
    };
    broken(24, B{2}, Code::unsupported_feature);
    broken(17, B{77}, Code::unsupported_feature);
    broken(30, B{5}, Code::invalid_structure);
    broken(source.size() - 1, B{0xff}, Code::invalid_utf8);
    // A new declaration cannot repair a missing ID in the original RECORD.
    broken(43, B{7}, Code::invalid_structure);

    auto collision = bytes(packed);
    collision[5] = B{1};
    collision[14] = B{25};
    collision.insert(collision.begin() + 17, {B{1}, B{0}, B{0}, B{1}, B{0}, B{0}, B{0}, B{99}});
    CHECK(std::get<Bytes>(edit_list_registry(collision, {}, {})) == collision);
    reject(edit_list_registry(collision, declarations, {}), Code::unsupported_feature);
    reject(edit_list_registry(source, declarations, std::array{renames[0], renames[0]}), Code::invalid_structure);
    reject(edit_list_registry(source, declarations, std::array{FieldRename{7, "new"}}), Code::invalid_structure);
    reject(edit_list_registry(source, std::array{declarations[0], declarations[0]}, renames), Code::invalid_structure);
    reject(edit_list_registry(source, std::array{FieldDefinition{9, "n", Type::integer}}, renames),
           Code::invalid_structure);
    reject(edit_list_registry(source, declarations, std::array{FieldRename{5, "\xff"}}), Code::invalid_utf8);
    reject(edit_list_registry(source, std::array{FieldDefinition{256, "x", Type::bytes}}, {}), Code::invalid_width);
    const std::string wide(256, 'x');
    reject(edit_list_registry(source, {}, std::array{FieldRename{9, wide}}), Code::invalid_width);
    CHECK(source == bytes(registered));
}

void limits() {
    const auto source = bytes(registered);
    const auto size = source.size() + 10;
    const auto expected = std::get<Bytes>(edit_list_registry(source, declarations, renames));
    CHECK(expected.size() == size);
    CHECK(std::get<Bytes>(edit_list_registry(source, declarations, renames, size, {.max_header_bytes = 44})) ==
          expected);
    reject(edit_list_registry(source, declarations, renames, size - 1), Code::resource_limit);
    reject(edit_list_registry(source, declarations, renames, size, {.max_header_bytes = 43}), Code::resource_limit);
    reject(edit_list_registry(source, declarations, renames, size, {.max_fields = 3}), Code::resource_limit);
    reject(edit_list_registry(source, declarations, renames, size, {.max_file_bytes = size - 1}),
           Code::resource_limit);
    const auto check_context = [&](OperationLimits budget, Code error) {
        const auto context = OperationContext::create(budget);
        reject(edit_list_registry(source, declarations, renames, size, {.context = context}), error);
        CHECK(context->usage().live_allocated_bytes == 0 && context->usage().output_bytes == 0);
    };
    check_context({.max_output_bytes = size - 1}, Code::resource_limit);
    check_context({.max_work = 1}, Code::resource_limit);
    check_context({.max_live_allocated_bytes = 1}, Code::resource_limit);
    CancellationToken token;
    const auto context = OperationContext::create({.max_output_bytes = size}, token);
    CHECK(std::get<Bytes>(edit_list_registry(source, declarations, renames, size, {.context = context})) == expected);
    CHECK(context->usage().output_bytes == size && context->usage().live_allocated_bytes == 0);
    token.cancel();
    reject(edit_list_registry(source, declarations, renames, size, {.context = context}), Code::cancelled);
    CHECK(context->usage().output_bytes == size && context->usage().live_allocated_bytes == 0);
}

void header_boundary() {
    // 1.1 variable-width Packed list with two-byte counts and lengths.
    const Bytes source{B{0x44}, B{0x44}, B{0x4d}, B{0}, B{1}, B{1}, B{3}, B{0}, B{1}, B{1}, B{2},
                       B{1}, B{1}, B{1}, B{18}, B{0}, B{0}, B{0}, B{1}, B{1}, B{0}, B{3}, B{1}, B{0}, B{42}};
    // 18 bootstrap and empty registry, 7 envelope, 3 version and count,
    // 4 declaration metadata bytes, then the name.
    std::string name(65535 - 32, 'n');
    const auto append = [&] {
        return edit_list_registry(source, std::array{FieldDefinition{1, name, Type::bytes}}, {});
    };
    const auto output = std::get<Bytes>(append());
    CHECK(output.size() == 65542 && output[14] == B{0xff} && output[15] == B{0xff});
    CHECK(std::ranges::equal(std::span{output}.last(7), std::span{source}.last(7)));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(output));
    CHECK(reader.field_definition(1)->name == name);
    name.push_back('n');
    reject(append(), Code::resource_limit);

    // With a one-byte count there is no room for a 256th declaration.
    auto narrow = bytes(packed);
    narrow[5] = B{1};
    std::vector<FieldDefinition> fields;
    for (unsigned i = 0; i < 256; ++i) fields.push_back({i, "v", Type::integer});
    reject(edit_list_registry(narrow, fields, {}), Code::invalid_width);
}
}  // namespace

int main() {
    ordered();
    create();
    types_and_fields();
    invalid();
    limits();
    header_boundary();
}
