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
    CHECK(std::get<Bytes>(mutate_standard_nested(source, batch, WidthGrowthPolicy::reject)) == expected);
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
}  // namespace

int main() {
    record();
    decimal();
}
