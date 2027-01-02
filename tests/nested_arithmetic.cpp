// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/writer.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>

namespace {
using namespace ddm;
using B = std::byte;
using Bytes = std::vector<B>;
using Code = DocumentErrorCode;
using Kind = NestedMutationKind;
using Segment = NestedPathSegment;
using Path = PathSegmentKind;
using Type = ValueType;

void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "nested arithmetic check failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)

NestedMutation edit(std::span<const Segment> path, Kind kind, Type type, std::span<const B> operand) {
    return {.path = path, .kind = kind, .value = {type, operand}};
}

void rejected(const DocumentResult<Bytes>& result, Code code) {
    const auto* problem = std::get_if<DocumentError>(&result);
    CHECK(problem && problem->code == code);
}

void record() {
    // ddm-conformance fixtures/nested-values.md, second example.
    constexpr unsigned char raw[]{
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 29, 0, 3,
        1, 16, 1, 'r', 2, 3, 1, 'u', 3, 25, 1, 'v',
        2, 1, 4, 1, 2, 1, 9, 3, 3, 1, 1, 1};
    const auto literal = std::as_bytes(std::span{raw});
    const Bytes source(literal.begin(), literal.end());
    constexpr std::array path{Segment{Path::field_id, 1}, Segment{Path::field_id, 2}};
    constexpr std::array delta{B{246}};
    constexpr std::array one{B{1}};
    constexpr std::array before{B{255}};
    constexpr std::array after{B{0}, B{1}};
    const auto first = edit(path, Kind::add, Type::unsigned_integer, delta);
    auto second = edit(path, Kind::add, Type::unsigned_integer, one);
    second.expected = TypedValueInput{Type::unsigned_integer, before};
    auto expected = source;
    expected[31] = B{5};
    expected[34] = B{2};
    expected[35] = B{0};
    expected.insert(expected.begin() + 36, B{1});
    const std::array batch{first, second};
    const auto inspect = [&](const Bytes& document, std::span<const B> value) {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(document));
        const auto found = std::get<std::optional<FieldValueView>>(reader.resolve_field_path(path));
        CHECK(found && found->type == Type::unsigned_integer && std::ranges::equal(found->payload.bytes(), value));
    };
    inspect(source, std::array{B{9}});
    const auto output = std::get<Bytes>(mutate_standard_nested(source, batch, WidthGrowthPolicy::reject));
    CHECK(output == expected);
    inspect(output, after);
    auto undo = edit(path, Kind::subtract, Type::unsigned_integer, one);
    undo.expected = TypedValueInput{Type::unsigned_integer, after};
    const auto last = edit(path, Kind::subtract, Type::unsigned_integer, delta);
    CHECK(std::get<Bytes>(mutate_standard_nested(source, std::array{first, second, undo, last})) == source);
    rejected(mutate_standard_nested(source, std::array{first, second, second}), Code::conflict);
    rejected(mutate_standard_nested(source, std::array{first, last, last}), Code::constraint_violation);
    CHECK(std::ranges::equal(literal, source));
}

// Independent of the writer. One registered LIST containing a single
// typed item, with one-byte ID and TYPE slots and one- or two-byte LEN.
Bytes list(Type type, const Bytes& payload, unsigned width = 1) {
    Bytes bytes{B{0x44}, B{0x44}, B{0x4d}, B{0}, B{1}, B{1}, B{1}, B{0}, B{1}, B{1},
                static_cast<B>(width), B{1}, B{1}, B{0}, static_cast<B>(19 + 2 * width), B{0}};
    const auto length = [&](std::size_t n) {
        CHECK(n <= (width == 1 ? 255u : 65535u));
        bytes.push_back(static_cast<B>(n & 255));
        if (width == 2) bytes.push_back(static_cast<B>(n >> 8));
    };
    length(1);
    bytes.push_back(B{1});
    bytes.push_back(B{17});
    length(1);
    bytes.push_back(B{'x'});
    length(1);
    bytes.push_back(B{1});
    length(2 * width + 1 + payload.size());
    length(1);
    bytes.push_back(static_cast<B>(type));
    length(payload.size());
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    return bytes;
}

constexpr std::array item{Segment{Path::field_id, 1}, Segment{Path::index, 0}};

void decimal() {
    // 1.2 + 0.05 = 1.25. Subtracting 0.05 keeps the scale of 1.20.
    const auto base = list(Type::decimal, {B{1}, B{12}, B{1}, B{0xff}});
    constexpr std::array operand{B{1}, B{5}, B{1}, B{0xfe}};
    constexpr std::array sum{B{1}, B{125}, B{1}, B{0xfe}};
    const auto add = edit(item, Kind::add, Type::decimal, operand);
    auto sub = edit(item, Kind::subtract, Type::decimal, operand);
    sub.expected = TypedValueInput{Type::decimal, sum};
    CHECK(std::get<Bytes>(mutate_standard_nested(base, std::array{add})) ==
          list(Type::decimal, {sum.begin(), sum.end()}));
    CHECK(std::get<Bytes>(mutate_standard_nested(base, std::array{add, sub})) ==
          list(Type::decimal, {B{1}, B{120}, B{1}, B{0xfe}}));
}

void boundaries() {
    constexpr std::array one{B{1}};
    const auto change = [&](Type type, const Bytes& input, Kind kind, const Bytes& result) {
        const auto base = list(type, input);
        const auto op = edit(item, kind, type, one);
        const auto output = std::get<Bytes>(mutate_standard_nested(base, std::array{op}));
        CHECK(output == list(type, result));
        const auto inverse = edit(item, kind == Kind::add ? Kind::subtract : Kind::add, type, one);
        CHECK(std::get<Bytes>(mutate_standard_nested(output, std::array{inverse})) == base);
    };
    change(Type::integer, {B{127}}, Kind::add, {B{128}, B{0}});
    change(Type::integer, {B{128}}, Kind::subtract, {B{127}, B{255}});
    Bytes carry(9);
    carry.back() = B{1};
    change(Type::unsigned_integer, Bytes(8, B{255}), Kind::add, carry);

    // 252 bytes plus count, TYPE and LEN exactly fill a one-byte extent.
    const auto base = list(Type::unsigned_integer, Bytes(252, B{255}));
    Bytes grown(253);
    grown.back() = B{1};
    const auto expected = list(Type::unsigned_integer, grown, 2);
    const std::array add{edit(item, Kind::add, Type::unsigned_integer, one)};
    constexpr auto widen = WidthGrowthPolicy::reencode;
    rejected(mutate_standard_nested(base, add, WidthGrowthPolicy::reject), Code::invalid_width);
    CHECK(std::get<Bytes>(mutate_standard_nested(base, add, widen, expected.size())) == expected);
    rejected(mutate_standard_nested(base, add, widen, expected.size() - 1), Code::resource_limit);
    rejected(mutate_standard_nested(base, add, widen, expected.size(), {.max_value_bytes = 255}),
             Code::resource_limit);
    CHECK(base == list(Type::unsigned_integer, Bytes(252, B{255})));

    // The result coefficient itself needs a two-byte LEN. Both operands
    // are valid in the original one-byte context. 1e615 has 2043 bits.
    const auto decimal_base = list(Type::decimal, {B{1}, B{1}, B{2}, B{0x67}, B{2}});
    constexpr std::array unit{B{1}, B{1}, B{1}, B{0}};
    const auto plus = edit(item, Kind::add, Type::decimal, unit);
    const auto minus = edit(item, Kind::subtract, Type::decimal, unit);
    rejected(mutate_standard_nested(decimal_base, std::array{plus}, WidthGrowthPolicy::reject),
             Code::invalid_width);
    Bytes power(256);
    power[0] = B{1};
    for (int i = 0; i < 615; ++i) {
        unsigned digit_carry = 0;
        for (auto& octet : power) {
            const auto product = 10 * std::to_integer<unsigned>(octet) + digit_carry;
            octet = static_cast<B>(product & 255);
            digit_carry = product >> 8;
        }
        CHECK(digit_carry == 0);
    }
    CHECK(power.back() != B{0} && power.back() < B{128} && power.front() == B{0});
    const auto scaled = [&](B low) {
        Bytes payload{B{0}, B{1}};
        payload.insert(payload.end(), power.begin(), power.end());
        payload[2] = low;
        payload.insert(payload.end(), {B{1}, B{0}, B{0}});
        return list(Type::decimal, payload, 2);
    };
    CHECK(std::get<Bytes>(mutate_standard_nested(decimal_base, std::array{plus})) == scaled(B{1}));
    CHECK(std::get<Bytes>(mutate_standard_nested(decimal_base, std::array{plus, minus})) == scaled(B{0}));
}

void selectors() {
    // Local variants of the two fixtures/nested-values.md documents.
    constexpr std::array one{B{1}};
    constexpr auto number = Type::unsigned_integer;
    const auto increment = [&](const Bytes& base, std::span<const Segment> path, std::size_t offset) {
        auto expected = base;
        expected.at(offset) = B{43};
        const std::array add{edit(path, Kind::add, number, one)};
        CHECK(std::get<Bytes>(mutate_standard_nested(base, add)) == expected);
    };
    constexpr Segment root{Path::field_id, 1};
    constexpr Segment index{Path::index, 0};
    const auto tuple = list(Type::tuple, {B{1}, B{3}, B{1}, B{42}});
    increment(tuple, std::array{root, index, index}, tuple.size() - 1);
    const auto tagged = list(Type::union_value, {B{3}, B{1}, B{42}});
    constexpr Segment branch{Path::union_branch, 0, {}, {}, number};
    increment(tagged, std::array{root, index, branch}, tagged.size() - 1);
    const auto map = list(Type::map, {B{1}, B{3}, B{1}, B{1}, B{3}, B{1}, B{42}});
    constexpr std::array padded{B{1}, B{0}};
    const Segment key{Path::map_key, 0, {}, {number, padded}};
    increment(map, std::array{root, index, key}, map.size() - 1);

    // Standard 1.0 base in fixtures/snapshot-delta.md.
    constexpr unsigned char legacy[]{
        0x44, 0x44, 0x4d, 0, 1, 0, 1, 0, 1, 1, 1, 1, 1, 0, 21, 0,
        1, 1, 3, 1, 'a', 1, 1, 1, 20};
    const auto original = std::as_bytes(std::span{legacy});
    auto next = Bytes(original.begin(), original.end());
    next.back() = B{21};
    const std::array field{root};
    CHECK(std::get<Bytes>(mutate_standard_nested(original, std::array{edit(field, Kind::add, number, one)})) ==
          next);

    // fixtures/dynamic-field.md, DYNAMIC UINT and opaque sibling.
    constexpr unsigned char raw[]{
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 25, 0,
        2, 1, 27, 1, 'd', 2, 26, 1, 'x', 2, 1, 2, 3, 42, 2, 2, 0xaa, 0xbb};
    const auto bytes = std::as_bytes(std::span{raw});
    const Bytes base(bytes.begin(), bytes.end());
    constexpr Segment inner{Path::dynamic_inner, 0, {}, {}, number};
    increment(base, std::array{root, inner}, 29);
    rejected(mutate_standard_nested(base, std::array{edit(field, Kind::add, number, one)}),
             Code::unsupported_feature);
    auto extended = list(number, {B{42}});
    extended[14] = B{30};
    extended.insert(extended.begin() + 21, {B{0x62}, B{2}, B{0}, B{2}, B{0}, B{0}, B{0}, B{0}, B{0xff}});
    increment(extended, item, extended.size() - 1);
}

void failures() {
    constexpr auto number = Type::unsigned_integer;
    constexpr std::array one{B{1}};
    const auto base = list(number, {B{9}});
    const auto first = edit(item, Kind::add, number, one);
    const auto fail = [&](const NestedMutation& second, Code code) {
        rejected(mutate_standard_nested(base, std::array{first, second}), code);
        CHECK(base == list(number, {B{9}}));
    };
    fail(edit(item, Kind::add, Type::integer, one), Code::constraint_violation);
    fail(edit(item, Kind::subtract, number, {}), Code::invalid_structure);
    fail(edit(item, static_cast<Kind>(99), number, one), Code::unsupported_feature);
    auto path = item;
    path.back().id_or_index = 1;
    fail(edit(path, Kind::add, number, one), Code::invalid_structure);
    path.back().kind = static_cast<Path>(99);
    fail(edit(path, Kind::add, number, one), Code::unsupported_feature);
    rejected(mutate_standard_nested(list(Type::null, {}), std::array{first}), Code::unsupported_feature);
    rejected(mutate_standard_nested(list(Type::floating, Bytes(4)), std::array{first}), Code::unsupported_feature);
    const auto dec = list(Type::decimal, {B{1}, B{1}, B{1}, B{0}});
    constexpr std::array bad{B{0}, B{1}, B{0}};
    rejected(mutate_standard_nested(dec, std::array{edit(item, Kind::add, Type::decimal, bad)}),
             Code::invalid_structure);
    constexpr std::array huge_scale{B{1}, B{1}, B{3}, B{1}, B{0}, B{1}};
    rejected(mutate_standard_nested(dec, std::array{edit(item, Kind::add, Type::decimal, huge_scale)}),
             Code::resource_limit);

    // fixtures/type-registry.md, local type 300 has UINT storage.
    constexpr unsigned char raw[]{
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 2, 1, 1, 1, 0, 98, 0,
        1, 1, 44, 1, 1, 'c', 2, 0, 1, 69, 0, 0, 0, 1, 16, 17,
        18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 7, 0,
        0, 0, 0, 0, 0, 0, 1, 0, 44, 1, 0, 1, 2, 3, 4, 5,
        6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 3, 0, 0, 0, 0, 0,
        0, 0, 3, 8, 5, 'o', 'r', 'g', '.', 't', 'e', 's', 't', 'C', 'o', 'u',
        'n', 't', 1, 1, 2, 42, 0};
    const auto custom = std::as_bytes(std::span{raw});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(custom));
    CHECK(!reader.validate_all() && reader.type_definition(300) && reader.type_definition(300)->base == number);
    rejected(mutate_standard_nested(custom, std::array{edit(std::span{item}.first(1), Kind::add, number, one)}),
             Code::unsupported_feature);

    const auto run = [&](ReadLimits limits) {
        return mutate_standard_nested(base, std::array{first}, WidthGrowthPolicy::reencode, 1024, limits);
    };
    const auto ctx = OperationContext::create();
    CHECK(std::get<Bytes>(run({.context = ctx})) == list(number, {B{10}}));
    const auto usage = ctx->usage();
    CHECK(usage.work && usage.allocated_bytes && usage.output_bytes == base.size());
    CHECK(!usage.live_allocated_bytes && !usage.retained_bytes);
    const auto deny = [&](OperationLimits budget) {
        const auto limited = OperationContext::create(budget);
        rejected(run({.context = limited}), Code::resource_limit);
        CHECK(!limited->usage().live_allocated_bytes && !limited->usage().retained_bytes);
    };
    deny({.max_work = usage.work - 1});
    deny({.max_allocated_bytes = usage.allocated_bytes - 1});
    deny({.max_output_bytes = base.size() - 1});
    rejected(run({.max_value_depth = 0}), Code::resource_limit);
    ctx->cancel();
    rejected(run({.context = ctx}), Code::cancelled);
    CHECK(base == list(number, {B{9}}));
}
}  // namespace

int main() {
    record();
    decimal();
    boundaries();
    selectors();
    failures();
}
