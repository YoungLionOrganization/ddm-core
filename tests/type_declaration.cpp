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

void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "type declaration check failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)

Bytes bytes(std::span<const unsigned char> input) {
    const auto source = std::as_bytes(input);
    return {source.begin(), source.end()};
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

constexpr unsigned char blank[]{
    0x44, 0x44, 0x4d, 0x00, 1, 1, 1, 0, 1, 2, 1, 1, 1, 0, 17, 0, 0, 0};

constexpr StableTypeIdentity identity(unsigned start) {
    StableTypeIdentity result{};
    for (auto& part : result) part = static_cast<B>(start++);
    return result;
}

constexpr TypeRegistryIdentity catalog{identity(16), 7};
constexpr TypeRegistryIdentity updated{identity(16), 8};
constexpr TypeDefinition count{300, identity(0), 3, ValueType::unsigned_integer, "org.test", "Count"};
constexpr TypeDefinition flag{256, identity(32), 1, ValueType::boolean, "org.test", "Flag"};
constexpr TypeDefinition record{401, identity(48), 1, ValueType::record, "org.test", "Row"};

void create() {
    const auto source = bytes(blank);
    const std::array value{B{42}, B{0}};
    const std::array fields{StandardField{1, "c", static_cast<ValueType>(300), value}};
    const auto output = std::get<Bytes>(declare_standard_types(
        source, std::nullopt, catalog, std::array{count}, fields, sizeof custom));
    CHECK(output == bytes(custom) && source == bytes(blank));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(output));
    CHECK(!reader.validate_all());
    const auto bound = std::get<0>(reader.bind_field({PathSegmentKind::field_id, 1})).value();
    CHECK(bound.custom_type()->local_id == 300 && bound.storage_type() == ValueType::unsigned_integer);
}

void extend() {
    const auto source = bytes(custom);
    const std::array additions{flag, record};
    const std::array member{B{1}, B{2}, B{1}, B{1}};
    const std::array truth{B{1}};
    const std::array fields{StandardField{3, "r", static_cast<ValueType>(401), member},
                            StandardField{2, "b", static_cast<ValueType>(256), truth}};
    const auto output = std::get<Bytes>(declare_standard_types(source, catalog, updated, additions, fields));
    CHECK(source == bytes(custom));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(output));
    CHECK(!reader.validate_all() && reader.type_registry()->revision == 8);
    const auto types = reader.type_definitions();
    CHECK(types.size() == 3 && types[0].local_id == 256 && types[1].local_id == 300 && types[2].local_id == 401);
    const auto body = std::span{output}.subspan(static_cast<std::size_t>(reader.info().header_bytes));
    const Bytes expected{B{3}, B{1}, B{2}, B{42}, B{0}, B{3}, B{4}, B{1}, B{2}, B{1}, B{1}, B{2}, B{1}, B{1}};
    CHECK(std::ranges::equal(body, expected));
}

// ddm-conformance fixtures/feature-envelopes.md
constexpr unsigned char opaque[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x1a, 0x00,
    0x00, 0x01, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 0xaa, 0xbb, 0x00};

// ddm-conformance fixtures/list-registry.md
constexpr unsigned char registered[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x22, 0x00,
    0x00, 0x01, 0x00, 0x01, 0x0a, 0x00, 0x00, 0x00, 0x01, 0x02, 0x05, 0x05, 0x01, 0x73, 0x09, 0x03,
    0x01, 0x6e, 0x00, 0x01, 0x10, 0x08, 0x02, 0x09, 0x02, 0x00, 0x01, 0x05, 0x01, 0x41};

// ddm-conformance fixtures/schema-dynamic.md
constexpr unsigned char schema[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x02, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x00,
    0x00, 0x05, 0x02, 0x07, 0x01, 0x01, 0x04, 0x1b, 0x00, 0x03, 0x02, 0x03, 0x2a, 0x04, 0x03, 0x05,
    0x41, 0x42};

void reject(const DocumentResult<Bytes>& result, Code expected, int line) {
    const auto* error = std::get_if<DocumentError>(&result);
    if (!error || error->code != expected) {
        std::cerr << "expected " << static_cast<int>(expected) << ", got "
                  << (error ? static_cast<int>(error->code) : -1) << " at " << line << '\n';
        std::abort();
    }
}
#define REJECT(call, error) reject((call), Code::error, __LINE__)

void metadata() {
    const auto extra = bytes(opaque);
    auto source = extra;
    source[9] = B{2};
    auto expected = bytes(custom);
    expected[14] = B{107};
    expected.insert(expected.begin() + 22, extra.begin() + 17, extra.begin() + 26);
    const std::array value{B{42}, B{0}};
    const std::array fields{StandardField{1, "c", static_cast<ValueType>(300), value}};
    CHECK(std::get<Bytes>(declare_standard_types(source, {}, catalog, std::array{count}, fields)) == expected);
    source[17] = B{2};
    source[18] = B{0};
    REJECT(declare_standard_types(source, {}, catalog, std::array{count}), unsupported_feature);
    source[17] = B{99};
    source[19] = B{1};
    REJECT(declare_standard_types(source, {}, catalog, std::array{count}), unsupported_feature);

    // Retain unknown features on both sides of the existing type table.
    source = expected;
    source[14] = B{115};
    source.insert(source.begin() + 107, {B{99}, B{0}, B{0}, B{1}, B{0}, B{0}, B{0}, B{0xff}});
    expected = source;
    expected[14] = B{156};
    expected[34] = B{110};  // 69 original payload bytes plus 41 for Flag
    expected[55] = B{8};
    expected[63] = B{2};
    Bytes entry{B{0}, B{1}};
    for (unsigned i = 32; i < 48; ++i) entry.push_back(static_cast<B>(i));
    entry.insert(entry.end(), {B{1}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{1}, B{8}, B{4},
                               B{'o'}, B{'r'}, B{'g'}, B{'.'}, B{'t'}, B{'e'}, B{'s'}, B{'t'},
                               B{'F'}, B{'l'}, B{'a'}, B{'g'}});
    expected.insert(expected.begin() + 65, entry.begin(), entry.end());
    CHECK(std::get<Bytes>(declare_standard_types(source, catalog, updated, std::array{flag})) == expected);
}

void conflicts() {
    auto source = bytes(custom);
    const std::array additions{flag};
    const TypeRegistryIdentity other{identity(1), 7};
    REJECT(declare_standard_types(source, {}, updated, additions), conflict);
    REJECT(declare_standard_types(source, updated, updated, additions), conflict);
    REJECT(declare_standard_types(source, other, updated, additions), conflict);
    REJECT(declare_standard_types(source, catalog, other, additions), conflict);
    REJECT(declare_standard_types(bytes(blank), catalog, updated, additions), conflict);
    REJECT(declare_standard_types(source, catalog, updated, {}), invalid_structure);
    REJECT(declare_standard_types(source, catalog, updated, std::array{record, flag}), invalid_structure);
    REJECT(declare_standard_types(source, catalog, updated, std::array{flag, flag}), invalid_structure);

    auto duplicate = flag;
    duplicate.local_id = 300;
    REJECT(declare_standard_types(source, catalog, updated, std::array{duplicate}), invalid_structure);
    duplicate = count;
    duplicate.local_id = 400;
    duplicate.name = "Total";
    REJECT(declare_standard_types(source, catalog, updated, std::array{duplicate}), invalid_structure);
    duplicate.revision = 4;
    CHECK(std::holds_alternative<Bytes>(declare_standard_types(source, catalog, updated, std::array{duplicate})));
    CHECK(source == bytes(custom));

    // An undeclared existing type cannot be repaired by this request.
    source[18] = B{0};
    REJECT(declare_standard_types(source, catalog, updated, additions), unsupported_feature);
    REJECT(declare_standard_types(bytes(registered), {}, catalog, additions), unsupported_feature);
    REJECT(declare_standard_types(bytes(schema), {}, catalog, additions), unsupported_feature);
    REJECT(declare_standard_types(bytes(opaque), {}, catalog, additions), invalid_width);
    source = bytes(blank);
    source[5] = B{0};
    REJECT(declare_standard_types(source, {}, catalog, additions), unsupported_feature);
}

void invalid() {
    const auto source = bytes(blank);
    auto entry = count;
    const auto try_entry = [&] { return declare_standard_types(source, {}, catalog, std::array{entry}); };
    entry.local_id = 255;
    REJECT(try_entry(), invalid_structure);
    entry = count;
    entry.revision = 0;
    REJECT(try_entry(), invalid_structure);
    entry = count;
    entry.stable_id = {};
    REJECT(try_entry(), invalid_structure);
    entry = count;
    entry.base = ValueType::dynamic;
    REJECT(try_entry(), unsupported_feature);
    entry = count;
    entry.name_space = "";
    REJECT(try_entry(), invalid_structure);
    entry.name_space = "\xff";
    REJECT(try_entry(), invalid_utf8);
    const std::string long_name(256, 'x');
    entry = count;
    entry.name = long_name;
    REJECT(try_entry(), resource_limit);
    REJECT(declare_standard_types(source, {}, {catalog.id, 0}, std::array{count}), invalid_structure);
    REJECT(declare_standard_types(source, {}, {{}, 1}, std::array{count}), invalid_structure);

    const std::array good{B{1}};
    const std::array missing{B{1}, B{3}, B{1}, B{1}};
    const std::array bad{B{1}, B{1}, B{1}, B{2}};
    const StandardField first{1, "b", static_cast<ValueType>(256), good};
    const auto append = [&](StandardField second) {
        return declare_standard_types(source, {}, catalog, std::array{flag, record}, std::array{first, second});
    };
    REJECT(append(first), invalid_structure);
    REJECT(append({2, "x", static_cast<ValueType>(300), good}), unsupported_feature);
    REJECT(append({2, "\xff", ValueType::boolean, good}), invalid_utf8);
    REJECT(append({256, "x", ValueType::boolean, good}), invalid_width);
    REJECT(append({2, "r", static_cast<ValueType>(401), missing}), invalid_structure);
    REJECT(append({2, "r", static_cast<ValueType>(401), bad}), invalid_structure);
    const Bytes large(256, B{0});
    REJECT(append({2, "x", ValueType::bytes, large}), invalid_width);
    REJECT(declare_standard_types(bytes(custom), catalog, updated, std::array{flag}, std::array{first}),
           invalid_structure);
    CHECK(source == bytes(blank));
}

void header_limit() {
    // Widen LEN to two bytes in the empty source. The new header uses
    // 18 bootstrap/count bytes, 5 declaration bytes and a 76-byte envelope.
    auto source = bytes(blank);
    source[10] = B{2};
    source[14] = B{18};
    source.resize(20);
    std::string name(65535 - 99, 'n');
    const std::array value{B{42}};
    const auto run = [&] {
        const std::array fields{StandardField{1, name, static_cast<ValueType>(300), value}};
        return declare_standard_types(source, {}, catalog, std::array{count}, fields);
    };
    const auto output = std::get<Bytes>(run());
    CHECK(output.size() == 65541 && output[14] == B{0xff} && output[15] == B{0xff});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(output));
    CHECK(reader.field_definition(1)->name == name && !reader.validate_all());
    name.push_back('n');
    REJECT(run(), resource_limit);
}

void limits() {
    const auto source = bytes(blank);
    const std::array value{B{42}, B{0}};
    constexpr auto size = sizeof custom;
    const std::array fields{StandardField{1, "c", static_cast<ValueType>(300), value}};
    const auto run = [&](ReadLimits limits, std::size_t cap = sizeof custom) {
        return declare_standard_types(source, {}, catalog, std::array{count}, fields, cap, limits);
    };
    REJECT(run({}, size - 1), resource_limit);
    REJECT(run({.max_header_bytes = 97}), resource_limit);
    REJECT(run({.max_fields = 0}), resource_limit);
    REJECT(run({.max_file_bytes = size - 1}), resource_limit);
    REJECT(run({.max_value_bytes = 1}), resource_limit);
    REJECT(run({.max_validation_nodes = 0}), resource_limit);
    const auto exhausted = [&](OperationLimits budget) {
        const auto context = OperationContext::create(budget);
        REJECT(run({.context = context}), resource_limit);
        CHECK(context->usage().output_bytes == 0 && context->usage().live_allocated_bytes == 0);
    };
    exhausted({.max_work = 1});
    exhausted({.max_live_allocated_bytes = 1});
    exhausted({.max_output_bytes = size - 1});
    CancellationToken token;
    const auto context = OperationContext::create({.max_output_bytes = size}, token);
    auto duplicate = count;
    duplicate.local_id = 301;
    REJECT(declare_standard_types(source, {}, catalog, std::array{count, duplicate}, {}, 1024,
                                  {.context = context}), invalid_structure);
    CHECK(context->usage().output_bytes == 0 && context->usage().live_allocated_bytes == 0);
    const std::array invalid_value{B{2}};
    const std::array invalid_fields{StandardField{1, "x", static_cast<ValueType>(256), invalid_value}};
    REJECT(declare_standard_types(source, {}, catalog, std::array{flag}, invalid_fields, 1024,
                                  {.context = context}), invalid_structure);
    CHECK(context->usage().output_bytes == 0 && context->usage().live_allocated_bytes == 0);
    CHECK(std::get<Bytes>(run({.max_header_bytes = 98, .max_fields = 1, .context = context})) == bytes(custom));
    CHECK(context->usage().output_bytes == size && context->usage().live_allocated_bytes == 0);
    token.cancel();
    REJECT(run({.context = context}), cancelled);
    CHECK(context->usage().output_bytes == size && context->usage().live_allocated_bytes == 0);
}
}  // namespace

int main() {
    create();
    extend();
    metadata();
    conflicts();
    invalid();
    header_limit();
    limits();
}
