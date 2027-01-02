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
        std::cerr << "type merge check failed at line " << line << '\n';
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
// ddm-conformance fixtures/type-registry.md
constexpr unsigned char total[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x02, 0x01, 0x01, 0x01, 0x00, 0x62, 0x00,
    0x01, 0x01, 0x90, 0x01, 0x01, 0x63, 0x02, 0x00, 0x01, 0x45, 0x00, 0x00, 0x00, 0x01, 0x10, 0x11,
    0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x07, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x90, 0x01, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
    0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x03, 0x08, 0x05, 0x6f, 0x72, 0x67, 0x2e, 0x74, 0x65, 0x73, 0x74, 0x54, 0x6f, 0x74,
    0x61, 0x6c, 0x01, 0x01, 0x01, 0x2a};

// ddm-conformance fixtures/type-registry.md
constexpr unsigned char other[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x02, 0x01, 0x01, 0x01, 0x00, 0x63, 0x00,
    0x01, 0x01, 0x2c, 0x01, 0x01, 0x63, 0x02, 0x00, 0x01, 0x46, 0x00, 0x00, 0x00, 0x01, 0x10, 0x11,
    0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x07, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x2c, 0x01, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
    0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x03, 0x09, 0x05, 0x6f, 0x72, 0x67, 0x2e, 0x6f, 0x74, 0x68, 0x65, 0x72, 0x43, 0x6f,
    0x75, 0x6e, 0x74, 0x01, 0x01, 0x01, 0x2a};

constexpr std::array keep{TypeIdMapping{300, 300}};
constexpr std::array reuse{TypeIdMapping{400, 300}};
constexpr std::array copy_one{ScalarFieldImport{1, 1}};
constexpr std::array append{ScalarFieldImport{1, 2}};

void creation() {
    const auto source = bytes(blank);
    const auto donor = bytes(custom);
    const auto result = std::get<Bytes>(merge_standard_types(
        source, donor, {std::nullopt, catalog, catalog, keep, copy_one}, sizeof custom));
    CHECK(result == donor && donor == bytes(custom) && source == bytes(blank));
}

void equivalent() {
    const auto source = bytes(custom);
    const auto donor = bytes(total);
    const auto result = std::get<Bytes>(merge_standard_types(source, donor, {catalog, catalog, updated, reuse, append}));
    auto expected = source;
    expected[14] = B{103};
    expected[16] = B{2};
    expected[46] = B{8};
    expected[98] = B{2};
    expected.insert(expected.begin() + 22, {B{2}, B{44}, B{1}, B{1}, B{'c'}});
    expected.insert(expected.end(), {B{2}, B{1}, B{42}});
    CHECK(result == expected);
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(result));
    CHECK(!reader.validate_all() && reader.type_definitions().size() == 1);
    CHECK(reader.type_definition(300)->name == "Count" && reader.field_definition(2)->type_id == 300);
    CHECK(source == bytes(custom) && donor == bytes(total));
}

void distinct() {
    const auto source = bytes(custom);
    const auto donor = bytes(other);
    const std::array remap{TypeIdMapping{300, 256}};
    const auto result = std::get<Bytes>(merge_standard_types(source, donor, {catalog, catalog, updated, remap, append}));
    auto expected = source;
    expected[14] = B{146};
    expected[16] = B{2};
    expected[25] = B{112};
    expected[46] = B{8};
    expected[54] = B{2};
    expected[98] = B{2};
    expected.insert(expected.begin() + 56, donor.begin() + 56, donor.begin() + 99);
    expected[56] = B{0};
    expected.insert(expected.begin() + 22, {B{2}, B{0}, B{1}, B{1}, B{'c'}});
    expected.insert(expected.end(), {B{2}, B{1}, B{42}});
    CHECK(result == expected);
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(result));
    CHECK(reader.type_definition(256)->name_space == "org.other");
    CHECK(reader.type_definition(300)->name_space == "org.test");
    CHECK(reader.field_definition(2)->type_id == 256 && reader.type_registry()->revision == 8);
}

void reject(const DocumentResult<Bytes>& result, Code expected, int line) {
    const auto* error = std::get_if<DocumentError>(&result);
    if (!error || error->code != expected) {
        std::cerr << "expected " << static_cast<int>(expected) << ", got "
                  << (error ? static_cast<int>(error->code) : -1) << " at " << line << '\n';
        std::abort();
    }
}
#define REJECT(call, error) reject((call), Code::error, __LINE__)
// ddm-conformance fixtures/feature-envelopes.md
constexpr unsigned char opaque[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x1a, 0x00,
    0x00, 0x01, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 0xaa, 0xbb, 0x00};

// ddm-conformance fixtures/list-registry.md
constexpr unsigned char registered[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x22, 0x00,
    0x00, 0x01, 0x00, 0x01, 0x0a, 0x00, 0x00, 0x00, 0x01, 0x02, 0x05, 0x05, 0x01, 0x73, 0x09, 0x03,
    0x01, 0x6e, 0x00, 0x01, 0x10, 0x08, 0x02, 0x09, 0x02, 0x00, 0x01, 0x05, 0x01, 0x41};

constexpr std::array reversed{TypeIdMapping{300, 500}, TypeIdMapping{400, 256}};
constexpr std::array both{ScalarFieldImport{1, 8}, ScalarFieldImport{2, 7}};

Bytes two_types() {
    auto source = bytes(other);
    const auto second = bytes(total);
    source[14] = B{146};
    source[16] = B{2};
    source[25] = B{112};
    source[54] = B{2};
    source[99] = B{2};
    source.insert(source.begin() + 99, second.begin() + 56, second.begin() + 98);
    source.insert(source.begin() + 22, {B{2}, B{144}, B{1}, B{1}, B{'t'}});
    source.insert(source.end(), {B{2}, B{1}, B{42}});
    return source;
}

void batch() {
    const auto source = bytes(custom);
    const auto donor = two_types();
    const auto output = std::get<Bytes>(merge_standard_types(
        bytes(blank), donor, {{}, catalog, updated, reversed, both}));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(output));
    const auto types = reader.type_definitions();
    CHECK(types.size() == 2 && types[0].local_id == 256 && types[1].local_id == 500);
    CHECK(types[0].name == "Total" && types[1].name_space == "org.other");
    CHECK(reader.field_definition(8)->type_id == 500 && reader.field_definition(7)->type_id == 256);
    CHECK(reader.field_definition(7)->name == "t" && !reader.validate_all());

    const std::array mixed{TypeIdMapping{300, 500}, TypeIdMapping{400, 300}};
    const auto merged = std::get<Bytes>(merge_standard_types(source, donor, {catalog, catalog, updated, mixed, both}));
    const auto view = std::get<DocumentReader>(DocumentReader::open_memory(merged));
    CHECK(view.type_definitions().size() == 2 && view.type_definition(300)->name == "Count");
    CHECK(view.field_definition(8)->type_id == 500 && view.field_definition(7)->type_id == 300);
    const auto only = std::get<Bytes>(merge_standard_types(source, donor, {catalog, catalog, updated, mixed}));
    const auto table = std::get<DocumentReader>(DocumentReader::open_memory(only));
    CHECK(table.info().entry_count == 1 && table.type_definitions().size() == 2);
    CHECK(std::ranges::equal(std::span{only}.last(5), std::span{source}.last(5)));
    CHECK(std::get<Bytes>(merge_standard_types(source, bytes(total), {catalog, catalog, catalog, reuse})) == source);
}

void invalid_maps() {
    const auto source = bytes(custom);
    const auto donor = two_types();
    const std::array duplicate{TypeIdMapping{300, 500}, TypeIdMapping{400, 500}};
    const std::array unordered{reversed[1], reversed[0]};
    const std::array builtin{TypeIdMapping{300, 3}};
    const std::array wrong{TypeIdMapping{400, 400}};
    REJECT(merge_standard_types(bytes(blank), donor, {{}, catalog, updated, duplicate}), invalid_structure);
    REJECT(merge_standard_types(bytes(blank), donor, {{}, catalog, updated, unordered}), invalid_structure);
    REJECT(merge_standard_types(bytes(blank), donor, {{}, catalog, updated, keep}), invalid_structure);
    REJECT(merge_standard_types(bytes(blank), source, {{}, catalog, updated, reversed}), invalid_structure);
    REJECT(merge_standard_types(bytes(blank), source, {{}, catalog, updated, builtin}), invalid_structure);
    REJECT(merge_standard_types(source, bytes(total), {catalog, catalog, updated, wrong}), invalid_structure);
    REJECT(merge_standard_types(source, bytes(other), {catalog, catalog, updated, keep}), conflict);
    auto changed = bytes(total);
    changed[82] = B{2};  // Same tuple, incompatible INT base.
    REJECT(merge_standard_types(source, changed, {catalog, catalog, updated, reuse}), conflict);
    changed = bytes(total);
    changed[74] = B{4};
    REJECT(merge_standard_types(source, changed, {catalog, catalog, updated, reuse}), conflict);
    REJECT(merge_standard_types(source, bytes(total), {updated, catalog, updated, reuse}), conflict);
    REJECT(merge_standard_types(source, bytes(total), {catalog, updated, updated, reuse}), conflict);
    const TypeRegistryIdentity different{identity(32), 7};
    REJECT(merge_standard_types(source, bytes(total), {catalog, different, updated, reuse}), conflict);
    REJECT(merge_standard_types(source, bytes(total), {catalog, catalog, different, reuse}), conflict);
    REJECT(merge_standard_types(source, bytes(total), {{}, catalog, updated, reuse}), conflict);
    CHECK(source == bytes(custom) && donor == two_types());
}

void values() {
    const auto source = bytes(blank);
    const ScalarRegistryMerge create{{}, catalog, catalog, keep, copy_one};
    auto donor = bytes(custom);
    donor[82] = B{6};  // BYTES
    donor[100] = B{0};
    donor.resize(101);
    CHECK(std::get<Bytes>(merge_standard_types(source, donor, create)) == donor);
    donor[98] = B{0};
    donor.resize(99);
    REJECT(merge_standard_types(source, donor, create), invalid_structure);

    donor[82] = B{16};  // An unused RECORD definition still makes this a compound table.
    REJECT(merge_standard_types(source, donor, {{}, catalog, catalog, keep}), unsupported_feature);
    donor = bytes(custom);
    donor[18] = B{3};
    donor[19] = B{0};
    REJECT(merge_standard_types(source, donor, create), unsupported_feature);
    donor[18] = B{27};
    donor[100] = B{4};
    donor.insert(donor.begin() + 101, {B{44}, B{1}});
    REJECT(merge_standard_types(source, donor, create), unsupported_feature);

    donor = bytes(custom);
    donor[82] = B{7};  // DECIMAL with one-byte part lengths
    donor[100] = B{4};
    donor.resize(101);
    donor.insert(donor.end(), {B{1}, B{42}, B{1}, B{0}});
    CHECK(std::get<Bytes>(merge_standard_types(source, donor, create)) == donor);
    auto wide = source;
    wide[10] = B{2};
    wide[14] = B{18};
    wide.resize(20);
    REJECT(merge_standard_types(wide, donor, create), unsupported_feature);
    auto expected = bytes(custom);
    expected[10] = B{2};
    expected[14] = B{100};
    for (int offset : {101, 99, 21, 17}) expected.insert(expected.begin() + offset, B{0});
    CHECK(std::get<Bytes>(merge_standard_types(wide, bytes(custom), create)) == expected);

    const std::array overflow{ScalarFieldImport{1, 256}};
    const std::array missing{ScalarFieldImport{9, 2}};
    const std::array repeated{ScalarFieldImport{1, 2}, ScalarFieldImport{1, 3}};
    REJECT(merge_standard_types(source, bytes(custom), {{}, catalog, catalog, keep, overflow}), invalid_width);
    REJECT(merge_standard_types(source, bytes(custom), {{}, catalog, catalog, keep, missing}), invalid_structure);
    REJECT(merge_standard_types(source, two_types(), {{}, catalog, catalog, reversed, repeated}), invalid_structure);
    REJECT(merge_standard_types(bytes(custom), bytes(total), {catalog, catalog, updated, reuse, copy_one}),
           invalid_structure);
}

void metadata() {
    auto source = bytes(opaque);
    source[9] = B{2};
    const ScalarRegistryMerge create{{}, catalog, catalog, keep, copy_one};
    auto expected = bytes(custom);
    expected[14] = B{107};
    expected.insert(expected.begin() + 22, source.begin() + 17, source.begin() + 26);
    CHECK(std::get<Bytes>(merge_standard_types(source, bytes(custom), create)) == expected);
    expected[14] = B{115};
    expected.insert(expected.begin() + 107, {B{99}, B{0}, B{0}, B{1}, B{0}, B{0}, B{0}, B{0xff}});
    const auto wrapped = expected;
    expected[55] = B{8};
    CHECK(std::get<Bytes>(merge_standard_types(wrapped, bytes(total), {catalog, catalog, updated, reuse})) == expected);
    REJECT(merge_standard_types(bytes(blank), wrapped, create), unsupported_feature);
    source[17] = B{2};
    source[18] = B{0};
    REJECT(merge_standard_types(source, bytes(custom), create), unsupported_feature);
    source[17] = B{99};
    source[19] = B{1};
    REJECT(merge_standard_types(source, bytes(custom), create), unsupported_feature);
    REJECT(merge_standard_types(bytes(blank), bytes(registered), create), unsupported_feature);
    REJECT(merge_standard_types(bytes(opaque), bytes(custom), create), invalid_width);
    source = bytes(blank);
    source[5] = B{0};
    REJECT(merge_standard_types(source, bytes(custom), create), unsupported_feature);

    auto broken = two_types();
    broken[130] = B{5};  // Second base is STRING. Only field 1 was requested.
    broken.back() = B{0xff};
    REJECT(merge_standard_types(bytes(blank), broken, {{}, catalog, updated, reversed, copy_one}), invalid_utf8);
}

void budgets() {
    const auto source = bytes(blank);
    const auto donor = bytes(custom);
    constexpr auto size = sizeof custom;
    const auto run = [&](ReadLimits limits, std::size_t cap = sizeof custom) {
        return merge_standard_types(source, donor, {{}, catalog, catalog, keep, copy_one}, cap, limits);
    };
    REJECT(run({}, size - 1), resource_limit);
    REJECT(run({.max_fields = 0}), resource_limit);
    REJECT(run({.max_file_bytes = size - 1}), resource_limit);
    REJECT(run({.max_value_bytes = 1}), resource_limit);
    REJECT(run({.max_validation_nodes = 0}), resource_limit);
    REJECT(merge_standard_types(donor, bytes(total), {catalog, catalog, updated, reuse, append}, 200,
                                {.max_header_bytes = 102}), resource_limit);
    const auto exhaust = [&](OperationLimits budget) {
        const auto context = OperationContext::create(budget);
        REJECT(run({.context = context}), resource_limit);
        CHECK(context->usage().output_bytes == 0 && context->usage().live_allocated_bytes == 0);
    };
    exhaust({.max_work = 1});
    exhaust({.max_live_allocated_bytes = 1});
    exhaust({.max_output_bytes = size - 1});
    CancellationToken token;
    const auto context = OperationContext::create({.max_output_bytes = size}, token);
    const auto batch = two_types();
    const std::array collision{ScalarFieldImport{1, 2}, ScalarFieldImport{2, 2}};
    REJECT(merge_standard_types(source, batch, {{}, catalog, updated, reversed, collision}, 1024,
                                {.context = context}), invalid_structure);
    CHECK(batch == two_types() && source == bytes(blank));
    CHECK(context->usage().output_bytes == 0 && context->usage().live_allocated_bytes == 0);
    CHECK(std::get<Bytes>(run({.max_header_bytes = 98, .max_fields = 1, .context = context})) == donor);
    CHECK(context->usage().output_bytes == size && context->usage().live_allocated_bytes == 0);
    token.cancel();
    REJECT(run({.context = context}), cancelled);
    CHECK(context->usage().output_bytes == size && context->usage().live_allocated_bytes == 0);
}
}  // namespace

int main() {
    creation();
    equivalent();
    distinct();
    batch();
    invalid_maps();
    values();
    metadata();
    budgets();
}
