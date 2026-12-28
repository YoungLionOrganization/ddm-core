// SPDX-License-Identifier: LGPL-3.0-only
// DDM-05, 2026-12-28. Literal oracles from ddm-conformance 8821845,
// complete-layouts.md (optional/nullable) and schema-revisions.md.
#include "ddm/schema.hpp"
#include "ddm/storage.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace {
using namespace ddm;
namespace fs = std::filesystem;
using Bytes = std::vector<std::byte>;
using Code = DocumentErrorCode;
using Type = ValueType;

void check(bool condition, const char* name) {
    if (!condition) {
        std::fprintf(stderr, "migration check failed: %s\n", name);
        std::exit(EXIT_FAILURE);
    }
}

Bytes literal(std::initializer_list<unsigned char> values) {
    Bytes out;
    for (const auto n : values) out.push_back(static_cast<std::byte>(n));
    return out;
}

const Bytes original = literal({
    0x44,0x44,0x4d,0,1,0,2,0,1,1,1,1,1,1,17,0,0,
    6,2,7,1,2,4,3,2,1,6,5,0,2,3,2,2,0,4,3,1,0,0});
const Bytes expected = literal({
    0x44,0x44,0x4d,0,1,1,2,0,1,1,1,1,1,1,17,0,0,
    7,2,7,2,3,6,5,0,2,4,3,3,1,9,1,1,1,3,1,1,0,5,3,2,0,0,0});

Bytes descriptor() {
    Bytes result(expected.begin(), expected.begin()+34);
    result[18] = std::byte{0};
    return result;
}

void baseline() {
    const auto source = std::get<DocumentReader>(DocumentReader::open_memory(original));
    const std::array fields{
        SchemaFieldInput{6, Type::string, 0, false, true},
        SchemaFieldInput{4, Type::unsigned_integer, 3, true},
        SchemaFieldInput{9, Type::boolean, 1, true}};
    auto out = migrate_schema_records(source, {7,2}, fields, SchemaLayout::presence, {1,1,1,1,1});
    check(std::get<Bytes>(out) == expected, "independent revision 2 bytes");
    const auto bytes = descriptor();
    const auto target = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    check(target.info().entry_count == 0 && !target.validate_all(), "literal zero-row descriptor");
}
void comparison() {
    const auto source = std::get<DocumentReader>(DocumentReader::open_memory(original));
    const auto bytes = descriptor();
    const auto target = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    auto ctx = OperationContext::create();
    {
        auto plan = std::get<SchemaMigrationPlan>(compare_schema_layouts(source, target, 4096, ctx));
        check(plan.rows == 2 && plan.source_mode == 6 && plan.target_mode == 7 &&
              plan.fields.size() == 3 && plan.fields[0].id == 4 &&
              plan.fields[0].source->position == 0 && plan.fields[0].target->position == 1 &&
              plan.fields[0].source->width == 2 && plan.fields[0].target->width == 3 &&
              plan.fields[1].target->nullable && !plan.fields[2].source &&
              plan.fields[2].target->optional && ctx->usage().live_allocated_bytes > 0, "owned ID plan");
    }
    check(!ctx->usage().live_allocated_bytes, "release comparison");
    check(std::get<DocumentError>(compare_schema_layouts(source, target, 1)).code == Code::resource_limit,
          "bound field plan");
    check(std::get<DocumentError>(compare_schema_layouts(source, source)).code == Code::invalid_structure,
          "reject populated target");
    auto removed = bytes;
    removed.resize(26);
    removed[21] = std::byte{1};
    auto reduced = std::get<DocumentReader>(DocumentReader::open_memory(removed));
    auto loss = std::get<SchemaMigrationPlan>(compare_schema_layouts(source, reduced));
    check(loss.fields[0].source && !loss.fields[0].target, "explain removed field");
    ctx->cancel();
    check(std::get<DocumentError>(compare_schema_layouts(source, target, 4096, ctx)).code == Code::cancelled,
          "cancel comparison");
}
constexpr SchemaCatalogKey key{{7,2}, 8, 1};

Bytes read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    check(in.good(), "read published file");
    const std::string data{std::istreambuf_iterator<char>(in), {}};
    const auto bytes = std::as_bytes(std::span{data});
    return {bytes.begin(), bytes.end()};
}

void transaction(const fs::path& dir) {
    const auto src = dir / "old.ddm";
    const auto dst = dir / "new.ddm";
    check(!publish_snapshot(src, original), "stage literal source");
    check(!publish_schema_layout(dir, key, descriptor()), "publish catalog layout");
    const auto entry = dir / "schema-7-2-8-1.ddm";
    const auto saved = read_file(entry);
    SchemaMigrationOptions options;
    const auto context = options.limits.context = OperationContext::create();
    const auto preview = std::get<SchemaMigrationReport>(preview_schema_file(src, dir, key, options));
    check(preview.source_bytes == 39 && preview.target_bytes == 44 && preview.rows == 2 &&
          preview.retained_fields == 2 && preview.added_fields == 1 && preview.missing_cells == 3 &&
          preview.explicit_nulls == 1 && preview.missing_with_default == 0 &&
          !fs::exists(dst) && !context->usage().peak_temp_storage_bytes, "exact dry run");
    const auto applied = std::get<SchemaMigrationReport>(migrate_schema_file(src, dir, key, dst, options));
    check(applied.target_bytes == preview.target_bytes && read_file(dst) == expected &&
          !context->usage().temp_storage_bytes && !context->usage().live_allocated_bytes, "fresh output");
    for (const auto& target : {src, dst}) {
        const auto duplicate = migrate_schema_file(src, dir, key, target, options);
        check(std::get<DocumentError>(duplicate).code == Code::destination_exists, "no overwrite");
    }
    check(read_file(entry) == saved && read_file(src) == original && read_file(dst) == expected,
          "source, output and catalog remain intact");
}
} // namespace

int main(int argc, char** argv) {
    baseline();
    comparison();
    check(argc == 2, "scratch path");
    const fs::path dir(argv[1]);
    check(fs::create_directory(dir), "fresh test directory");
    transaction(dir);
    fs::remove_all(dir);
}
