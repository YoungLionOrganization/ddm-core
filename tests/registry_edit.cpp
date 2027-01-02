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
}  // namespace

int main() {
    ordered();
    create();
}
