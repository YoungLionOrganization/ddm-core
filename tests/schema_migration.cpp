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
} // namespace

int main() {
    baseline();
    comparison();
}
