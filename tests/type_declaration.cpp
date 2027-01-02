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
}  // namespace

int main() {
    create();
    extend();
}
