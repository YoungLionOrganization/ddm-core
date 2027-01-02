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
        std::cerr << "registry removal check failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)

Bytes bytes(std::span<const unsigned char> input) {
    const auto source = std::as_bytes(input);
    return {source.begin(), source.end()};
}

// ddm-conformance fixtures/standard-field.md
constexpr unsigned char standard[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x01, 0x02, 0x01, 0x02, 0x00, 0x2a, 0x00,
    0x03, 0x00, 0x01, 0x05, 0x04, 0x00, 0x6e, 0x61, 0x6d, 0x65, 0x02, 0x03, 0x03, 0x00, 0x61, 0x67,
    0x65, 0x03, 0x05, 0x05, 0x00, 0x73, 0x63, 0x6f, 0x70, 0x65, 0x03, 0x00, 0x01, 0x03, 0x00, 0x41,
    0x6c, 0x69, 0x02, 0x01, 0x00, 0x14, 0x03, 0x04, 0x00, 0x72, 0x65, 0x61, 0x64};

// ddm-conformance fixtures/list-registry.md
constexpr unsigned char registered[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x22, 0x00,
    0x00, 0x01, 0x00, 0x01, 0x0a, 0x00, 0x00, 0x00, 0x01, 0x02, 0x05, 0x05, 0x01, 0x73, 0x09, 0x03,
    0x01, 0x6e, 0x00, 0x01, 0x10, 0x08, 0x02, 0x09, 0x02, 0x00, 0x01, 0x05, 0x01, 0x41};

// ddm-conformance fixtures/complete-layouts.md — PackedDDM variable-width list
constexpr unsigned char packed[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x00, 0x03, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x00,
    0x00, 0x01, 0x03, 0x03, 0x01, 0xff, 0x02, 0x00, 0x01, 0x03, 0x00, 0x00, 0x01};

constexpr std::array<std::uint64_t, 1> seven{7};

Bytes extended() {
    auto source = bytes(standard);
    source[14] = B{54};
    source[16] = B{5};
    source.insert(source.begin() + 42, {B{7}, B{3}, B{3}, B{0}, B{'a'}, B{'g'}, B{'e'},
                                       B{8}, B{1}, B{1}, B{0}, B{'x'}});
    return source;
}

void fields() {
    const auto source = extended();
    const std::array<std::uint64_t, 2> both{8, 7};
    CHECK(std::get<Bytes>(remove_unused_fields(source, both, sizeof standard)) == bytes(standard));
    auto expected = bytes(standard);
    expected[14] = B{47};
    expected[16] = B{4};
    expected.insert(expected.begin() + 42, {B{8}, B{1}, B{1}, B{0}, B{'x'}});
    const auto result = std::get<Bytes>(remove_unused_fields(source, seven));
    CHECK(result == expected);
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(result));
    CHECK(!reader.field_definition(7) && reader.field_definition(8));
    CHECK(std::get<0>(reader.bind_field({PathSegmentKind::field_name, 0, "age"}))->id() == 2);
    for (std::uint64_t id : {2, 7, 99}) {
        const std::array ids{seven.front(), id};
        CHECK(std::get<DocumentError>(remove_unused_fields(source, ids)).code == Code::invalid_structure);
    }
    CHECK(source == extended());
}

void lists() {
    auto source = bytes(registered);
    source[14] = B{38};
    source[20] = B{14};
    source[25] = B{3};
    source.insert(source.begin() + 34, {B{7}, B{1}, B{1}, B{'x'}});
    CHECK(std::get<Bytes>(remove_unused_fields(source, seven)) == bytes(registered));
    for (std::uint64_t id : {5, 9}) {
        const std::array ids{seven.front(), id};
        CHECK(std::get<DocumentError>(remove_unused_fields(source, ids)).code == Code::invalid_structure);
    }

    auto expected = bytes(packed);
    expected[5] = B{1};
    source = expected;
    source[14] = B{30};
    source.insert(source.begin() + 17, {B{1}, B{0}, B{1}, B{6}, B{0}, B{0}, B{0},
                                       B{1}, B{1}, B{7}, B{1}, B{1}, B{'x'}});
    const auto result = std::get<Bytes>(remove_unused_fields(source, seven));
    CHECK(result == expected);
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(result));
    CHECK(reader.field_registry().empty() && !reader.validate_all());
}
} // namespace

int main() {
    fields();
    lists();
}
