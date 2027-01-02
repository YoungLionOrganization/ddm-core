// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/semantic_delta.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <iostream>

namespace {
using namespace ddm;
using B = std::byte;
using Bytes = std::vector<B>;
using Code = DocumentErrorCode;
using Op = FieldDeltaKind;
using Guard = FieldExpectation;

void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "ordered delta check failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)

void rejected(const DocumentResult<Bytes>& result, Code code,
              std::optional<std::size_t> step = {}, std::optional<std::uint64_t> field = {}) {
    const auto* problem = std::get_if<DocumentError>(&result);
    CHECK(problem && problem->code == code && problem->path.logical_index == step);
    if (field) CHECK(problem->field_id == field && problem->path.field_id == field);
}

void arithmetic() {
    // ddm-conformance fixtures/standard-field.md, STD-FIELD-001.
    constexpr unsigned char input[]{
        0x44, 0x44, 0x4D, 0, 1, 0, 1, 0, 1, 1, 2, 1, 2, 0, 42, 0, 3, 0,
        1, 5, 4, 0, 'n', 'a', 'm', 'e', 2, 3, 3, 0, 'a', 'g', 'e',
        3, 5, 5, 0, 's', 'c', 'o', 'p', 'e', 3, 0, 1, 3, 0, 'A', 'l', 'i',
        2, 1, 0, 20, 3, 4, 0, 'r', 'e', 'a', 'd'};
    const auto bytes = std::as_bytes(std::span{input});
    const Bytes base(bytes.begin(), bytes.end());
    constexpr std::array padded{B{20}, B{0}};
    constexpr std::array increase{B{236}};
    constexpr std::array grown{B{0}, B{1}};
    constexpr std::array one{B{1}};
    const std::array edits{
        FieldDelta{2, Op::add, increase, Guard::equal, padded},
        FieldDelta{2, Op::subtract, one, Guard::equal, grown}};
    auto expected = base;
    expected[53] = B{255};
    CHECK(std::get<Bytes>(apply_ordered_field_delta(base, edits)) == expected);
    auto wide = base;
    wide[51] = B{2};
    wide[53] = B{0};
    wide.insert(wide.begin() + 54, B{1});
    CHECK(std::get<Bytes>(apply_ordered_field_delta(base, std::span{edits}.first(1))) == wide);
    rejected(apply_ordered_field_delta(base, std::array{edits[1], edits[0]}), Code::constraint_violation, 0, 2);
    rejected(apply_ordered_field_delta(base, std::array{edits[0], edits[0]}), Code::constraint_violation, 1, 2);
    const std::array underflow{edits[0], edits[1], FieldDelta{2, Op::subtract, grown}};
    rejected(apply_ordered_field_delta(base, underflow), Code::constraint_violation, 2, 2);
    rejected(apply_ordered_field_delta(base, edits, {}, {.max_file_bytes = base.size()}),
             Code::resource_limit, 0);
    constexpr std::array bad{B{0xff}};
    const std::array malformed{edits[0], FieldDelta{1, Op::set, bad}, FieldDelta{1, Op::set, {}}};
    rejected(apply_ordered_field_delta(base, malformed), Code::invalid_utf8, 1);
    rejected(apply_ordered_field_delta(base, std::array{edits[0], FieldDelta{9, Op::remove}}),
             Code::invalid_structure, 1, 9);

    if (aes_gcm_available()) {
        const auto from = std::get<Sha256Digest>(sha256(base));
        const auto to = std::get<Sha256Digest>(sha256(expected));
        CHECK(std::get<Bytes>(apply_ordered_field_delta(base, edits,
            {.expected_base = from, .expected_target = to})) == expected);
        rejected(apply_ordered_field_delta(base, edits, {.expected_base = to}), Code::integrity_failure);
        rejected(apply_ordered_field_delta(base, edits, {.expected_target = from}), Code::integrity_failure);
    } else {
        rejected(apply_ordered_field_delta(base, edits, {.expected_base = Sha256Digest{}}),
                 Code::provider_unavailable);
        rejected(apply_ordered_field_delta(base, edits, {.expected_target = Sha256Digest{}}),
                 Code::provider_unavailable);
    }
    CHECK(std::ranges::equal(base, bytes));
}

void presence_and_limits() {
    // ddm-conformance fixtures/standard-bytes-fields.md, StandardDDM 1.1.
    constexpr unsigned char input[]{
        0x44, 0x44, 0x4D, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 32, 0,
        2, 1, 6, 4, 'd', 'a', 't', 'a', 2, 6, 5, 'e', 'm', 'p', 't', 'y',
        2, 1, 5, 0, 0xff, 'a', 'b', 'c', 2, 0};
    const auto bytes = std::as_bytes(std::span{input});
    const Bytes base(bytes.begin(), bytes.end());
    constexpr std::array value{B{0x42}};
    const std::array edits{
        FieldDelta{2, Op::remove, {}, Guard::equal, {}},
        FieldDelta{2, Op::set, {}, Guard::missing},
        FieldDelta{2, Op::set, value, Guard::equal, {}}};
    const auto target = [](Bytes source) {
        source.back() = B{1};
        source.push_back(B{0x42});
        return source;
    };
    CHECK(std::get<Bytes>(apply_ordered_field_delta(base, {})) == base);
    rejected(apply_ordered_field_delta(base, {}, {.max_staged_bytes = 41}), Code::resource_limit);
    const auto context = OperationContext::create();
    const auto exact = apply_ordered_field_delta(base, edits, {.max_operations = 3, .max_staged_bytes = 125},
                                                 {.context = context});
    CHECK(std::get<Bytes>(exact) == target(base));
    const auto usage = context->usage();
    CHECK(usage.output_bytes == 40 + 42 + 43 && usage.work && usage.allocated_bytes);
    CHECK(!usage.live_allocated_bytes && !usage.retained_bytes && usage.peak_retained_bytes >= 42);
    rejected(apply_ordered_field_delta(base, edits, {.max_operations = 2}), Code::resource_limit);
    rejected(apply_ordered_field_delta(base, edits, {.max_staged_bytes = 124}), Code::resource_limit, 2);
    rejected(apply_ordered_field_delta(base, std::array{edits[0], edits[2]}), Code::constraint_violation, 1, 2);
    rejected(apply_ordered_field_delta(base, std::array{edits[0], edits[1], edits[1]}),
             Code::constraint_violation, 2, 2);
    const std::array<B, 6> oversize{};
    rejected(apply_ordered_field_delta(base, std::array{FieldDelta{2, Op::remove}, FieldDelta{1, Op::set, oversize}},
                                       {}, {.max_value_bytes = 5}), Code::resource_limit, 1, 1);
    rejected(apply_ordered_field_delta(base, std::array{edits[0], FieldDelta{1, Op::remove, value}}),
             Code::invalid_structure, 1, 1);
    rejected(apply_ordered_field_delta(base, std::array{edits[0], FieldDelta{1, Op::remove, {},
                                                                              static_cast<Guard>(99)}}),
             Code::unsupported_feature, 1, 1);
    const auto deny = [&](OperationLimits budget) {
        const auto limited = OperationContext::create(budget);
        const auto result = apply_ordered_field_delta(base, edits, {}, {.context = limited});
        const auto* problem = std::get_if<DocumentError>(&result);
        CHECK(problem && problem->code == Code::resource_limit && problem->path.logical_index);
        CHECK(!limited->usage().live_allocated_bytes && !limited->usage().retained_bytes);
    };
    deny({.max_output_bytes = 124});
    deny({.max_retained_bytes = 0});
    deny({.max_work = usage.work - 1});
    deny({.max_allocated_bytes = usage.allocated_bytes - 1});
    context->cancel();
    rejected(apply_ordered_field_delta(base, edits, {}, {.context = context}), Code::cancelled);
    CHECK(std::ranges::equal(base, bytes));

    auto extended = base;
    extended[14] = B{41};
    extended.insert(extended.begin() + 32, {B{0x62}, B{2}, B{0}, B{2}, B{0}, B{0}, B{0}, B{0}, B{0xff}});
    CHECK(std::get<Bytes>(apply_ordered_field_delta(extended, edits)) == target(extended));
}

void publication(const std::filesystem::path& directory) {
    namespace fs = std::filesystem;
    CHECK(fs::create_directory(directory));
    const auto target = directory / "snapshot.ddm";
    // Independent 1.1 RECORD and UNION, fixtures/nested-values.md, second example.
    constexpr unsigned char input[]{
        0x44, 0x44, 0x4d, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 29, 0, 3,
        1, 16, 1, 'r', 2, 3, 1, 'u', 3, 25, 1, 'v',
        2, 1, 4, 1, 2, 1, 9, 3, 3, 1, 1, 1};
    const auto literal = std::as_bytes(std::span{input});
    const Bytes source(literal.begin(), literal.end());
    constexpr std::array off{B{1}, B{1}, B{0}};
    constexpr std::array<std::uint64_t, 2> path{1, 2};
    constexpr std::array wide{B{0}, B{1}};
    const std::array<FieldTransactionStep, 2> steps{
        FieldDelta{3, Op::set, off}, RecordFieldReplacement{path, wide}};
    auto expected = source;
    expected[31] = B{5};
    expected[34] = B{2};
    expected[35] = B{0};
    expected.insert(expected.begin() + 36, B{1});
    expected.back() = B{0};

    const auto verify = [&](const Bytes& bytes) {
        CHECK(fs::file_size(target) == bytes.size());
        std::ifstream file(target, std::ios::binary);
        for (auto value : bytes) CHECK(file.get() == std::to_integer<int>(value));
        CHECK(file.get() == std::char_traits<char>::eof() && file.eof());
        CHECK(std::ranges::equal(source, literal));
    };
    CHECK(!publish_field_transaction(source, steps, target));
    verify(expected);
    const auto collision = publish_field_transaction(source, {}, target);
    CHECK(collision && collision->code == Code::destination_exists);
    verify(expected);
    CHECK(fs::remove(target));
    CHECK(!publish_field_transaction(source, {}, target));
    verify(source);
    CHECK(fs::remove(target));
    const auto rollback = [&](std::span<const FieldTransactionStep> edits, Code code,
                              std::optional<std::size_t> step, OrderedFieldDeltaOptions options = {},
                              ReadLimits limits = {}) {
        if (!limits.context) limits.context = OperationContext::create();
        const auto failure = publish_field_transaction(source, edits, target, options, limits);
        CHECK(failure && failure->code == code && failure->path.logical_index == step);
        const auto usage = limits.context->usage();
        CHECK(!usage.live_allocated_bytes && !usage.retained_bytes && !usage.temp_storage_bytes);
        CHECK(std::ranges::equal(source, literal) && fs::is_empty(directory));
        return usage;
    };
    constexpr std::array old_record{B{1}, B{2}, B{1}, B{9}};
    constexpr std::array current_record{B{1}, B{2}, B{2}, B{0}, B{1}};
    std::array guarded{steps[0], steps[1], FieldTransactionStep{
        FieldDelta{1, Op::remove, {}, Guard::equal, old_record}}};
    rollback(guarded, Code::constraint_violation, 2);
    guarded[2] = FieldDelta{1, Op::remove, {}, Guard::equal, current_record};
    CHECK(!publish_field_transaction(source, guarded, target));
    auto removed = expected;
    removed[29] = B{1};
    removed.erase(removed.begin() + 30, removed.begin() + 37);
    verify(removed);
    CHECK(fs::remove(target));

    const auto nested = [&](std::span<const std::uint64_t> ids, std::span<const B> payload) {
        return std::array{steps[0], FieldTransactionStep{RecordFieldReplacement{ids, payload}}};
    };
    constexpr std::array<std::uint64_t, 2> absent{1, 99};
    constexpr std::array<std::uint64_t, 2> scalar{3, 2};
    rollback(nested({}, wide), Code::invalid_structure, 1);
    rollback(nested(std::span{path}.first(1), wide), Code::invalid_structure, 1);
    rollback(nested(absent, wide), Code::invalid_structure, 1);
    rollback(nested(scalar, wide), Code::invalid_structure, 1);
    rollback(nested(path, {}), Code::invalid_structure, 1);
    const std::array<FieldTransactionStep, 2> missing{FieldDelta{1, Op::remove}, steps[1]};
    rollback(missing, Code::invalid_structure, 1);
    const std::array<std::uint64_t, 258> deep{};
    rollback(nested(deep, wide), Code::resource_limit, 1);
    rollback(steps, Code::resource_limit, 1, {}, {.max_value_bytes = 4});
    rollback(steps, Code::resource_limit, 1, {}, {.max_file_bytes = 41});
    const Bytes limit(252, B{1});
    CHECK(!publish_field_transaction(source, nested(path, limit), target));
    auto largest = source;
    largest[31] = B{255};
    largest[34] = B{252};
    largest[35] = B{1};
    largest.insert(largest.begin() + 36, 251, B{1});
    largest.back() = B{0};
    verify(largest);
    CHECK(fs::remove(target));
    rollback(nested(path, Bytes(253, B{1})), Code::invalid_width, 1);

    rollback(steps, Code::resource_limit, {}, {.max_operations = 1});
    rollback(steps, Code::resource_limit, 1, {.max_staged_bytes = 82});
    rollback(steps, Code::resource_limit, {}, {}, {.context = OperationContext::create({.max_output_bytes = 124})});
    rollback(steps, Code::resource_limit, {}, {},
             {.context = OperationContext::create({.max_temp_storage_bytes = 41})});
    const auto ctx = OperationContext::create({.max_output_bytes = 125, .max_temp_storage_bytes = 42});
    CHECK(!publish_field_transaction(source, steps, target, {.max_operations = 2, .max_staged_bytes = 83},
                                     {.context = ctx}));
    verify(expected);
    CHECK(fs::remove(target));
    const auto usage = ctx->usage();
    CHECK(usage.output_bytes == 125 && usage.peak_temp_storage_bytes == 42);
    CHECK(!usage.live_allocated_bytes && !usage.retained_bytes && !usage.temp_storage_bytes);
    ctx->cancel();
    rollback(steps, Code::cancelled, {}, {}, {.context = ctx});

    if (aes_gcm_available()) {
        const auto from = std::get<Sha256Digest>(sha256(source));
        const auto to = std::get<Sha256Digest>(sha256(expected));
        CHECK(!publish_field_transaction(source, steps, target, {.expected_base = from, .expected_target = to}));
        verify(expected);
        CHECK(fs::remove(target));
        CHECK(!rollback(steps, Code::integrity_failure, {}, {.expected_base = to}).output_bytes);
        CHECK(!rollback(steps, Code::integrity_failure, {}, {.expected_target = from}).peak_temp_storage_bytes);
    } else {
        rollback(steps, Code::provider_unavailable, {}, {.expected_base = Sha256Digest{}});
        rollback(steps, Code::provider_unavailable, {}, {.expected_target = Sha256Digest{}});
    }
    const auto extended = [](Bytes bytes) {
        bytes[14] = B{38};
        bytes.insert(bytes.begin() + 29, {B{0x62}, B{2}, B{0}, B{2}, B{0}, B{0}, B{0}, B{0}, B{0xff}});
        return bytes;
    };
    CHECK(!publish_field_transaction(extended(source), steps, target));
    verify(extended(expected));
    CHECK(fs::remove(target));
    CHECK(fs::remove(directory));
}
}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    publication(argv[1]);
    arithmetic();
    presence_and_limits();
}
