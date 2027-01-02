// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/document.hpp>

#include <array>
#include <cstdlib>
#include <iostream>

namespace {
using namespace ddm;
using B = std::byte;
using Bytes = std::vector<B>;
using Kind = PathSegmentKind;
using Step = NestedPathSegment;
using Type = ValueType;
using Code = DocumentErrorCode;

void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "field binding check failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)

// ddm-conformance fixtures/nested-values.md
constexpr unsigned char nested[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x1d, 0x00,
    0x03, 0x01, 0x10, 0x01, 0x72, 0x02, 0x03, 0x01, 0x75, 0x03, 0x19, 0x01, 0x76, 0x02, 0x01, 0x04,
    0x01, 0x02, 0x01, 0x09, 0x03, 0x03, 0x01, 0x01, 0x01};

// ddm-conformance fixtures/list-registry.md
constexpr unsigned char list[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x22, 0x00,
    0x00, 0x01, 0x00, 0x01, 0x0a, 0x00, 0x00, 0x00, 0x01, 0x02, 0x05, 0x05, 0x01, 0x73, 0x09, 0x03,
    0x01, 0x6e, 0x00, 0x01, 0x10, 0x08, 0x02, 0x09, 0x02, 0x00, 0x01, 0x05, 0x01, 0x41};

// ddm-conformance fixtures/type-registry.md
constexpr unsigned char custom[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x02, 0x01, 0x01, 0x01, 0x00, 0x62, 0x00,
    0x01, 0x01, 0x2c, 0x01, 0x01, 0x63, 0x02, 0x00, 0x01, 0x45, 0x00, 0x00, 0x00, 0x01, 0x10, 0x11,
    0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x07, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x2c, 0x01, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
    0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x03, 0x08, 0x05, 0x6f, 0x72, 0x67, 0x2e, 0x74, 0x65, 0x73, 0x74, 0x43, 0x6f, 0x75,
    0x6e, 0x74, 0x01, 0x01, 0x02, 0x2a, 0x00};

// ddm-conformance fixtures/schema-defaults.md
constexpr unsigned char defaults[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x02, 0x00, 0x01, 0x01, 0x02, 0x01, 0x02, 0x01, 0x12, 0x00,
    0x00, 0x00, 0x07, 0x02, 0x00, 0x01, 0x02, 0x00, 0x01, 0x00, 0x07, 0x03, 0x01, 0x00, 0x07, 0x01,
    0x00, 0x2a, 0x02, 0x00, 0x00, 0x00, 0x02, 0x00, 0x01, 0x00};

// ddm-conformance fixtures/schema-dynamic.md
constexpr unsigned char dynamic_rows[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x02, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x00,
    0x00, 0x05, 0x02, 0x07, 0x01, 0x01, 0x04, 0x1b, 0x00, 0x03, 0x02, 0x03, 0x2a, 0x04, 0x03, 0x05,
    0x41, 0x42};

DocumentReader open(std::span<const unsigned char> source, ReadLimits limits = {}) {
    return std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(source), limits));
}

constexpr Step id(std::uint64_t field) { return {Kind::field_id, field}; }
constexpr Step name(std::string_view text) { return {Kind::field_name, 0, text}; }

void direct() {
    const auto reader = open(nested);
    const auto binding = std::get<0>(reader.bind_field(name("u"))).value();
    CHECK(binding.id() == 2 && binding.declared_type() == Type::unsigned_integer);
    CHECK(binding.entry()->name == "u" && !binding.column() && !binding.schema_info());
    CHECK(binding.storage_type() == Type::unsigned_integer && !binding.custom_type());
    CHECK(!std::get<0>(reader.field_view(2)));
    const auto copy = reader;
    CHECK(binding.same_declaration(std::get<0>(copy.bind_field(id(2))).value()));
    CHECK(!binding.same_declaration(std::get<0>(reader.bind_field(id(1))).value()));
    CHECK(!binding.same_declaration(std::get<0>(open(nested).bind_field(id(2))).value()));
    CHECK(!std::get<0>(reader.bind_field(name("U"))));
    CHECK(!std::get<0>(reader.bind_field(id(99))));
    CHECK(std::get<DocumentError>(reader.bind_field(Step{Kind::index})).code == Code::invalid_structure);
    const auto item = std::get<0>(open(list).bind_field(name("s"))).value();
    CHECK(item.id() == 5 && item.declared_type() == Type::string);
}

void descriptors() {
    const auto binding = std::get<0>(open(custom).bind_field(id(1))).value();
    CHECK(binding.declared_type() == static_cast<Type>(300));
    CHECK(binding.storage_type() == Type::unsigned_integer);
    CHECK(binding.type_registry()->revision == 7 && binding.type_registry()->id.front() == B{16});
    const auto* definition = binding.custom_type();
    CHECK(definition && definition->revision == 3 && definition->stable_id.back() == B{15});
    CHECK(definition->local_id == 300 && definition->name_space == "org.test" && definition->name == "Count");

    const auto reader = open(defaults);
    const auto column = std::get<0>(reader.bind_field(id(7))).value();
    CHECK(!column.entry() && column.id() == 7 && column.declared_type() == Type::unsigned_integer);
    CHECK(column.schema_info()->id == 1 && column.schema_info()->revision == 2);
    CHECK(column.column()->width == 1 && column.column()->flags == 7);
    CHECK(column.column()->default_value->bytes == Bytes{B{42}});
    CHECK(!std::get<0>(reader.record_field(0, 7)));
    CHECK(!std::get<0>(reader.bind_field(id(8))));
    CHECK(std::get<DocumentError>(reader.bind_field(name("7"))).code == Code::unsupported_feature);
    const auto variable = std::get<0>(open(dynamic_rows).bind_field(id(4))).value();
    CHECK(variable.declared_type() == Type::dynamic && !variable.storage_type());
}
}  // namespace

int main() {
    direct();
    descriptors();
}
