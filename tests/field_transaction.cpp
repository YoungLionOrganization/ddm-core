// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/storage.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

namespace {
using namespace ddm;
using B = std::byte;
using Bytes = std::vector<B>;
using Path = std::filesystem::path;

void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "field transaction check failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)

template<class T>
T take(DocumentResult<T> result) {
    if (const auto* error = std::get_if<DocumentError>(&result)) {
        std::cerr << "unexpected document error " << static_cast<int>(error->code) << " at " << error->offset << "\n";
        std::abort();
    }
    return std::get<T>(std::move(result));
}

void store(const Path& path, const Bytes& bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    file.close();
    CHECK(file.good());
}

Bytes load(const Path& path) {
    Bytes data(static_cast<std::size_t>(std::filesystem::file_size(path)));
    std::ifstream file(path, std::ios::binary);
    file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    CHECK(file.good());
    return data;
}

Bytes original() {
    // ddm-conformance fixtures/standard-bytes-fields.md
    constexpr unsigned char raw[]{
        0x44, 0x44, 0x4D, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 0x20, 0,
        2, 1, 6, 4, 0x64, 0x61, 0x74, 0x61, 2, 6, 5, 0x65, 0x6D, 0x70, 0x74, 0x79,
        2, 1, 5, 0, 0xFF, 0x61, 0x62, 0x63, 2, 0};
    const auto bytes = std::as_bytes(std::span{raw});
    return {bytes.begin(), bytes.end()};
}

// 5.2.4.4. A new segment owns its registry and resolves references in
// the final directory, even when widening moves every old section.
void segments(const Path& path) {
    using enum DocumentErrorCode;
    using enum WidthGrowthPolicy;
    const auto data = original();
    const Bytes opaque{B{0xff}, B{0}};
    const Bytes link{B{0x44}, B{0x44}, B{0x4d}, B{0}, B{1}, B{1}, B{1}, B{0},
        B{1}, B{1}, B{1}, B{1}, B{1}, B{0}, B{21}, B{0},
        B{1}, B{1}, B{0x15}, B{1}, B{'r'}, B{1}, B{1}, B{1}, B{7}};
    const std::array sections{ContainerSection{7, 1, true, data}, ContainerSection{8, 1, true, link},
                              ContainerSection{9, 0xff, false, opaque}};
    const std::array features{FeatureEnvelope{610, false, {B{42}}}};
    const auto source = take(encode_container(sections, 2048, {}, features));
    store(path, source);
    const auto target = path.parent_path() / "next.ddm";
    const auto append = [&](const Bytes& bytes, std::uint64_t id, WidthGrowthPolicy policy,
                            ReadLimits limits = {}, std::size_t cap = 2048, bool short_input = false) {
        struct Forward : std::streambuf {
            explicit Forward(std::string& input) { setg(input.data(), input.data(), input.data()+input.size()); }
        };
        std::string input(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        if (!short_input) input.push_back('!');
        Forward buffer(input);
        std::istream stream(&buffer);
        auto result = publish_new_segment(path, target, id, stream, bytes.size() + (short_input ? 1u : 0u),
                                          policy, cap, limits);
        if (!result) CHECK(stream.get() == '!');
        if (result && (result->code == invalid_width || id == 7)) CHECK(stream.peek() == 'D');
        CHECK(load(path) == source);
        if (limits.context) {
            CHECK(!limits.context->usage().live_allocated_bytes && !limits.context->usage().temp_storage_bytes);
        }
        for (const auto& entry : std::filesystem::directory_iterator(path.parent_path())) {
            CHECK(entry.path() == path || entry.path() == target);
        }
        return result;
    };
    std::istringstream untouched("segment");
    CHECK(publish_new_segment(path, target, 10, untouched, 0, reject)->code == invalid_structure);
    auto truncated = source;
    truncated.pop_back();
    store(path, truncated);
    CHECK(publish_new_segment(path, target, 10, untouched, 7, reject).has_value());
    CHECK(untouched.peek() == 's' && load(path) == truncated && !std::filesystem::exists(target));
    store(path, source);
    CHECK(append(link, 7, reencode)->code == invalid_structure);
    CHECK(append(link, 256, reject)->code == invalid_width);
    CHECK(append(link, 256, static_cast<WidthGrowthPolicy>(99))->code == invalid_structure);
    CHECK(append(link, 256, reencode, {}, 2048, true).has_value());
    auto bad = link;
    bad.back() = B{99};
    ReadLimits limits;
    limits.context = OperationContext::create();
    CHECK(append(bad, 256, reencode, limits).has_value());
    CHECK(limits.context->usage().peak_temp_storage_bytes > source.size());
    bad = link;
    bad[5] = B{0};
    CHECK(append(bad, 256, reencode).has_value());
    CHECK(append(take(encode_blob({})), 256, reencode).has_value());
    const std::array values{RecordValueInput{ValueType::bytes, opaque}};
    const auto list = take(encode_sequence(Profile::standard, SequenceLayout::heterogeneous,
                                           ValueType::bytes, values, {1,1,1,1,1}));
    CHECK(append(list, 256, reencode)->code == unsupported_feature);
    limits.context = OperationContext::create({.max_work = 0});
    CHECK(append(link, 256, reencode, limits)->code == resource_limit);
    limits.context = OperationContext::create({.max_live_allocated_bytes = 1});
    CHECK(append(link, 256, reencode, limits)->code == resource_limit);
    CHECK(append(link, 256, reencode, {}, source.size())->code == resource_limit);
    limits.context = OperationContext::create({.max_temp_storage_bytes = 1});
    CHECK(append(link, 256, reencode, limits)->code == resource_limit);
    limits.context = OperationContext::create({.max_output_bytes = 1});
    CHECK(append(link, 256, reencode, limits)->code == resource_limit);
    limits.context = OperationContext::create();
    limits.context->cancel();
    CHECK(append(link, 256, reencode, limits)->code == cancelled);
    CHECK(!std::filesystem::exists(target));
    limits.context = OperationContext::create();
    CHECK(!append(link, 256, reencode, limits));
    const auto saved = load(target);
    CHECK(limits.context->usage().output_bytes == saved.size());
    CHECK(append(data, 10, reject)->code == destination_exists && load(target) == saved);
    const auto before = take(DocumentReader::open_memory(source));
    const auto after = take(DocumentReader::open_memory(saved));
    CHECK(!after.validate_all() && after.info().id_width == 2 && after.sections().size() == 4);
    CHECK(after.features().size() == 1 && after.features()[0].payload == features[0].payload);
    CHECK(after.sections()[0].offset > before.sections()[0].offset);
    CHECK(after.sections().back().id == 256 && after.sections().back().required &&
          !after.sections().back().encrypted && std::ranges::equal(take(after.section_bytes(256))->bytes(), link));
    for (std::size_t i = 0; i < sections.size(); ++i) {
        CHECK(after.sections()[i].id == sections[i].id && after.sections()[i].required == sections[i].required);
        CHECK(std::ranges::equal(take(after.section_bytes(sections[i].id))->bytes(), sections[i].document));
    }
    for (auto id : {8u, 256u}) {
        auto child = take(after.section(id));
        CHECK(child && child->info().id_width == 1 && child->field_definition(1)->name == "r");
        auto resolved = take(child->resolve_reference(*take(child->field(1))));
        CHECK(resolved.field_definition(1)->name == "data" && take(resolved.field(1))->bytes.size() == 5);
    }
    CHECK(std::filesystem::remove(target));
}

void conditional_fields(const Path& path) {
    using enum DocumentErrorCode;
    const auto baseline = original();
    store(path, baseline);
    const Bytes value(5, B{7});
    const std::array changes{FieldMutation{1, value}};
    const auto commit = [&](std::span<const B> expected, ReadLimits limits = {}) {
        return commit_standard_fields_if_unchanged(path, expected, {{}, {}, changes},
                                                    WidthGrowthPolicy::reject, 1024, limits);
    };
#ifdef _WIN32
    CHECK(std::get<DocumentError>(commit(baseline)).code == unsupported_feature);
    CHECK(load(path) == baseline);
#else
    auto retained = take(FileSource::open(path));
    CHECK(std::get<DocumentError>(commit({})).code == conflict);
    CHECK(std::get<DocumentError>(commit(std::span{baseline}.first(41))).code == conflict);
    auto stale = baseline;
    stale.back() = B{1};
    CHECK(std::get<DocumentError>(commit(stale)).code == conflict);
    const std::array bad{FieldMutation{99, value}};
    CHECK(std::get<DocumentError>(commit_standard_fields_if_unchanged(
        path, baseline, {{}, {}, bad}, WidthGrowthPolicy::reject)).code == invalid_structure);
    for (auto cap : {&OperationLimits::max_work, &OperationLimits::max_input_bytes,
                     &OperationLimits::max_live_allocated_bytes, &OperationLimits::max_output_bytes,
                     &OperationLimits::max_temp_storage_bytes}) {
        OperationLimits budget;
        budget.*cap = baseline.size() - 1;
        ReadLimits limits;
        limits.context = std::make_shared<OperationContext>(budget);
        CHECK(std::get<DocumentError>(commit(baseline, limits)).code == resource_limit);
        const auto usage = limits.context->usage();
        CHECK(!usage.temp_storage_bytes && !usage.live_allocated_bytes);
        if (cap == &OperationLimits::max_work) CHECK(!usage.output_bytes);
    }
    CancellationToken token;
    token.cancel();
    ReadLimits limits;
    limits.context = std::make_shared<OperationContext>(OperationLimits{}, token);
    CHECK(std::get<DocumentError>(commit(baseline, limits)).code == cancelled);
    CHECK(load(path) == baseline);
    CHECK(take(commit(baseline)).total_bytes == baseline.size());
    auto expected = baseline;
    std::copy(value.begin(), value.end(), expected.begin() + 35);
    CHECK(std::get<DocumentError>(commit(baseline)).code == conflict);
    CHECK(load(path) == expected);
    Bytes old(baseline.size());
    CHECK(!retained.read_at(0, old) && old == baseline);
#endif
}

void success(const Path& path) {
    auto expected = original();
    store(path, expected);
    const Bytes value{B{1}, B{2}, B{3}, B{4}, B{5}};
    const std::array changes{FieldMutation{1, value}};
    OperationLimits budget;
    budget.max_output_bytes = expected.size();
    budget.max_temp_storage_bytes = expected.size();
    ReadLimits limits;
    limits.context = std::make_shared<OperationContext>(budget);
    auto plan = take(commit_standard_fields(path, {{}, {}, changes}, WidthGrowthPolicy::reject, 1024, limits));
    CHECK(plan.action == WidthPlanAction::unchanged && plan.total_bytes == expected.size());
    std::copy(value.begin(), value.end(), expected.begin() + 35);
    CHECK(load(path) == expected);
    const auto usage = limits.context->usage();
    CHECK(usage.output_bytes == expected.size() && usage.peak_temp_storage_bytes == expected.size());
    CHECK(!usage.temp_storage_bytes && !usage.live_allocated_bytes);

    const std::array declarations{FieldDefinition{3, "added", ValueType::bytes}};
    const std::array renames{FieldRename{1, "renamed"}};
    const Bytes large(256, B{42});
    const std::array mixed{FieldMutation{1, std::nullopt}, FieldMutation{3, large}};
    const StandardFieldEdit batch{declarations, renames, mixed};
    auto rejected = commit_standard_fields(path, batch, WidthGrowthPolicy::reject);
    CHECK(std::get<DocumentError>(rejected).code == DocumentErrorCode::invalid_width && load(path) == expected);
    auto grown = take(commit_standard_fields(path, batch, WidthGrowthPolicy::reencode));
    CHECK(grown.action == WidthPlanAction::reencode && grown.length_widened);
    CHECK(grown.total_bytes == std::filesystem::file_size(path));
    auto reader = take(DocumentReader::open_file(path));
    CHECK(!reader.validate_all() && reader.info().length_width == 2);
    CHECK(reader.field_definition(1)->name == "renamed" && !take(reader.field(1)));
    CHECK(take(reader.field(2))->bytes.empty() && take(reader.field(3))->bytes == large);
}

void rollback(const Path& path) {
    using enum DocumentErrorCode;
    constexpr auto strict = WidthGrowthPolicy::reject;
    const auto input = original();
    store(path, input);
    const auto unchanged = [&] {
        CHECK(load(path) == input);
        for (const auto& entry : std::filesystem::directory_iterator(path.parent_path())) {
            CHECK(entry.path().filename() == path.filename());
        }
    };
    const Bytes data{B{13}, B{14}, B{15}, B{16}, B{17}};
    const std::array updates{FieldMutation{1, data}};
    const StandardFieldEdit edit{{}, {}, updates};
    const auto failure = [&](OperationLimits budget, bool staged) {
        ReadLimits limits;
        limits.context = std::make_shared<OperationContext>(budget);
        const auto result = commit_standard_fields(path, edit, strict, 1024, limits);
        CHECK(std::get<DocumentError>(result).code == resource_limit);
        auto usage = limits.context->usage();
        if (budget.max_input_bytes < input.size()) CHECK(!usage.peak_allocated_bytes);
        CHECK(usage.peak_temp_storage_bytes == (staged ? input.size() : 0));
        CHECK(!usage.live_allocated_bytes && !usage.temp_storage_bytes && !usage.output_bytes);
        unchanged();
    };
    OperationLimits budget;
    budget.max_output_bytes = 41;
    failure(budget, false);
    budget = {};
    budget.max_temp_storage_bytes = 41;
    failure(budget, false);
    budget = {};
    budget.max_live_allocated_bytes = 41;
    failure(budget, false);
    budget = {};
    budget.max_input_bytes = 41;
    failure(budget, false);
    // File read and planning consume 84 bytes. The staged reopen needs 42 more.
    budget.max_input_bytes = 125;
    failure(budget, true);

    CancellationToken token;
    ReadLimits cancelled_limits;
    cancelled_limits.context = std::make_shared<OperationContext>(OperationLimits{}, token);
    token.cancel();
    CHECK(std::get<DocumentError>(commit_standard_fields(path, edit, strict, 1024, cancelled_limits)).code == cancelled);
    unchanged();
    CHECK(std::get<DocumentError>(commit_standard_fields(path, edit, strict, 41)).code == resource_limit);
    CHECK(std::get<DocumentError>(commit_standard_fields(path, edit, static_cast<WidthGrowthPolicy>(99))).code ==
          invalid_structure);
    const std::array duplicate{updates[0], updates[0]};
    CHECK(std::get<DocumentError>(commit_standard_fields(path, {{}, {}, duplicate}, strict)).code == invalid_structure);
    const std::array unknown{FieldMutation{99, data}};
    CHECK(std::get<DocumentError>(commit_standard_fields(path, {{}, {}, unknown}, strict)).code == invalid_structure);
    const std::array add{FieldDefinition{3, "text", ValueType::string}};
    const Bytes invalid{B{255}};
    const std::array bad{FieldMutation{3, invalid}};
    CHECK(std::get<DocumentError>(commit_standard_fields(path, {add, {}, bad}, strict)).code == invalid_utf8);
    unchanged();

    auto truncated = input;
    truncated.pop_back();
    store(path, truncated);
    CHECK(std::holds_alternative<DocumentError>(commit_standard_fields(path, edit, strict)));
    CHECK(load(path) == truncated);
    const auto other = take(encode_blob({}));
    store(path, other);
    CHECK(std::get<DocumentError>(commit_standard_fields(path, edit, strict)).code == unsupported_feature);
    CHECK(load(path) == other);
}

void growth(const Path& path) {
    using enum ValueGrowthPolicy;
    using enum WidthGrowthPolicy;
    using enum DocumentErrorCode;
    auto expected = original();
    store(path, expected);
    const Bytes short_data{B{42}}, tail(4, B{11}), empty;
    const std::array mixed{FieldMutation{2, tail}, FieldMutation{1, short_data}};
    const auto fail = [&](DocumentErrorCode code, std::span<const FieldMutation> changes,
                          ValueGrowthPolicy values = value_grow, WidthGrowthPolicy widths = reject,
                          ReadLimits limits = {}) {
        const auto result = replace_standard_fields(path, changes, values, widths, 1024, limits);
        const auto error = std::get<DocumentError>(result);
        CHECK(error.code == code && load(path) == expected);
        for (const auto& entry : std::filesystem::directory_iterator(path.parent_path())) {
            CHECK(entry.path().filename() == path.filename());
        }
        return error;
    };
    const auto check_fields = [&](const Bytes& first, const Bytes& second) {
        auto reader = take(DocumentReader::open_file(path));
        CHECK(!reader.validate_all() && reader.version().minor == 1);
        CHECK(take(reader.field(1))->bytes == first && take(reader.field(2))->bytes == second);
    };
    auto error = fail(constraint_violation, mixed, strict, reencode);
    CHECK(error.field_id == 2 && error.offset == 40);
    fail(invalid_structure, {});
    fail(invalid_structure, mixed, static_cast<ValueGrowthPolicy>(99));
    fail(invalid_structure, mixed, strict, static_cast<WidthGrowthPolicy>(99));
    fail(invalid_structure, std::array{mixed[0], mixed[0]});
    fail(invalid_structure, std::array{FieldMutation{2, std::nullopt}});
    fail(invalid_structure, std::array{FieldMutation{3, empty}});
    OperationLimits budget;
    budget.max_temp_storage_bytes = 41;
    ReadLimits limits;
    limits.context = std::make_shared<OperationContext>(budget);
    fail(resource_limit, mixed, value_grow, reject, limits);
    CHECK(!limits.context->usage().peak_temp_storage_bytes);
    CancellationToken token;
    limits.context = std::make_shared<OperationContext>(OperationLimits{}, token);
    token.cancel();
    fail(cancelled, mixed, value_grow, reject, limits);

    auto plan = take(replace_standard_fields(path, mixed, value_grow, reject));
    CHECK(plan.action == WidthPlanAction::unchanged && plan.total_bytes == 42);
    expected.resize(34);
    expected.insert(expected.end(), {B{1}, B{42}, B{2}, B{4}, B{11}, B{11}, B{11}, B{11}});
    CHECK(load(path) == expected);
    check_fields(short_data, tail);
    const std::array shrink{FieldMutation{1, short_data}, FieldMutation{2, empty}};
    take(replace_standard_fields(path, shrink, strict, reject));
    expected.resize(38);
    expected.back() = B{0};
    CHECK(load(path) == expected);
    check_fields(short_data, empty);

    const Bytes fit(255, B{17}), wide(256, B{18});
    const std::array grow{FieldMutation{1, fit}}, widen{FieldMutation{1, wide}};
    error = fail(constraint_violation, std::array{mixed[0], grow[0]}, strict);
    CHECK(error.field_id == 1 && error.offset == 33);
    plan = take(replace_standard_fields(path, grow, value_grow, reject));
    CHECK(plan.planned_widths.length == 1 && plan.total_bytes == 292);
    expected = load(path);
    check_fields(fit, empty);
    fail(invalid_width, widen);
    fail(constraint_violation, widen, strict, reencode);
    plan = take(replace_standard_fields(path, widen, value_grow, reencode));
    CHECK(plan.length_widened && plan.total_bytes == std::filesystem::file_size(path));
    check_fields(wide, empty);

    // Registered ID 2 is absent, even for a zero-length replacement.
    expected = original();
    expected.resize(40);
    expected[32] = B{1};
    store(path, expected);
    fail(invalid_structure, shrink);
    const std::array fields{StandardField{1, "text", ValueType::string, short_data},
                            StandardField{2, "int", ValueType::integer, short_data}};
    expected = take(encode_standard_fields_v1_1(fields, {}));
    store(path, expected);
    fail(unsupported_feature, mixed);
    const Bytes bad{B{0xff}}, text{B{0xc3}, B{0xa9}};
    fail(invalid_utf8, std::array{FieldMutation{1, bad}});
    const std::array update{FieldMutation{1, text}};
    fail(constraint_violation, update, strict);
    take(replace_standard_fields(path, update, value_grow, reject));
    check_fields(text, short_data);
}

void envelopes(const Path& path) {
    const Bytes old{B{7}};
    const std::array fields{StandardField{1, "data", ValueType::bytes, old}};
    const std::array features{FeatureEnvelope{513, false, {B{0xaa}, B{0xbb}}}};
    store(path, take(encode_standard_fields_v1_1(fields, features)));
    const Bytes fit(255, B{9});
    const std::array updates{FieldMutation{1, fit}};
    auto plan = take(commit_standard_fields(path, {{}, {}, updates}, WidthGrowthPolicy::reject));
    CHECK(plan.planned_widths.length == 1);
    const auto saved = load(path);
    auto reader = take(DocumentReader::open_memory(saved));
    CHECK(reader.version().minor == 1 && reader.features().size() == 1);
    CHECK(reader.features()[0].id == 513 && reader.features()[0].payload == features[0].payload);
    CHECK(take(reader.field(1))->bytes == fit);
    const Bytes grow(256, B{10});
    const std::array risky{FieldMutation{1, grow}};
    const auto result = commit_standard_fields(path, {{}, {}, risky}, WidthGrowthPolicy::reencode);
    CHECK(std::get<DocumentError>(result).code == DocumentErrorCode::unsupported_feature);
    CHECK(load(path) == saved);
}
}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const Path dir = argv[1];
    CHECK(std::filesystem::create_directory(dir));
    const auto path = dir / "data.ddm";
    CHECK(std::get<DocumentError>(commit_standard_fields(path, {}, WidthGrowthPolicy::reject)).code ==
          DocumentErrorCode::io_error);
    conditional_fields(path);
    success(path);
    rollback(path);
    envelopes(path);
    growth(path);
    segments(path);
    CHECK(std::filesystem::remove(path));
    CHECK(std::filesystem::remove(dir));
}
