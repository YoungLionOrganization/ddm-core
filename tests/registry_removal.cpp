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

// ddm-conformance fixtures/nested-values.md
constexpr unsigned char nested[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x1d, 0x00,
    0x03, 0x01, 0x10, 0x01, 0x72, 0x02, 0x03, 0x01, 0x75, 0x03, 0x19, 0x01, 0x76, 0x02, 0x01, 0x04,
    0x01, 0x02, 0x01, 0x09, 0x03, 0x03, 0x01, 0x01, 0x01};

// ddm-conformance fixtures/type-registry.md
constexpr unsigned char custom[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x02, 0x01, 0x01, 0x01, 0x00, 0x62, 0x00,
    0x01, 0x01, 0x2c, 0x01, 0x01, 0x63, 0x02, 0x00, 0x01, 0x45, 0x00, 0x00, 0x00, 0x01, 0x10, 0x11,
    0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x07, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x2c, 0x01, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
    0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x03, 0x08, 0x05, 0x6f, 0x72, 0x67, 0x2e, 0x74, 0x65, 0x73, 0x74, 0x43, 0x6f, 0x75,
    0x6e, 0x74, 0x01, 0x01, 0x02, 0x2a, 0x00};

// ddm-conformance fixtures/feature-envelopes.md
constexpr unsigned char optional[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x1a, 0x00,
    0x00, 0x01, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 0xaa, 0xbb, 0x00};

// ddm-conformance fixtures/schema-dynamic.md
constexpr unsigned char rows[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x01, 0x02, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x00,
    0x00, 0x05, 0x02, 0x07, 0x01, 0x01, 0x04, 0x1b, 0x00, 0x03, 0x02, 0x03, 0x2a, 0x04, 0x03, 0x05,
    0x41, 0x42};

// ddm-conformance fixtures/complete-layouts.md — ContainerDDM mixed profiles and unknown optional section
constexpr unsigned char container[]{
    0x44, 0x44, 0x4d, 0x00, 0x01, 0x00, 0x14, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x11, 0x00,
    0x00, 0x03, 0x01, 0x01, 0x01, 0x21, 0x19, 0x02, 0x03, 0x01, 0x3a, 0x19, 0x03, 0xff, 0x00, 0x53,
    0x01, 0x44, 0x44, 0x4d, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x15,
    0x00, 0x01, 0x01, 0x03, 0x01, 0x61, 0x01, 0x01, 0x01, 0x14, 0x44, 0x44, 0x4d, 0x00, 0x01, 0x00,
    0x03, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x00, 0x00, 0x02, 0x02, 0x03, 0x02, 0x01,
    0x00, 0x00, 0x01, 0xaa};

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
    for (std::uint64_t id : {2u, 7u, 99u}) {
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
    for (std::uint64_t id : {5u, 9u}) {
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

void reject(const DocumentResult<Bytes>& result, Code expected) {
    const auto* issue = std::get_if<DocumentError>(&result);
    if (!issue || issue->code != expected) {
        std::cerr << "expected " << static_cast<int>(expected) << ", got "
                  << (issue ? static_cast<int>(issue->code) : -1) << '\n';
        std::abort();
    }
}

void references() {
    auto source = bytes(nested);
    const std::array<std::uint64_t, 1> child{2};
    for (bool dynamic : {false, true}) {
        if (dynamic) {
            source[18] = B{27};
            source[31] = B{5};
            source.insert(source.begin() + 32, B{0x10});
        }
        CHECK(std::get<Bytes>(remove_unused_fields(source, {})) == source);
        reject(remove_unused_fields(source, child), Code::invalid_structure);
    }

    // The first item has no dependencies. Only the last item needs ID 5.
    source = bytes(registered);
    source[35] = B{2};
    source.insert(source.begin() + 36, {B{1}, B{1}, B{1}});
    CHECK(std::get<Bytes>(remove_unused_fields(source, {})) == source);
    reject(remove_unused_fields(source, std::array<std::uint64_t, 1>{5}), Code::invalid_structure);
    source.back() = B{0xff};
    reject(remove_unused_fields(source, {}), Code::invalid_utf8);
    reject(remove_unused_fields(source, seven), Code::invalid_utf8);

    // A present NULL has zero payload bytes but still refers to its slot.
    auto empty = bytes(optional);
    empty.resize(17);
    empty[14] = B{17};
    empty.push_back(B{0});
    source = empty;
    source[14] = B{21};
    source[16] = B{1};
    source.insert(source.begin() + 17, {B{7}, B{0}, B{1}, B{'x'}});
    CHECK(std::get<Bytes>(remove_unused_fields(source, seven)) == empty);
    source.back() = B{1};
    source.insert(source.end(), {B{7}, B{0}});
    CHECK(std::get<Bytes>(remove_unused_fields(source, {})) == source);
    reject(remove_unused_fields(source, seven), Code::invalid_structure);
}

void metadata() {
    auto source = bytes(custom);
    source[14] = B{103};
    source[16] = B{2};
    source.insert(source.begin() + 22, {B{7}, B{44}, B{1}, B{1}, B{'x'}});
    const auto output = std::get<Bytes>(remove_unused_fields(source, seven));
    CHECK(output == bytes(custom));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(output));
    CHECK(reader.type_registry() && reader.field_definition(1)->type_id == 300);

    // Place the list registry on each side of the required type table.
    auto list = bytes(custom);
    list[13] = B{1};
    list[14] = B{93};
    list[16] = B{0};
    list.erase(list.begin() + 17, list.begin() + 22);
    list.resize(93);
    list.insert(list.end(), {B{0}, B{1}, B{44}, B{1}, B{2}, B{42}, B{0}});
    for (int slot : {17, 93}) {
        auto one = list;
        one[14] = B{107};
        one.insert(one.begin() + slot, {B{1}, B{0}, B{1}, B{7}, B{0}, B{0}, B{0}, B{1}, B{1},
                                        B{7}, B{44}, B{1}, B{1}, B{'x'}});
        auto two = one;
        two[14] = B{112};
        two[static_cast<std::size_t>(slot) + 3] = B{12};
        two[static_cast<std::size_t>(slot) + 8] = B{2};
        two.insert(two.begin() + slot + 9, {B{2}, B{1}, B{0}, B{1}, B{'b'}});
        CHECK(std::get<Bytes>(remove_unused_fields(two, std::array<std::uint64_t, 1>{2})) == one);
        CHECK(std::get<Bytes>(remove_unused_fields(one, seven)) == list);
    }

    source = bytes(optional);
    source[14] = B{30};
    source[16] = B{1};
    source.insert(source.begin() + 17, {B{7}, B{1}, B{1}, B{'x'}});
    CHECK(std::get<Bytes>(remove_unused_fields(source, {})) == source);
    reject(remove_unused_fields(source, seven), Code::unsupported_feature);
    source[23] = B{1};
    reject(remove_unused_fields(source, {}), Code::unsupported_feature);
    reject(remove_unused_fields(bytes(container), seven), Code::unsupported_feature);
    reject(remove_unused_fields(bytes(rows), seven), Code::unsupported_feature);
    reject(remove_unused_fields(bytes(packed), {}), Code::unsupported_feature);
}

void limits() {
    const auto source = extended();
    const std::array<std::uint64_t, 2> both{7, 8};
    const auto size = sizeof standard;
    reject(remove_unused_fields(source, both, size - 1), Code::resource_limit);
    reject(remove_unused_fields(source, {}, source.size() - 1), Code::resource_limit);
    reject(remove_unused_fields(source, both, size, {.max_fields = 4}), Code::resource_limit);
    reject(remove_unused_fields(source, both, size, {.max_file_bytes = source.size() - 1}), Code::resource_limit);
    reject(remove_unused_fields(source, both, size, {.max_validation_nodes = 1}), Code::resource_limit);
    const auto check_context = [&](OperationLimits budget) {
        const auto context = OperationContext::create(budget);
        reject(remove_unused_fields(source, both, size, {.context = context}), Code::resource_limit);
        CHECK(context->usage().live_allocated_bytes == 0 && context->usage().output_bytes == 0);
    };
    check_context({.max_output_bytes = size - 1});
    check_context({.max_work = 1});
    check_context({.max_live_allocated_bytes = 1});
    CancellationToken token;
    const auto context = OperationContext::create({.max_output_bytes = size}, token);
    reject(remove_unused_fields(source, std::array<std::uint64_t, 1>{2}, source.size(), {.context = context}),
           Code::invalid_structure);
    CHECK(context->usage().live_allocated_bytes == 0 && context->usage().output_bytes == 0);
    CHECK(std::get<Bytes>(remove_unused_fields(source, both, size, {.context = context})) == bytes(standard));
    CHECK(context->usage().output_bytes == size && context->usage().live_allocated_bytes == 0);
    token.cancel();
    reject(remove_unused_fields(source, both, size, {.context = context}), Code::cancelled);
    CHECK(context->usage().output_bytes == size && context->usage().live_allocated_bytes == 0);
}
}  // namespace

int main() {
    fields();
    lists();
    references();
    metadata();
    limits();
}
