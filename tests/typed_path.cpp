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
    const auto bounded = std::get<DocumentReader>(DocumentReader::open_memory(empty, {.max_value_bytes = 8}));
    constexpr std::array<B, 9> oversized{};
    other.key = {Type::bytes, oversized};
    reject(bounded.resolve_field_path(std::array{root, other}), Code::resource_limit, 1);
    other.key.type = Type::list;
    reject(no_keys.resolve_field_path(std::array{root, other}), Code::unsupported_feature, 1);
}

void versions_and_types() {
    // fixtures/snapshot-delta.md, StandardDDM 1.0 base.
    constexpr unsigned char base[]{
        0x44, 0x44, 0x4d, 0, 1, 0, 1, 0, 1, 1, 1, 1, 1, 0, 21, 0, 1, 1, 3, 1, 'a', 1, 1, 1, 20};
    const auto old = std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(std::span{base})));
    expect(old.resolve_field_path(std::array{root}), Type::unsigned_integer, {B{20}});

    // fixtures/dynamic-field.md, DYNAMIC UINT and opaque sibling.
    constexpr unsigned char tagged[]{
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 25, 0,
        2, 1, 27, 1, 'd', 2, 26, 1, 'x', 2, 1, 2, 3, 42, 2, 2, 0xaa, 0xbb};
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(std::span{tagged})));
    constexpr Step inner{Kind::dynamic_inner, 0, {}, {}, Type::unsigned_integer};
    expect(reader.resolve_field_path(std::array{root}), Type::unsigned_integer, {B{42}});
    expect(reader.resolve_field_path(std::array{root, inner}), Type::unsigned_integer, {B{42}});
    expect(reader.resolve_field_path(std::array{Step{Kind::field_id, 2}}), Type::opaque, {B{0xaa}, B{0xbb}});
    auto stale = inner;
    stale.expected_type = Type::integer;
    reject(reader.resolve_field_path(std::array{root, stale}), Code::conflict, 1);
    reject(reader.resolve_field_path(std::array{root, inner, inner}), Code::invalid_structure, 2);
    reject(old.resolve_field_path(std::array{root, inner}), Code::invalid_structure, 1);

    // fixtures/type-registry.md, local type 300 has UINT storage.
    constexpr unsigned char custom[]{
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 2, 1, 1, 1, 0, 98, 0,
        1, 1, 44, 1, 1, 'c', 2, 0, 1, 69, 0, 0, 0, 1, 16, 17,
        18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 7, 0,
        0, 0, 0, 0, 0, 0, 1, 0, 44, 1, 0, 1, 2, 3, 4, 5,
        6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 3, 0, 0, 0, 0, 0,
        0, 0, 3, 8, 5, 'o', 'r', 'g', '.', 't', 'e', 's', 't', 'C', 'o', 'u',
        'n', 't', 1, 1, 2, 42, 0};
    const auto local = std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(std::span{custom})));
    expect(local.resolve_field_path(std::array{root}), static_cast<Type>(300), {B{42}, B{0}});
}

void presence() {
    const auto header = std::as_bytes(std::span{sequence}).first(23);
    Bytes data(header.begin(), header.end());
    data.insert(data.end(), {B{11}, B{4}, B{0}, B{0}, B{6}, B{0}, B{3}, B{1}, B{0}, B{1}, B{1}, B{0}});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(data));
    const auto item = [&](std::uint64_t index) {
        return reader.resolve_field_path(std::array{root, Step{Kind::index, index}});
    };
    expect(item(0), Type::null, {});
    expect(item(1), Type::bytes, {});
    expect(item(2), Type::unsigned_integer, {B{0}});
    expect(item(3), Type::boolean, {B{0}});
    CHECK(!std::get<View>(item(4)));
    reject(reader.resolve_field_path(std::array{root, first, second}), Code::invalid_structure, 2);
}

void validation() {
    // fixtures/standard-list.md, heterogeneous root.
    constexpr unsigned char list[]{
        0x44, 0x44, 0x4d, 0, 1, 0, 1, 0, 1, 1, 2, 1, 2, 1, 18, 0, 0, 0,
        0, 2, 0, 3, 1, 0, 1, 5, 1, 0, 'A'};
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(std::span{list})));
    CHECK(!reader.validate_all());
    CHECK(std::get<DocumentError>(reader.resolve_field_path(std::array{root})).code == Code::unsupported_feature);

    const auto bytes = std::as_bytes(std::span{sequence});
    Bytes bad(bytes.begin(), bytes.end());
    bad[32] = B{2};  // Last string extends beyond its enclosing TUPLE.
    const auto invalid = std::get<DocumentReader>(DocumentReader::open_memory(bad));
    const auto issue = invalid.validate_all();
    CHECK(issue.has_value());
    for (auto start : {root, Step{Kind::field_id, 99}}) {
        const auto error = std::get<DocumentError>(invalid.resolve_field_path(std::array{start, first}));
        CHECK(error.code == issue->code && error.offset == issue->offset &&
              error.path.logical_index == issue->path.logical_index);
    }
}

void lifetime_and_limits() {
    const auto source = std::as_bytes(std::span{sequence});
    const auto context = OperationContext::create();
    {
        const auto result = [&] {
            const Bytes local(source.begin(), source.end());
            const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(local, {.context = context}));
            return reader.resolve_field_path(letter);
        }();
        CHECK(context->usage().retained_bytes == 10);
        expect(result, Type::string, {B{'A'}});
    }
    CHECK(context->usage().retained_bytes == 0);
    const auto composite = [&] {
        const auto shared = std::make_shared<const Bytes>(source.begin(), source.end());
        const auto reader = std::get<DocumentReader>(DocumentReader::open_shared_memory(shared));
        const auto result = reader.resolve_field_path(std::array{root, second});
        CHECK(std::get<View>(result).value().payload.bytes().data() == shared->data() + 30);
        return result;
    }();
    expect(composite, Type::tuple, {B{1}, B{5}, B{1}, B{'A'}});

    const auto limited = [&](ReadLimits limits) {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(source, limits));
        CHECK(std::get<DocumentError>(reader.resolve_field_path(letter)).code == Code::resource_limit);
    };
    limited({.max_value_depth = 1});
    limited({.max_value_bytes = 9});
    limited({.max_validation_bytes = 0});
    limited({.max_canonical_work = 1});
    limited({.context = OperationContext::create({.max_retained_bytes = 9})});
    CancellationToken token;
    const auto reader = std::get<DocumentReader>(
        DocumentReader::open_memory(source, {.context = OperationContext::create({}, token)}));
    CHECK(std::get<DocumentError>(reader.resolve_field_path({})).code == Code::invalid_structure);
    token.cancel();
    CHECK(std::get<DocumentError>(reader.resolve_field_path(letter)).code == Code::cancelled);
}
}  // namespace

int main() {
    sequences();
    registered_paths();
    collections();
    versions_and_types();
    presence();
    validation();
    lifetime_and_limits();
}
