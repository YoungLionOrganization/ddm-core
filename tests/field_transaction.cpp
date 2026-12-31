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
}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const Path dir = argv[1];
    CHECK(std::filesystem::create_directory(dir));
    const auto path = dir / "data.ddm";
    success(path);
    CHECK(std::filesystem::remove(path));
    CHECK(std::filesystem::remove(dir));
}
