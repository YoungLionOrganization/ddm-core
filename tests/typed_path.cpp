// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/document.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>

namespace {
using namespace ddm;
using B = std::byte;
using Bytes = std::vector<B>;
using Type = ValueType;
using Code = DocumentErrorCode;
using Kind = PathSegmentKind;
using Step = NestedPathSegment;
using View = std::optional<FieldValueView>;
using Result = DocumentResult<View>;

void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "typed path check failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)

void expect(const Result& result, Type type, const Bytes& bytes) {
    const auto* value = std::get_if<View>(&result);
    CHECK(value && *value && (*value)->type == type && std::ranges::equal((*value)->payload.bytes(), bytes));
}

void reject(const Result& result, Code code, std::size_t segment) {
    const auto* issue = std::get_if<DocumentError>(&result);
    CHECK(issue && issue->code == code && issue->path.logical_index == segment);
}

// ddm-conformance fixtures/nested-values.md, LIST and TUPLE.
constexpr unsigned char sequence[]{
    0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 21, 0,
    1, 1, 17, 1, 'x', 1, 1, 10, 2, 3, 1, 42, 20, 4, 1, 5, 1, 'A'};
constexpr Step root{Kind::field_id, 1};
constexpr Step first{Kind::index, 0};
constexpr Step second{Kind::index, 1};
constexpr std::array letter{root, second, first};

void sequences() {
    const auto source = std::as_bytes(std::span{sequence});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(source));
    expect(reader.resolve_field_path(letter), Type::string, {B{'A'}});
    expect(reader.resolve_field_path(std::array{root, second}), Type::tuple, {B{1}, B{5}, B{1}, B{'A'}});
    expect(reader.resolve_field_path(std::array{Step{Kind::field_name, 0, "x"}, first}),
           Type::unsigned_integer, {B{42}});
    CHECK(!std::get<View>(reader.resolve_field_path(std::array{root, second, second})));
    reject(reader.resolve_field_path(std::array{root, first, first}), Code::invalid_structure, 2);
    reject(reader.resolve_field_path(std::array{first}), Code::invalid_structure, 0);
    reject(reader.resolve_field_path(std::array{root, Step{static_cast<Kind>(99)}}),
           Code::unsupported_feature, 1);
}

void registered_paths() {
    // fixtures/nested-values.md, RECORD and UNION.
    constexpr unsigned char raw[]{
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 29, 0, 3,
        1, 16, 1, 'r', 2, 3, 1, 'u', 3, 25, 1, 'v',
        2, 1, 4, 1, 2, 1, 9, 3, 3, 1, 1, 1};
    const auto bytes = std::as_bytes(std::span{raw});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    constexpr Step member{Kind::field_id, 2};
    constexpr Step tagged{Kind::field_id, 3};
    constexpr Step branch{Kind::union_branch, 0, {}, {}, Type::boolean};
    expect(reader.resolve_field_path(std::array{root, member}), Type::unsigned_integer, {B{9}});
    expect(reader.resolve_field_path(std::array{Step{Kind::field_name, 0, "r"},
                                                Step{Kind::field_name, 0, "u"}}),
           Type::unsigned_integer, {B{9}});
    CHECK(!std::get<View>(reader.resolve_field_path(std::array{member})));
    CHECK(!std::get<View>(reader.resolve_field_path(std::array{root, tagged})));
    CHECK(!std::get<View>(reader.resolve_field_path(std::array{Step{Kind::field_name, 0, "missing"}})));
    expect(reader.resolve_field_path(std::array{tagged, branch}), Type::boolean, {B{1}});
    auto stale = branch;
    stale.expected_type = Type::integer;
    reject(reader.resolve_field_path(std::array{tagged, stale}), Code::conflict, 1);
    reject(reader.resolve_field_path(std::array{tagged, first}), Code::invalid_structure, 1);
    reject(reader.resolve_field_path(std::array{root, first}), Code::invalid_structure, 1);

    auto ambiguous = Bytes(bytes.begin(), bytes.end());
    ambiguous[24] = B{'r'};
    const auto duplicate = std::get<DocumentReader>(DocumentReader::open_memory(ambiguous));
    reject(duplicate.resolve_field_path(std::array{Step{Kind::field_name, 0, "r"}}), Code::invalid_structure, 0);
    expect(duplicate.resolve_field_path(std::array{root, member}), Type::unsigned_integer, {B{9}});
}

void collections() {
    // fixtures/map-set.md. Preserve stored order and the original UINT width.
    constexpr unsigned char raw[]{
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 25, 0,
        2, 1, 18, 1, 'm', 2, 19, 1, 's', 2, 1, 7, 1, 3, 1, 1, 5, 1, 'A',
        2, 8, 2, 3, 1, 1, 3, 2, 0, 1};
    const auto bytes = std::as_bytes(std::span{raw});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    constexpr Step set{Kind::field_id, 2};
    constexpr std::array padded{B{1}, B{0}};
    const Step key{Kind::map_key, 0, {}, {Type::unsigned_integer, padded}};
    expect(reader.resolve_field_path(std::array{root, key}), Type::string, {B{'A'}});
    expect(reader.resolve_field_path(std::array{set, second}), Type::unsigned_integer, {B{0}, B{1}});
    auto other = key;
    other.key.type = Type::integer;
    CHECK(!std::get<View>(reader.resolve_field_path(std::array{root, other})));
    reject(reader.resolve_field_path(std::array{set, key}), Code::invalid_structure, 1);
    reject(reader.resolve_field_path(std::array{root, first}), Code::invalid_structure, 1);
    Bytes empty(bytes.begin(), bytes.end());
    empty[27] = B{1};
    empty[28] = B{0};
    empty.erase(empty.begin() + 29, empty.begin() + 35);
    const auto no_keys = std::get<DocumentReader>(DocumentReader::open_memory(empty));
    CHECK(!std::get<View>(no_keys.resolve_field_path(std::array{root, key})));
    other.key.bytes = {};
    reject(no_keys.resolve_field_path(std::array{root, other}), Code::invalid_structure, 1);
    other.key.type = Type::list;
    reject(no_keys.resolve_field_path(std::array{root, other}), Code::unsupported_feature, 1);
}
}  // namespace

int main() {
    sequences();
    registered_paths();
    collections();
}
