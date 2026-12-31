// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/storage.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <iostream>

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
    success(path);
    rollback(path);
    envelopes(path);
    CHECK(std::filesystem::remove(path));
    CHECK(std::filesystem::remove(dir));
}
