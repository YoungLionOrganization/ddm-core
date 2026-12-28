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

void write_file(const fs::path& path, const Bytes& bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    file.close();
    check(file.good(), "write test input");
}

void independent_catalog(const fs::path& dir) {
    // ddm-conformance/fixtures/schema-catalog.md. The only source changes
    // are revision 3, one record and its UINT payload. Revision 4 uses the
    // exact descriptor that terminates the independent container.
    const auto catalog = literal({
        68,68,77,0,1,1,20,0,1,1,1,1,1,0,17,0,
        0,2,1,1,1,28,112,2,2,1,140,25,68,68,77,0,
        1,1,1,0,1,1,1,1,1,0,71,0,4,1,3,6,
        115,99,104,101,109,97,2,3,15,115,99,104,101,109,97,95,
        114,101,118,105,115,105,111,110,3,3,6,108,97,121,111,117,
        116,4,3,15,108,97,121,111,117,116,95,114,101,118,105,115,
        105,111,110,4,1,8,23,0,0,0,0,0,0,0,2,8,
        4,0,0,0,0,0,0,0,3,8,8,0,0,0,0,0,
        0,0,4,8,1,0,0,0,0,0,0,0,68,68,77,0,
        1,1,2,0,1,1,1,1,1,1,17,0,0,5,0,23,
        4,1,1,3,1,
    });
    const auto entry = dir / "schema-23-4-8-1.ddm";
    write_file(entry, catalog);
    Bytes output(catalog.begin()+140, catalog.end());
    output[18] = std::byte{1};
    output.push_back(std::byte{42});
    auto input = output;
    input[20] = std::byte{3};
    const auto src = dir / "v3";
    const auto dst = dir / "v4";
    write_file(src, input);
    const auto result = migrate_schema_file(src, dir, {{23,4},8,1}, dst);
    check(std::holds_alternative<SchemaMigrationReport>(result) && read_file(dst) == output &&
          read_file(entry) == catalog && read_file(src) == input, "independent catalog transaction");
    fs::copy_file(entry, dir / "schema-23-4-8-2.ddm");
    const auto mismatch = preview_schema_file(src, dir, {{23,4},8,2});
    check(std::get<DocumentError>(mismatch).code == Code::integrity_failure, "catalog key mismatch");
}

void failures(const fs::path& dir) {
    const auto src = dir / "old.ddm";
    const auto dst = dir / "retry.ddm";
    const auto entry = dir / "schema-7-2-8-1.ddm";
    const auto catalog = read_file(entry);
    const auto unchanged = [&] {
        check(!fs::exists(dst) && read_file(entry) == catalog && read_file(src) == original,
              "preserve inputs after failure");
        for (const auto& file : fs::directory_iterator(dir)) {
            check(!file.path().filename().string().starts_with(".ddm-"), "no orphan stage");
        }
    };
    const auto fail = [&](SchemaMigrationOptions options, Code code, SchemaCatalogKey choice = key) {
        const auto result = migrate_schema_file(src, dir, choice, dst, options);
        const auto* error = std::get_if<DocumentError>(&result);
        check(error && error->code == code, "migration error code");
        if (const auto& ctx = options.limits.context) {
            check(!ctx->usage().live_allocated_bytes && !ctx->usage().temp_storage_bytes,
                  "release transaction leases");
        }
        unchanged();
        return *error;
    };
    fail({}, Code::constraint_violation, {{7,2},8,2});
    fail({}, Code::invalid_structure, {{7,2},0,1});
    fail({.max_bytes = 1}, Code::resource_limit);
    fail({.max_catalog_bytes = 10}, Code::resource_limit);
    const auto denied = OperationContext::create({.max_temp_storage_bytes = 43});
    fail({.limits = {.context = denied}}, Code::resource_limit);
    const auto output = OperationContext::create({.max_output_bytes = 44});
    fail({.limits = {.context = output}}, Code::resource_limit);
    check(output->usage().peak_temp_storage_bytes == 44, "deny publication after staging");
    const auto stopped = OperationContext::create();
    stopped->cancel();
    fail({.limits = {.context = stopped}}, Code::cancelled);
    const auto during = OperationContext::create();
    SchemaMigrationOptions interrupted;
    interrupted.limits.context = during;
    interrupted.limits.trace_read = [&](auto, auto) {
        if (during->usage().temp_storage_bytes) during->cancel();
    };
    fail(interrupted, Code::cancelled);
    check(during->usage().peak_temp_storage_bytes == 44, "cancel during staged validation");
    const std::array constraints{SchemaFieldConstraint{6, false, false}};
    const auto violation = fail({.constraints = constraints}, Code::constraint_violation);
    check(violation.path.logical_index == 1 && violation.field_id == 6 &&
          violation.path.schema && violation.path.schema->revision == 2, "target row diagnostic");
    const std::array relations{SchemaFieldRelation{4, SchemaRelation::requires_present, 9}};
    const auto relation = fail({.relations = relations}, Code::constraint_violation);
    check(relation.path.logical_index == 1 && relation.field_id == 9, "target relation diagnostic");

    auto target = descriptor();
    target.resize(26);
    target[21] = std::byte{1};
    check(!publish_schema_layout(dir, {{7,2},10,1}, target), "removal layout");
    check(fail({}, Code::constraint_violation, {{7,2},10,1}).field_id == 4, "removed ID");
    target = descriptor();
    target[33] = std::byte{0};
    check(!publish_schema_layout(dir, {{7,2},11,1}, target), "required addition");
    check(fail({}, Code::constraint_violation, {{7,2},11,1}).field_id == 9, "required field absent");
    target = descriptor();
    target[20] = std::byte{1};
    check(!publish_schema_layout(dir, {{7,1},8,1}, target), "same revision");
    fail({}, Code::unsupported_feature, {{7,1},8,1});
    check(std::holds_alternative<SchemaMigrationReport>(preview_schema_file(src, dir, key)), "valid preview");
    auto short_input = original;
    short_input.pop_back();
    write_file(src, short_input);
    const auto truncated = migrate_schema_file(src, dir, key, dst);
    check(std::get<DocumentError>(truncated).code == Code::truncated_input && !fs::exists(dst) &&
          read_file(src) == short_input, "source changed after preview");
    write_file(src, original);
    write_file(entry, literal({0,1,2}));
    const auto damaged = migrate_schema_file(src, dir, key, dst);
    check(std::get<DocumentError>(damaged).code == Code::truncated_input && !fs::exists(dst),
          "damaged catalog after preview");
    write_file(entry, catalog);
    unchanged();
    const auto retry = migrate_schema_file(src, dir, key, dst, {.durable = true});
#ifdef _WIN32
    check(std::get<DocumentError>(retry).code == Code::unsupported_feature && !fs::exists(dst),
          "Windows durable publication unsupported");
    check(std::holds_alternative<SchemaMigrationReport>(migrate_schema_file(src, dir, key, dst)), "retry");
#else
    if (auto* error = std::get_if<DocumentError>(&retry)) {
        check(error->code == Code::durability_uncertain, "only post-visibility uncertainty allowed");
    }
#endif
    check(read_file(dst) == expected, "retry verified");
}
} // namespace

int main(int argc, char** argv) {
    baseline();
    comparison();
    check(argc == 2, "scratch path");
    const fs::path dir(argv[1]);
    check(fs::create_directory(dir), "fresh test directory");
    transaction(dir);
    independent_catalog(dir);
    failures(dir);
    fs::remove_all(dir);
}
