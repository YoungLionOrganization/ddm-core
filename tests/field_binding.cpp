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

// ddm-conformance fixtures/complete-layouts.md — ContainerDDM mixed profiles and unknown optional section
constexpr unsigned char container[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x00, 0x14, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x11, 0x00,
    0x00, 0x03, 0x01, 0x01, 0x01, 0x21, 0x19, 0x02, 0x03, 0x01, 0x3a, 0x19, 0x03, 0xff, 0x00, 0x53,
    0x01, 0x44, 0x44, 0x4d, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x15,
    0x00, 0x01, 0x01, 0x03, 0x01, 0x61, 0x01, 0x01, 0x01, 0x14, 0x44, 0x44, 0x4d, 0x00, 0x01, 0x00,
    0x03, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x00, 0x00, 0x02, 0x02, 0x03, 0x02, 0x01,
    0x00, 0x00, 0x01, 0xaa};

// ddm-conformance fixtures/complete-layouts.md — StandardDDM mixed root
constexpr unsigned char mixed[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x02, 0x11, 0x00,
    0x00, 0x02, 0x00, 0x01, 0x01, 0x1c, 0x19, 0x01, 0x01, 0x01, 0x35, 0x16, 0x44, 0x44, 0x4d, 0x00,
    0x01, 0x00, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x15, 0x00, 0x01, 0x01, 0x03, 0x01,
    0x61, 0x01, 0x01, 0x01, 0x14, 0x44, 0x44, 0x4d, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x01, 0x01,
    0x01, 0x01, 0x01, 0x11, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x01};

// ddm-conformance fixtures/container-encrypted.md
constexpr unsigned char encrypted[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x14, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x11, 0x00,
    0x00, 0x01, 0x07, 0x01, 0x03, 0x17, 0x36, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xa3, 0x55, 0x7f, 0x8e, 0xa4,
    0xd3, 0x05, 0x28, 0x3e, 0x64, 0x1e, 0x38, 0xe1, 0xd4, 0xc8, 0x14, 0x8a, 0xe3, 0x0d, 0x3d, 0x4c,
    0x60, 0x6a, 0x6e, 0x06, 0x4f, 0xc4, 0xd2, 0xbb, 0xf3, 0x8c, 0x18, 0x72, 0x60};

constexpr std::array<std::uint64_t, 1> one{1};
constexpr std::array<std::uint64_t, 1> two{2};
constexpr std::array<std::uint64_t, 1> unknown{3};

void sections() {
    const auto root = open(container);
    const auto field = std::get<0>(root.bind_field(id(1), one)).value();
    CHECK(field.entry()->name == "a" && field.declared_type() == Type::unsigned_integer);
    CHECK(field.same_declaration(std::get<0>(root.bind_field(name("a"), one)).value()));
    CHECK(!std::get<0>(root.bind_field(id(1), two)));
    CHECK(!std::get<0>(root.bind_field(id(1), std::array<std::uint64_t, 1>{4})));
    CHECK(std::get<DocumentError>(root.bind_field(id(1))).code == Code::unsupported_feature);
    const auto opaque = std::get<DocumentError>(root.bind_field(id(1), unknown));
    CHECK(opaque.code == Code::unsupported_feature && opaque.path.section_chain.front() == 3);
    const auto standard = open(mixed);
    CHECK(std::get<0>(standard.bind_field(name("a"), std::array<std::uint64_t, 1>{0}))->id() == 1);
    CHECK(!std::get<0>(standard.bind_field(id(1), one)));

    // Wrap two copies of the container. Only the first has UINT field 1.
    std::vector<unsigned char> outer{0x44, 0x44, 0x4d, 0, 1, 1, 20, 0, 1, 1, 1, 1, 1, 0, 17, 0, 0,
                                     2, 8, 20, 1, 28, 84, 9, 20, 1, 112, 84};
    for (int i = 0; i < 2; ++i)
        outer.insert(outer.end(), std::begin(container), std::end(container));
    outer[112 + 33 + 18] = 2;  // INT
    constexpr std::array<std::uint64_t, 2> left{8, 1}, right{9, 1};
    {
        const auto nested_root = open(outer);
        CHECK(!nested_root.validate_all());
        auto path = left;
        const auto a = std::get<0>(nested_root.bind_field(id(1), path)).value();
        path = right;
        const auto b = std::get<0>(nested_root.bind_field(id(1), path)).value();
        CHECK(a.declared_type() == Type::unsigned_integer && b.declared_type() == Type::integer);
        CHECK(!a.same_declaration(b));
        CHECK(a.same_declaration(std::get<0>(nested_root.bind_field(id(1), left)).value()));
        const auto child = std::get<0>(nested_root.section(8)).value();
        CHECK(!a.same_declaration(std::get<0>(child.bind_field(id(1), one)).value()));
    }
    outer[112 + 33] = 0;
    const auto damaged = open(outer);
    CHECK(std::get<0>(damaged.bind_field(id(1), left)).has_value());
    const auto failure = std::get<DocumentError>(damaged.bind_field(id(1), right));
    CHECK(failure.code == Code::invalid_magic && failure.offset == 145);
    CHECK(failure.path.section_chain == std::vector<std::uint64_t>(right.begin(), right.end()));
}

void authentication() {
    constexpr std::array<std::uint64_t, 1> path{7};
    const auto missing = std::get<DocumentError>(open(encrypted).bind_field(id(1), path));
    CHECK(missing.code == (aes_gcm_available() ? Code::key_unavailable : Code::provider_unavailable));
    ReadLimits limits;
    limits.section_key = [](std::uint64_t key) {
        CHECK(key == 9);
        return Aes256Key{};
    };
    const auto result = open(encrypted, limits).bind_field(id(1), path);
    if (!aes_gcm_available()) {
        CHECK(std::get<DocumentError>(result).code == Code::provider_unavailable);
        return;
    }
    CHECK(!std::get<0>(result));
    auto altered = std::to_array(encrypted);
    altered.back() ^= 1;
    const auto error = std::get<DocumentError>(open(altered, limits).bind_field(id(1), path));
    CHECK(error.code == Code::integrity_failure && error.offset == 23);
}

void metadata_only() {
    auto duplicate = std::to_array(nested);
    duplicate[24] = 'r';
    const auto reader = open(duplicate);
    CHECK(std::get<DocumentError>(reader.bind_field(name("r"))).code == Code::invalid_structure);
    CHECK(std::get<0>(reader.bind_field(id(2)))->declared_type() == Type::unsigned_integer);
    CHECK(std::get<DocumentError>(reader.bind_field(id(1), one)).code == Code::invalid_structure);

    auto bad = std::to_array(nested);
    bad.back() = 2;  // Invalid BOOL in the final UNION.
    const auto broken = open(bad);
    CHECK(broken.validate_all().has_value());
    CHECK(std::get<0>(broken.bind_field(id(2)))->entry()->name == "u");
    bad[18] = 0xff;
    CHECK(std::get<DocumentError>(open(bad).bind_field(id(1))).code == Code::unsupported_feature);
    const auto kept = [] {
        auto local = std::to_array(custom);
        std::array<char, 1> key{'c'};
        return std::get<0>(open(local).bind_field(name({key.data(), key.size()}))).value();
    }();
    CHECK(kept.entry()->name == "c" && kept.custom_type()->name_space == "org.test");
}

void limits() {
    CHECK(std::get<DocumentError>(open(container, {.max_container_depth = 0}).bind_field(id(1), one)).code ==
          Code::resource_limit);
    CHECK(std::get<DocumentError>(open(nested, {.max_canonical_work = 6}).bind_field(name("u"))).code ==
          Code::resource_limit);
    CHECK(std::get<0>(open(nested, {.max_canonical_work = 7}).bind_field(name("u"))).has_value());
    CHECK(std::get<DocumentError>(open(defaults, {.max_canonical_work = 1}).bind_field(id(7))).code ==
          Code::resource_limit);

    CancellationToken token;
    const auto ctx = OperationContext::create({}, token);
    const auto root = open(container, {.context = ctx});
    const auto baseline = ctx->usage().live_allocated_bytes;
    {
        const auto result = root.bind_field(id(1), one);
        CHECK(std::get<0>(result).has_value() && ctx->usage().live_allocated_bytes > baseline);
    }
    CHECK(ctx->usage().live_allocated_bytes == baseline);
    CHECK(!std::get<0>(root.bind_field(id(99), one)));
    CHECK(ctx->usage().live_allocated_bytes == baseline);
    token.cancel();
    CHECK(std::get<DocumentError>(root.bind_field(id(1), one)).code == Code::cancelled);
    CHECK(ctx->usage().live_allocated_bytes == baseline);

    const auto capped = OperationContext::create({.max_live_allocated_bytes = baseline});
    const auto limited = open(container, {.context = capped});
    CHECK(std::get<DocumentError>(limited.bind_field(id(1), one)).code == Code::resource_limit);
    CHECK(capped->usage().live_allocated_bytes == baseline);
}
}  // namespace

int main() {
    direct();
    descriptors();
    sections();
    authentication();
    metadata_only();
    limits();
}
