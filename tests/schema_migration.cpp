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

// 5.2.4.3. The logical key survives relocation, the old extent does not.
void relocation(const Bytes& input, const Bytes& multiple) {
    using enum SchemaOverflowPolicy;
    const auto ref = std::get<SchemaValueRef>(resolve_schema_value(input, 0, 1));
    check(ref.schema.id == 1 && ref.schema.revision == 1 && ref.overflow &&
          ref.offset == 32 && ref.length == 3, "validated ABC reference");
    const auto xy = literal({88,89}), abc = literal({65,66,67});
    const RecordValueInput small{Type::string, xy}, large{Type::string, abc};
    auto compact = std::get<Bytes>(replace_schema_value(input, ref, small, relocate));
    auto wanted = input;
    wanted.resize(26);
    const auto slot = literal({5,0,2,0,88,89});
    wanted.insert(wanted.end(), slot.begin(), slot.end());
    check(compact == wanted, "independent SCH-CAPACITY-COMPACT");
    const auto local = std::get<SchemaValueRef>(resolve_schema_value(compact, 0, 1));
    check(!local.overflow && local.offset == 30 && local.length == 2 &&
          std::get<Bytes>(replace_schema_value(compact, local, large, overflow_ref)) == input,
          "exact spill at capacity plus one");
    const auto denied = [&](SchemaValueRef stale, Code code) {
        check(std::get<DocumentError>(replace_schema_value(input, stale, small, relocate)).code == code,
              "reject forged reference");
    };
    auto stale = ref;
    stale.schema.revision++;
    denied(stale, Code::conflict);
    stale = ref;
    stale.offset = UINT64_MAX;
    denied(stale, Code::conflict);
    stale = ref;
    stale.length = UINT64_MAX;
    denied(stale, Code::conflict);
    stale = ref;
    stale.overflow = false;
    denied(stale, Code::conflict);
    check(std::get<DocumentError>(replace_schema_value(input, ref, small, overflow_ref)).code ==
          Code::constraint_violation &&
          std::get<DocumentError>(replace_schema_value(compact, local, large, relocate)).code ==
          Code::constraint_violation, "explicit policy preconditions");
    check(std::holds_alternative<DocumentError>(replace_schema_value(input, ref, small,
          static_cast<SchemaOverflowPolicy>(99))) &&
          std::holds_alternative<DocumentError>(replace_schema_value(input, ref, {Type::bytes, xy}, relocate)),
          "policy and type");
    auto forbidden = compact;
    forbidden[25] = std::byte{0};
    check(std::holds_alternative<DocumentError>(replace_schema_value(forbidden, local, large, overflow_ref)),
          "descriptor disallows overflow");
    for (auto index : {25u,27u,28u,29u,30u}) {
        auto bad = input;
        bad[index] ^= std::byte{1};
        check(std::holds_alternative<DocumentError>(resolve_schema_value(bad, 0, 1)) &&
              std::holds_alternative<DocumentError>(replace_schema_value(bad, ref, small, relocate)),
              "malformed source");
    }
    check(std::holds_alternative<DocumentError>(resolve_schema_value(original, 0, 4)) &&
          std::holds_alternative<DocumentError>(resolve_schema_value(input, 1, 1)) &&
          std::holds_alternative<DocumentError>(resolve_schema_value(input, 0, 8)), "bad target");
    const auto first = std::get<SchemaValueRef>(resolve_schema_value(multiple, 0, 1));
    const auto second = std::get<SchemaValueRef>(resolve_schema_value(multiple, 0, 2));
    auto moved = std::get<Bytes>(replace_schema_value(multiple, first, small, relocate));
    check(std::get<DocumentError>(replace_schema_value(moved, second, {Type::bytes, xy}, relocate)).code ==
          Code::conflict, "stale sibling offset");
    const auto fresh = std::get<SchemaValueRef>(resolve_schema_value(moved, second.row, second.field_id));
    check(fresh.offset + 3 == second.offset && fresh.length == second.length &&
          moved[fresh.offset] == std::byte{0} && moved[fresh.offset+1] == std::byte{255}, "moved bytes");
    auto resized = std::get<Bytes>(replace_schema_value(moved, fresh, {Type::bytes, abc}, relocate));
    check(std::get<SchemaValueRef>(resolve_schema_value(resized, 0, 2)).length == 3, "resize tail");

    const std::array fields{SchemaFieldInput{1, Type::string, 2, true, true, small, true}};
    using Cell = std::optional<RecordValueInput>;
    const std::array<Cell, 1> absent{}, nulls{RecordValueInput{Type::null, {}}},
        present{RecordValueInput{Type::string, {}}};
    const std::array rows{RecordInput{absent}, RecordInput{nulls}, RecordInput{present}};
    auto hybrid = std::get<Bytes>(encode_schema_records({1,1}, fields, rows,
        SchemaLayout::hybrid_capacity, {1,1,1,1,1}));
    check(std::holds_alternative<DocumentError>(resolve_schema_value(hybrid, 0, 1)) &&
          std::holds_alternative<DocumentError>(resolve_schema_value(hybrid, 1, 1)), "missing and null");
    auto empty = std::get<SchemaValueRef>(resolve_schema_value(hybrid, 2, 1));
    auto spilled = std::get<Bytes>(replace_schema_value(hybrid, empty, large, overflow_ref));
    check(!empty.length && !empty.overflow && std::get<SchemaValueRef>(resolve_schema_value(spilled, 2, 1)).overflow &&
          std::equal(hybrid.begin(), hybrid.end()-8, spilled.begin()), "mode 12 empty and prior rows");

    ReadLimits limits;
    limits.context = OperationContext::create();
    limits.context->cancel();
    check(std::get<DocumentError>(replace_schema_value(input, ref, small, relocate, 1024, limits)).code ==
          Code::cancelled, "cancel relocation");
    for (auto mode : {0,1,2,3,4}) {
        limits = {};
        if (mode == 0) limits.max_file_bytes = 34;
        if (mode == 1) limits.max_value_bytes = 2;
        if (mode == 2) limits.context = OperationContext::create({.max_work = 0});
        if (mode == 3) limits.context = OperationContext::create({.max_live_allocated_bytes = 1});
        check(std::get<DocumentError>(replace_schema_value(compact, local, large, overflow_ref,
              mode == 4 ? 34 : 1024, limits)).code == Code::resource_limit, "bounded spill");
    }
}

// 5.2.4.2. Independent mode 9 input from fixtures/schema-capacity.md.
void capacity_growth(const fs::path& dir) {
    const auto input = literal({0x44,0x44,0x4d,0,1,1,2,0,1,1,1,1,1,1,17,0,0,
                                9,1,1,1,1,1,5,2,1,8,1,3,0,0,0,65,66,67});
    const auto source = std::get<DocumentReader>(DocumentReader::open_memory(input));
    auto target = input;
    target[24] = std::byte{3};
    target[26] = std::byte{6};
    target[27] = std::byte{0};
    target.erase(target.begin()+30, target.begin()+32);
    check(std::get<Bytes>(grow_schema_block(source, 1, 3)) == target, "inline ABC without tail");
    check(std::get<Bytes>(fit_schema_block(source, 1, 20)) == target, "7.1.8.1 infer exact inline capacity");
    // Two overflowing slots. Moving ABC inline must rebase the second
    // tail from offset three to zero without changing the BYTES field.
    auto multiple = input;
    multiple.resize(26);
    multiple[21] = std::byte{2};
    const auto suffix = literal({2,6,1,1, 14, 1,3,0,0,0, 1,2,3,0, 65,66,67,0,255});
    multiple.insert(multiple.end(), suffix.begin(), suffix.end());
    relocation(input, multiple);
    auto multi_reader = std::get<DocumentReader>(DocumentReader::open_memory(multiple));
    auto rebased = std::get<Bytes>(grow_schema_block(multi_reader, 1, 3));
    auto wanted = multiple;
    wanted.resize(30);
    wanted[24] = std::byte{3};
    const auto frames = literal({12, 0,3,0,65,66,67, 1,2,0,0, 0,255});
    wanted.insert(wanted.end(), frames.begin(), frames.end());
    check(rebased == wanted, "unaffected capacity and rebased sibling tail");
    check(std::get<Bytes>(fit_schema_block(multi_reader, 1, 3)) == wanted,
          "fit only selected field and rebase sibling tail");
    // Row one needs 200 inline bytes. The second row would then need
    // 203 + 4 + 50 bytes, beyond the one-byte record length.
    auto overflow = multiple;
    overflow.resize(30);
    overflow[18] = std::byte{2};
    const auto first = literal({209,1,200,0,0,0,0,1,0,42});
    overflow.insert(overflow.end(), first.begin(), first.end());
    overflow.insert(overflow.end(), 200, std::byte{65});
    const auto last_frame = literal({59,0,1,0,65,0,1,50,0,0});
    overflow.insert(overflow.end(), last_frame.begin(), last_frame.end());
    overflow.insert(overflow.end(), 50, std::byte{42});
    auto narrow = std::get<DocumentReader>(DocumentReader::open_memory(overflow));
    check(!narrow.validate_all() && std::holds_alternative<DocumentError>(fit_schema_block(narrow, 1, 200)),
          "no implicit length widening");
    auto fit_second = std::get<Bytes>(fit_schema_block(multi_reader, 2, 2));
    auto second = std::get<DocumentReader>(DocumentReader::open_memory(fit_second));
    check(!second.validate_all() && second.schema_layout()->fields[0].width == 2 &&
          second.schema_layout()->fields[1].width == 2 &&
          std::get<std::optional<FieldValue>>(second.record_field(0,2))->bytes == literal({0,255}),
          "fit second field with embedded zero");
    auto varied = input;
    varied[18] = std::byte{2};
    const auto longer = literal({10,1,5,0,0,0,65,66,67,68,69});
    varied.insert(varied.end(), longer.begin(), longer.end());
    auto rows = std::get<DocumentReader>(DocumentReader::open_memory(varied));
    auto grown = std::get<Bytes>(fit_schema_block(rows, 1, 5));
    auto exact = std::get<DocumentReader>(DocumentReader::open_memory(grown));
    check(!exact.validate_all() && exact.schema_layout()->fields[0].width == 5 &&
          grown == std::get<Bytes>(grow_schema_block(rows, 1, 5)) &&
          std::get<DocumentError>(fit_schema_block(rows, 1, 4)).code == Code::constraint_violation &&
          std::get<DocumentError>(fit_schema_block(exact, 1, 6)).code == Code::constraint_violation,
          "later maximum, short ceiling and no growth");
    auto empty = input;
    empty.resize(26);
    empty[18] = std::byte{0};
    auto none = std::get<DocumentReader>(DocumentReader::open_memory(empty));
    check(std::get<DocumentError>(fit_schema_block(none, 1, 3)).code == Code::constraint_violation &&
          std::get<DocumentError>(fit_schema_block(source, 99, 3)).field_id == 99 &&
          std::get<DocumentError>(fit_schema_block(source, 1, 3, 1)).code == Code::resource_limit,
          "empty block, unknown field and rewrite bound");
    auto tight = OperationContext::create({.max_live_allocated_bytes=1});
    check(std::get<DocumentError>(fit_schema_block(source, 1, 3, 4096, tight)).code == Code::resource_limit &&
          !tight->usage().live_allocated_bytes, "automatic fit allocation limit");
    ReadLimits limits;
    limits.context = OperationContext::create();
    auto attached = std::get<DocumentReader>(DocumentReader::open_memory(input, limits));
    limits.context->cancel();
    check(std::get<DocumentError>(fit_schema_block(attached, 1, 3)).code == Code::cancelled,
          "inherit source cancellation");
    auto limited = OperationContext::create({.max_live_allocated_bytes = 1});
    check(std::get<DocumentError>(grow_schema_block(multi_reader, 1, 3, 4096, limited)).code ==
          Code::resource_limit && !limited->usage().live_allocated_bytes, "descriptor allocation bound");
    auto pair = input;
    pair[18] = std::byte{2};
    pair.insert(pair.end(), input.begin()+26, input.end());
    auto two = std::get<DocumentReader>(DocumentReader::open_memory(pair));
    auto result = std::get<Bytes>(grow_schema_block(two, 1, 4));
    auto updated = std::get<DocumentReader>(DocumentReader::open_memory(result));
    check(!updated.validate_all() && updated.info().entry_count == 2 &&
          updated.schema_layout()->fields[0].width == 4, "two rows widened");
    for (unsigned row = 0; row < 2; ++row) {
        check(std::get<std::optional<FieldValue>>(updated.record_field(row, 1))->bytes ==
              literal({65,66,67}), "row preserved");
    }
    check(std::get<DocumentError>(grow_schema_block(source, 1, 2)).code == Code::constraint_violation &&
          std::get<DocumentError>(grow_schema_block(source, 1, 1)).code == Code::constraint_violation &&
          std::get<DocumentError>(grow_schema_block(source, 9, 4)).field_id == 9, "invalid growth");
    check(std::get<DocumentError>(grow_schema_block(source, 1, 3, 10)).code == Code::resource_limit &&
          std::holds_alternative<DocumentError>(grow_schema_block(source, 1, 256)), "bounds");
    auto stopped = OperationContext::create();
    stopped->cancel();
    check(std::get<DocumentError>(grow_schema_block(source, 1, 3, 4096, stopped)).code ==
          Code::cancelled, "cancel growth");
    auto other = std::get<DocumentReader>(DocumentReader::open_memory(original));
    check(std::get<DocumentError>(grow_schema_block(other, 4, 4)).code == Code::unsupported_feature,
          "reject presence mode");
    check(std::get<DocumentError>(fit_schema_block(other, 4, 4)).code == Code::unsupported_feature,
          "automatic fit requires mode 9");
    auto bad = input;
    bad[29] = std::byte{1};
    auto broken = DocumentReader::open_memory(bad);
    if (auto* reader = std::get_if<DocumentReader>(&broken)) {
        check(std::holds_alternative<DocumentError>(grow_schema_block(*reader, 1, 3)), "bad tail");
        check(std::holds_alternative<DocumentError>(fit_schema_block(*reader, 1, 3)), "fit rejects bad tail");
    }
    const std::array fields{SchemaFieldInput{1, Type::string, 3, false, false, {}, true}};
    check(std::holds_alternative<DocumentError>(migrate_schema_records(
        source, {1,1}, fields, SchemaLayout::capacity, {1,1,1,1,1})), "logical revision guard");

    auto layout = input;
    layout.resize(26);
    layout[18] = std::byte{0};
    const SchemaCatalogKey key{{1,1}, 58, 1};
    check(std::holds_alternative<DocumentError>(grow_schema_layout(dir, key, 1, 3)), "missing key");
    check(!publish_schema_layout(dir, key, layout), "seed capacity catalog");
    const auto next = std::get<SchemaCatalogKey>(grow_schema_layout(dir, key, 1, 3));
    check(next.logical.id == 1 && next.logical.revision == 1 && next.layout_id == 58 &&
          next.layout_revision == 2, "physical revision only");
    check(std::get<DocumentError>(grow_schema_layout(dir, key, 1, 4)).code ==
          Code::destination_exists, "refuse collision");
    auto last = key;
    last.layout_revision = UINT64_MAX;
    check(std::get<DocumentError>(grow_schema_layout(dir, last, 1, 3)).code ==
          Code::constraint_violation, "revision exhausted");
    for (auto k : {key, next}) {
        auto entry = std::get<std::optional<DocumentReader>>(open_schema_layout(dir, k));
        check(entry && !entry->validate_all() && entry->info().entry_count == 0 &&
              entry->schema_layout()->fields[0].width == k.layout_revision + 1 &&
              entry->schema_layout()->fields[0].flags == 1, "both generations readable");
    }
    check(!source.validate_all() && source.schema_layout()->fields[0].width == 2 &&
          std::get<std::optional<FieldValue>>(source.record_field(0,1))->bytes ==
          literal({65,66,67}), "old block readable");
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

// 7.1.8.1. Keep the original mode 9 block open throughout publication.
void fit_files(const fs::path& dir) {
    const auto input = literal({68,68,77,0,1,1,2,0,1,1,1,1,1,1,17,0,0,
                                9,1,1,1,1,1,5,2,1,8,1,3,0,0,0,65,66,67});
    const auto expected_bytes = literal({68,68,77,0,1,1,2,0,1,1,1,1,1,1,17,0,0,
                                         9,1,1,1,1,1,5,3,1,6,0,3,0,65,66,67});
    const auto src = dir/"fit-source", dst = dir/"fit-output", sibling = dir/"fit-neighbor";
    write_file(src, input);
    write_file(sibling, original);
    const auto prior = std::get<DocumentReader>(DocumentReader::open_file(src));
    auto failure = fit_schema_block_file(src, dst, 1, 2);
    check(failure && failure->code == Code::constraint_violation &&
          !fs::exists(dst), "short ceiling cannot publish");
    ReadLimits limits;
    limits.context = OperationContext::create();
    limits.context->cancel();
    failure = fit_schema_block_file(src, dst, 1, 3, 4096, limits);
    check(failure && failure->code == Code::cancelled &&
          !fs::exists(dst), "cancel before publication");
    limits.context = OperationContext::create({.max_output_bytes=expected_bytes.size()-1});
    failure = fit_schema_block_file(src, dst, 1, 3, 4096, limits);
    check(failure && failure->code == Code::resource_limit &&
          !limits.context->usage().live_allocated_bytes && !fs::exists(dst), "short output budget");
    for (auto pos : {25u,29u,30u}) {
        auto bad = input;
        bad[pos] = pos==25 ? std::byte{2} : std::byte{1};
        const auto invalid = dir/"fit-invalid";
        write_file(invalid, bad);
        check(fit_schema_block_file(invalid, dst, 1, 3) && !fs::exists(dst) &&
              read_file(invalid)==bad, "invalid descriptor, tail offset or padding");
    }
    check(!fit_schema_block_file(src, dst, 1, 10) && read_file(dst)==expected_bytes,
          "publish exact inline frame");
    const auto output = std::get<DocumentReader>(DocumentReader::open_file(dst));
    check(!output.validate_all() && output.schema_layout()->fields[0].width==3 &&
          !prior.validate_all() && prior.schema_layout()->fields[0].width==2,
          "independent snapshots");
    for (const auto& existing : {src,dst,sibling}) {
        auto error = fit_schema_block_file(src, existing, 1, 3);
        check(error && error->code==Code::destination_exists, "never overwrite a block");
    }
    const auto durable = dir/"fit-durable";
    auto status = fit_schema_block_file(src, durable, 1, 3, 4096, {}, true);
#ifdef _WIN32
    check(status && status->code==Code::unsupported_feature && !fs::exists(durable),
          "unsupported durable publication");
#else
    check((!status || status->code==Code::durability_uncertain) &&
          read_file(durable)==expected_bytes, "visible durable fit");
#endif
    check(read_file(src)==input && read_file(dst)==expected_bytes && read_file(sibling)==original,
          "old block and neighbor untouched");
}

// 7.1.8.2. Independent hybrid block from schema-revisions.md.
void hybrid_fit(const fs::path& dir) {
    const auto input = literal({68,68,77,0,1,1,2,0,1,1,1,1,1,1,17,0,0,
        12,2,11,3,2,5,27,1,10,9,3,1,5,1,42,
        13,1,1,1,3,0,0,0,0,0,0,5,206,187,
        10,1,0,0,0,0,0,0,0,0,0});
    const auto wanted = literal({68,68,77,0,1,1,2,0,1,1,1,1,1,1,17,0,0,
        12,2,11,3,2,5,27,3,10,9,3,1,5,1,42,
        12,1,1,0,3,0,5,206,187,0,0,0,0,
        12,1,0,0,0,0,0,0,0,0,0,0,0});
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
    auto fit = fit_schema_block(reader,5,3);
    check(std::holds_alternative<Bytes>(fit) && std::get<Bytes>(fit)==wanted,
          "hybrid fit counts discriminator and preserves null padding");
    const auto from = dir/"hybrid-in", to = dir/"hybrid-out";
    write_file(from,input);
    check(!fit_schema_block_file(from,to,5,20) && read_file(to)==wanted && read_file(from)==input,
          "hybrid snapshot");
    auto output = std::get<DocumentReader>(DocumentReader::open_file(to));
    using Cell = std::optional<FieldValue>;
    check(!output.validate_all() && std::get<Cell>(output.record_field(0,5))->bytes==literal({206,187}) &&
          std::get<Cell>(output.record_field(1,5))->type==Type::null &&
          !std::get<Cell>(output.record_field(1,9)) &&
          std::get<Cell>(output.resolved_record_field(1,9))->bytes==literal({42}),
          "stored and resolved hybrid values");
    auto duplicate = fit_schema_block_file(from,to,5,3);
    check(duplicate && duplicate->code==Code::destination_exists && read_file(to)==wanted,
          "hybrid no overwrite");
    check(std::get<DocumentError>(fit_schema_block(reader,5,2)).code==Code::constraint_violation &&
          std::get<DocumentError>(fit_schema_block(reader,9,42)).code==Code::constraint_violation &&
          std::get<DocumentError>(fit_schema_block(output,5,20)).code==Code::constraint_violation &&
          std::get<DocumentError>(fit_schema_block(reader,99,3)).code==Code::invalid_structure,
          "short ceiling, missing column values, already fitted and unknown ID");
    const auto invalid = dir/"hybrid-invalid", absent = dir/"hybrid-absent";
    for (auto index : {25u,33u,37u}) {
        auto bad = input;
        bad[index] |= std::byte{128};
        write_file(invalid,bad);
        check(fit_schema_block_file(invalid,absent,5,3) && !fs::exists(absent) &&
              read_file(invalid)==bad,"reject reserved flags, bitmap and offset before publication");
    }
    ReadLimits limits;
    limits.context = OperationContext::create();
    limits.context->cancel();
    const auto cancelled = fit_schema_block_file(from,absent,5,3,4096,limits);
    check(cancelled && cancelled->code==Code::cancelled && !fs::exists(absent),"hybrid cancelled");
}

// 7.1.8.2. Local controls with independent metadata widths.
void wide_fit() {
    using Item = std::optional<RecordValueInput>;
    const auto fallback = literal({5,0,65,66,67,68,69,70});
    const auto empty = literal({5,0}), tagged = literal({0,0});
    const auto name = literal({5,0,65,66,67}), blob = literal({0,255,42});
    const RecordValueInput sibling{Type::bytes,blob};
    std::array fields{
        SchemaFieldInput{5,Type::dynamic,1,true,true,RecordValueInput{Type::dynamic,fallback},true},
        SchemaFieldInput{7,Type::bytes,1,false,false,{},true},
        SchemaFieldInput{8,Type::bytes,1,false,false,{},true}};
    const std::array<Item,3> missing{{{},sibling,sibling}};
    const std::array<Item,3> null{RecordValueInput{Type::null,{}},sibling,sibling};
    const std::array<Item,3> actual_null{RecordValueInput{Type::dynamic,tagged},sibling,sibling};
    const std::array<Item,3> blank{RecordValueInput{Type::dynamic,empty},sibling,sibling};
    const std::array<Item,3> full{RecordValueInput{Type::dynamic,name},sibling,sibling};
    const std::array rows{RecordInput{missing},RecordInput{null},RecordInput{actual_null},
                          RecordInput{blank},RecordInput{full}};
    const std::array features{FeatureEnvelope{100,false,literal({9,8,7})}};
    auto encode = [&] {
        return std::get<Bytes>(encode_schema_records({41,3},fields,rows,
            SchemaLayout::hybrid_capacity,{1,2,2,1,3},4096,features));
    };
    const auto bytes = encode();
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    fields[0].fixed_width = 5;
    const auto fitted = std::get<Bytes>(fit_schema_block(reader,5,5));
    check(fitted==encode(), "hybrid dynamic default, tagged null and sibling offsets");
    auto check_reader = std::get<DocumentReader>(DocumentReader::open_memory(fitted));
    using Cell = std::optional<FieldValue>;
    check(!check_reader.validate_all() && !std::get<Cell>(check_reader.record_field(0,5)) &&
          std::get<Cell>(check_reader.resolved_record_field(0,5))->bytes==literal({65,66,67,68,69,70}) &&
          std::get<Cell>(check_reader.record_field(3,5))->type==Type::string &&
          std::get<Cell>(check_reader.record_field(3,5))->bytes.empty(),"hybrid default and empty");
    using Extents = std::vector<RecordFieldExtent>;
    check(std::get<Extents>(check_reader.record_extents(1))[0].storage==RecordStorage::null_value &&
          std::get<Extents>(check_reader.record_extents(2))[0].storage==RecordStorage::payload &&
          std::get<Extents>(check_reader.record_extents(2))[0].length==2,"two physical null forms");
    auto bounded = OperationContext::create();
    const auto table = fields.size()*(sizeof(SchemaFieldInput)+sizeof(Bytes));
    check(std::get<DocumentError>(fit_schema_block(reader,5,5,table+fallback.size()-1,bounded)).code==
          Code::resource_limit && !bounded->usage().live_allocated_bytes,"bound dynamic default storage");
    for (auto cap : {4u,5u}) {
        auto context = OperationContext::create();
        auto result = fit_schema_block(reader,5,cap,4096,context);
        check((cap==4 ? std::get<DocumentError>(result).code==Code::constraint_violation :
                        std::get<Bytes>(result)==fitted) && !context->usage().live_allocated_bytes,
              "hybrid scratch release");
    }
    const std::array pair{SchemaCapacityLimit{7,3},SchemaCapacityLimit{5,5}};
    const auto partial = std::get<DocumentError>(fit_schema_fields(check_reader,pair));
    check(partial.code==Code::constraint_violation && partial.field_id==5,"every field must grow");
    fields[1].fixed_width = 3;
    const auto both = std::get<Bytes>(fit_schema_fields(reader,pair));
    check(both==encode(),"keep third overflow after hybrid batch");
    const auto after = std::get<DocumentReader>(DocumentReader::open_memory(both));
    const auto extents = std::get<Extents>(after.record_extents(4));
    check(!after.validate_all() && after.schema_layout()->fields[2].width==1 &&
          extents[1].length==3 && extents[2].offset>extents[1].offset &&
          std::get<Cell>(after.record_field(4,8))->bytes==blob &&
          !std::get<Cell>(after.record_field(0,5)) &&
          std::get<Cell>(after.resolved_record_field(0,5))->bytes==literal({65,66,67,68,69,70}) &&
          std::get<Extents>(after.record_extents(1))[0].storage==RecordStorage::null_value &&
          std::get<Extents>(after.record_extents(2))[0].length==2 &&
          std::get<Cell>(after.record_field(3,5))->bytes.empty(),"hybrid batch physical and logical states");

    // 7.1.8.4. Leave an inline column above the policy ceiling unchanged.
    fields[2].fixed_width = 9;
    const auto expected_growth = encode();
    fields[0].fixed_width = fields[1].fixed_width = 1;
    const auto mixed = encode();
    const auto block = std::get<DocumentReader>(DocumentReader::open_memory(mixed));
    // 7.1.8.5. Tags count, resolved defaults do not. The wide sibling stays inline.
    const auto estimate = std::get<SchemaGrowthPreview>(preview_schema_overflows(block,{5,30},4096));
    const auto stats = estimate.fields();
    check(estimate.rows==5 && estimate.added_slot_bytes==30 && estimate.removed_tail_bytes==24 &&
          estimate.projected_bytes==expected_growth.size() && stats.size()==3 &&
          stats[0].id==5 && stats[0].proposed_capacity==5 && stats[0].overflow_count==3 &&
          stats[0].tail_bytes==9 && stats[1].id==7 && stats[1].overflow_count==5 &&
          stats[1].proposed_capacity==3 && stats[1].tail_bytes==15 &&
          stats[2].id==8 && stats[2].capacity==9 && stats[2].proposed_capacity==9 &&
          !stats[2].overflow_count && !stats[2].tail_bytes,"hybrid preview including physical tags");
    const auto short_growth = std::get<DocumentError>(fit_schema_overflows(block,{5,29}));
    check(std::get<DocumentError>(preview_schema_overflows(block,{5,29},4096)).field_id==7,
          "hybrid preview gross limit");
    check(short_growth.code==Code::constraint_violation && short_growth.field_id==7,
          "all five rows reserve six additional bytes including absent and null slots");
    const auto grown = std::get<Bytes>(fit_schema_overflows(block,{5,30}));
    const auto result = std::get<DocumentReader>(DocumentReader::open_memory(grown));
    check(grown==expected_growth && !result.validate_all() &&
          result.schema_layout()->fields[2].width==9 &&
          !std::get<Cell>(result.record_field(0,5)) &&
          std::get<Cell>(result.resolved_record_field(0,5))->bytes==literal({65,66,67,68,69,70}) &&
          std::get<Extents>(result.record_extents(1))[0].storage==RecordStorage::null_value &&
          std::get<Extents>(result.record_extents(2))[0].length==2 &&
          std::get<Cell>(result.record_field(3,5))->type==Type::string &&
          std::get<Cell>(result.record_field(3,5))->bytes.empty(),"discover stored maxima only");
}

// 7.1.8.3. Second independent example from schema-capacity.md.
void batch_fit(const fs::path& dir) {
    const auto input = literal({68,68,77,0,1,1,2,0,1,1,1,1,1,1,17,0,0,
        9,2,1,1,2,1,5,2,1,2,5,2,1,
        17,1,3,0,0,0,1,4,3,0,0,65,66,67,68,69,70,71,
        17,1,3,0,0,0,1,4,3,0,0,120,121,122,49,50,51,52});
    const auto wanted = literal({68,68,77,0,1,1,2,0,1,1,1,1,1,1,17,0,0,
        9,2,1,1,2,1,5,3,1,2,5,4,1,
        13,0,3,0,65,66,67,0,4,0,68,69,70,71,
        13,0,3,0,120,121,122,0,4,0,49,50,51,52});
    const auto source = std::get<DocumentReader>(DocumentReader::open_memory(input));
    const std::array selection{SchemaCapacityLimit{2,4},SchemaCapacityLimit{1,3}};
    auto context = OperationContext::create({.max_output_bytes=wanted.size()});
    check(std::get<Bytes>(fit_schema_fields(source,selection,4096,context))==wanted &&
          context->usage().output_bytes==wanted.size() && !context->usage().live_allocated_bytes,
          "fit two independent tails with one output charge");
    const std::array reversed{selection[1],selection[0]};
    check(std::get<Bytes>(fit_schema_fields(source,reversed))==wanted,"order independent");
    // 7.1.8.5. schema-capacity.md has two tails in each of two rows.
    const auto preview = std::get<SchemaGrowthPreview>(preview_schema_overflows(source,{4,6},4096));
    const auto columns = preview.fields();
    check(preview.rows==2 && preview.added_slot_bytes==6 && preview.removed_tail_bytes==14 &&
          preview.projected_bytes==58 && preview.projected_bytes==wanted.size() && columns.size()==2,
          "independent block geometry");
    for (std::size_t i=0; i<2; ++i) {
        check(columns[i].id==i+1 && columns[i].capacity==2 && columns[i].proposed_capacity==3+i &&
              columns[i].overflow_count==2 && columns[i].tail_bytes==2*(3+i),"per-field growth");
    }
    // 7.1.8.4. Two rows gain one and two slot bytes each.
    auto budget = OperationContext::create({.max_output_bytes=wanted.size()});
    check(std::get<Bytes>(fit_schema_overflows(source,{4,6},4096,budget))==wanted &&
          budget->usage().output_bytes==58 && !budget->usage().live_allocated_bytes,
          "discover both overflow fields and charge one output");
    const auto src = dir/"batch-in", dst = dir/"batch-out";
    write_file(src,input);
    check(!fit_schema_fields_file(src,dst,selection) && read_file(src)==input && read_file(dst)==wanted,
          "one fresh batch snapshot");
    const auto collision = fit_schema_fields_file(src,dst,selection);
    check(collision && collision->code==Code::destination_exists && read_file(dst)==wanted,"keep snapshot");
    const auto out = dir/"batch-failure";
    auto reject = [&](std::span<const SchemaCapacityLimit> limits, Code code, std::optional<std::uint64_t> id) {
        ReadLimits budget;
        budget.context = OperationContext::create();
        const auto error = fit_schema_fields_file(src,out,limits,4096,budget);
        check(error && error->code==code && error->field_id==id && !fs::exists(out) &&
              !budget.context->usage().live_allocated_bytes && !budget.context->usage().output_bytes,
              "reject entire batch before encoding");
    };
    reject({},Code::invalid_structure,{});
    reject(std::array{selection[0],selection[0]},Code::invalid_structure,2);
    reject(std::array{selection[1],SchemaCapacityLimit{9,5}},Code::invalid_structure,9);
    reject(std::array{selection[1],SchemaCapacityLimit{2,3}},Code::constraint_violation,2);
    for (auto budget : {OperationContext::create({.max_work=0}),
                        OperationContext::create({.max_live_allocated_bytes=1}),
                        OperationContext::create({.max_output_bytes=wanted.size()-1})}) {
        check(std::get<DocumentError>(fit_schema_fields(source,selection,4096,budget)).code==
              Code::resource_limit && !budget->usage().live_allocated_bytes,"bounded batch");
    }
    ReadLimits limits;
    limits.context = OperationContext::create();
    const auto attached = std::get<DocumentReader>(DocumentReader::open_memory(input,limits));
    limits.context->cancel();
    check(std::get<DocumentError>(fit_schema_fields(attached,selection)).code==Code::cancelled &&
          std::get<DocumentError>(fit_schema_fields(source,selection,1)).code==Code::resource_limit,
          "inherited cancellation and rewrite limit");
    const auto other = std::get<DocumentReader>(DocumentReader::open_memory(original));
    check(std::get<DocumentError>(fit_schema_fields(other,selection)).code==Code::unsupported_feature,
          "reject other modes");
    auto bad = input;
    bad[38] = std::byte{4};
    write_file(dir/"batch-bad",bad);
    check(fit_schema_fields_file(dir/"batch-bad",out,selection) && !fs::exists(out) &&
          !source.validate_all() && read_file(src)==input,"reject bad tail and retain input");

    constexpr auto report_bytes = 2*sizeof(SchemaFieldGrowth);
    ReadLimits inspect;
    inspect.context = OperationContext::create({.max_output_bytes=0,.max_work=1<<20});
    std::optional<SchemaGrowthPreview> retained;
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_file(src,inspect));
        const auto live = inspect.context->usage().live_allocated_bytes;
        auto fail_preview = [&](SchemaGrowthBudget policy, std::size_t cap, Code code,
                                std::optional<std::uint64_t> id) {
            const auto problem = std::get<DocumentError>(preview_schema_overflows(reader,policy,cap));
            check(problem.code==code && problem.field_id==id &&
                  inspect.context->usage().live_allocated_bytes==live &&
                  !inspect.context->usage().output_bytes,"preview failure releases storage");
        };
        fail_preview({4,6},report_bytes-1,Code::resource_limit,{});
        fail_preview({3,6},report_bytes,Code::constraint_violation,2);
        fail_preview({4,5},report_bytes,Code::constraint_violation,2);
        fail_preview({4,0},report_bytes,Code::constraint_violation,1);
        retained = std::get<SchemaGrowthPreview>(preview_schema_overflows(reader,{4,6},report_bytes));
        check(inspect.context->usage().live_allocated_bytes==live+report_bytes &&
              !inspect.context->usage().output_bytes,"exact report lease with zero output budget");
    }
    check(retained->fields()[1].tail_bytes==8 && inspect.context->usage().live_allocated_bytes==report_bytes,
          "report survives source");
    retained.reset();
    check(!inspect.context->usage().live_allocated_bytes,"report releases lease");
    const auto damaged = std::get<DocumentReader>(DocumentReader::open_memory(bad,inspect));
    const auto invalid = damaged.validate_all();
    const auto before = inspect.context->usage().live_allocated_bytes;
    check(invalid && std::get<DocumentError>(preview_schema_overflows(damaged,{4,6},report_bytes)).code==
          invalid->code && inspect.context->usage().live_allocated_bytes==before,"invalid tail preview");
    const auto no_growth = std::get<DocumentReader>(DocumentReader::open_memory(wanted));
    const auto unchanged_preview = std::get<DocumentError>(preview_schema_overflows(no_growth,{4,6},report_bytes));
    check(unchanged_preview.code==Code::constraint_violation && !unchanged_preview.field_id &&
          std::get<DocumentError>(preview_schema_overflows(attached,{4,6},report_bytes)).code==Code::cancelled &&
          std::get<DocumentError>(preview_schema_overflows(other,{4,6},report_bytes)).code==Code::unsupported_feature,
          "preview scope and cancellation");
    const auto bounded_reader = std::get<DocumentReader>(DocumentReader::open_memory(input,inspect));
    const auto baseline = inspect.context->usage().live_allocated_bytes;
    check(inspect.context->charge_work(inspect.context->remaining().work-2)==OperationStatus::ok &&
          std::get<DocumentError>(preview_schema_overflows(bounded_reader,{4,6},report_bytes)).code==
          Code::resource_limit && inspect.context->usage().live_allocated_bytes==baseline,
          "work exhaustion during preview");

    const auto fresh = dir/"discovered";
    for (auto policy : {SchemaGrowthBudget{4,5},SchemaGrowthBudget{3,6},SchemaGrowthBudget{4,0}}) {
        ReadLimits bounded;
        bounded.context = OperationContext::create();
        const auto err = fit_schema_overflows_file(src,fresh,policy,4096,bounded);
        check(err && err->code==Code::constraint_violation &&
              err->field_id==(policy.max_added_slot_bytes ? 2u : 1u) &&
              !bounded.context->usage().output_bytes && !bounded.context->usage().live_allocated_bytes &&
              !fs::exists(fresh),"reject before any encoding or publication");
    }
    check(fit_schema_overflows_file(dir/"batch-bad",fresh,{4,6}) && !fs::exists(fresh),
          "discovery validates malformed tail");
    check(std::get<DocumentError>(fit_schema_overflows(attached,{4,6})).code==Code::cancelled &&
          std::get<DocumentError>(fit_schema_overflows(other,{4,6})).code==Code::unsupported_feature &&
          std::get<DocumentError>(fit_schema_overflows(source,{4,6},1)).code==Code::resource_limit,
          "discovery respects scope and inherited limits");
    auto tight = OperationContext::create({.max_output_bytes=57});
    check(std::get<DocumentError>(fit_schema_overflows(source,{4,6},4096,tight)).code==
          Code::resource_limit && !tight->usage().live_allocated_bytes,"discovery output limit");
    const auto prior = std::get<DocumentReader>(DocumentReader::open_file(src));
    check(!fit_schema_overflows_file(src,fresh,{4,6}) && read_file(fresh)==wanted &&
          read_file(src)==input && !prior.validate_all() && prior.schema_layout()->fields[0].width==2,
          "publish one discovered snapshot");
    const auto exists = fit_schema_overflows_file(src,fresh,{4,6});
    const auto unchanged = fit_schema_overflows_file(fresh,out,{4,6});
    check(exists && exists->code==Code::destination_exists && read_file(fresh)==wanted &&
          unchanged && unchanged->code==Code::constraint_violation && !unchanged->field_id &&
          !fs::exists(out),"reject collisions and already inline documents");
}

// 7.1.9.2. Same-core descriptors exercise multiple modes and sparse identities.
void catalog_inventory(const fs::path& dir) {
    using Inventory = std::vector<SchemaLayoutSummary>;
    const auto path = dir/"inventory";
    const SchemaInfo logical{23,4};
    auto list = [&](std::size_t entries, std::size_t matches, ReadLimits limits = {}) {
        return list_schema_layouts(path,logical,entries,matches,4096,limits);
    };
    check(std::get<DocumentError>(list(0,0)).code==Code::io_error,"missing inventory directory");
    check(fs::create_directory(path) && std::get<Inventory>(list(0,0)).empty(),"empty inventory");
    std::size_t names = 0;
    for (const auto* name : {"schema-23-4-0-1.ddm","schema-23-4-02-1.ddm","schema-23-4-2-01.ddm",
                             "schema-23-4-18446744073709551616-1.ddm","schema-23-4-2-3.ddm.tmp",
                             "schema-23-4-+2-1.ddm","schema-23-4-2-1-1.ddm",
                             "schema-23-40-2-3.ddm","schema-24-4-2-3.ddm"}) {
        write_file(path/name,literal({0}));
        ++names;
    }
    check(std::get<Inventory>(list(names,0)).empty(),"exclude noncanonical and unrelated files");
    const std::array fields{SchemaFieldInput{1,Type::bytes,3},SchemaFieldInput{9,Type::bytes,2}};
    const auto fixed = std::get<Bytes>(encode_schema_records(logical,std::span{fields}.first(1),{},
        SchemaLayout::inline_fields,{1,1,1,1,1}));
    const auto hybrid = std::get<Bytes>(encode_schema_records(logical,fields,{},
        SchemaLayout::hybrid_capacity,{1,1,1,1,1}));
    auto add = [&](std::uint64_t id, std::uint64_t rev, const Bytes& bytes) {
        check(!publish_schema_layout(path,{logical,id,rev},bytes),"publish inventory control");
        ++names;
    };
    add(UINT64_MAX,UINT64_MAX,hybrid);
    add(10,1,fixed);
    add(2,10,hybrid);
    add(2,2,fixed);
    const auto as_capacity = std::get<Bytes>(encode_schema_records(logical,fields,{},
        SchemaLayout::capacity,{1,1,1,1,1}));
    const auto mode9 = std::get<DocumentReader>(DocumentReader::open_memory(as_capacity));
    check(std::get<Inventory>(match_schema_layouts(path,mode9,names,4)).empty(),"mode 9 differs from 12");
    ReadLimits limits;
    limits.context = OperationContext::create();
    const auto all = std::get<Inventory>(list(names,4,limits));
    check(all.size()==4 && all[0].key.logical.id==23 && all[0].key.logical.revision==4 &&
          all[0].key.layout_id==2 && all[0].key.layout_revision==2 &&
          all[0].mode==5 && all[0].field_count==1 && all[1].key.layout_id==2 &&
          all[1].key.layout_revision==10 && all[1].mode==12 && all[1].field_count==2 &&
          all[2].key.layout_id==10 && all[3].key.layout_id==UINT64_MAX &&
          all[3].key.layout_revision==UINT64_MAX && !limits.context->usage().live_allocated_bytes,
          "numeric inventory and released readers");
    check(std::get<DocumentError>(list(names-1,4)).code==Code::resource_limit &&
          std::get<DocumentError>(list(names,3)).code==Code::resource_limit &&
          std::get<DocumentError>(list_schema_layouts(path,logical,names,4,1)).code==Code::resource_limit,
          "scan, match and file limits");
    limits.context->cancel();
    check(std::get<DocumentError>(list(names,4,limits)).code==Code::cancelled,"inventory cancellation");
    for (auto context : {OperationContext::create({.max_work=names}),
                         OperationContext::create({.max_live_allocated_bytes=sizeof(SchemaLayoutSummary)})}) {
        limits.context = context;
        check(std::get<DocumentError>(list(names,4,limits)).code==Code::resource_limit &&
              !context->usage().live_allocated_bytes,"bounded inventory and released scratch");
    }
    const auto older = path/"schema-23-4-2-2.ddm";
    write_file(older,read_file(path/"schema-23-4-10-1.ddm"));
    const auto latest = std::get<std::optional<SchemaCatalogMatch>>(
        open_latest_schema_layout(path,logical,2,names));
    check(latest && latest->key.layout_revision==10 &&
          std::get<DocumentError>(list(names,4)).code==Code::integrity_failure &&
          all[0].key.layout_revision==2 && all[0].field_count==1,"bad history invalidates only inventory");
    fs::create_directory(path/"schema-23-4-1-1.ddm");
    check(std::get<DocumentError>(list(names+1,5)).code==Code::io_error,"nonregular inventory entry");
}

// 7.1.9.3. Same-core controls with differences in one descriptor property.
void reverse_catalog(const fs::path& dir) {
    using Inventory = std::vector<SchemaLayoutSummary>;
    const auto path = dir/"reverse";
    check(fs::create_directory(path),"reverse directory");
    const SchemaInfo logical{23,4};
    const auto value = literal({65}), other = literal({66});
    std::array fields{SchemaFieldInput{1,Type::string,3,true,true,RecordValueInput{Type::string,value},true},
                      SchemaFieldInput{9,Type::bytes,2}};
    std::array features{FeatureEnvelope{100,false,literal({8,9})}};
    auto encode = [&](MetadataWidths widths = {1,1,1,1,1}) {
        return std::get<Bytes>(encode_schema_records(logical,fields,{},SchemaLayout::hybrid_capacity,
                                                      widths,4096,features));
    };
    const auto base = encode();
    const auto source = std::get<DocumentReader>(DocumentReader::open_memory(base));
    std::size_t count = 0;
    auto add = [&](std::uint64_t id, std::uint64_t revision, const Bytes& bytes) {
        check(!publish_schema_layout(path,{logical,id,revision},bytes),"reverse control");
        ++count;
    };
    std::uint64_t revision = 0;
    for (const auto widths : std::array{MetadataWidths{2,1,1,1,1},MetadataWidths{1,2,1,1,1},
             MetadataWidths{1,1,2,1,1},MetadataWidths{1,1,1,2,1},MetadataWidths{1,1,1,1,2}})
        add(1,++revision,encode(widths));
    auto variant = [&](auto& member, auto replacement) {
        const auto saved = member;
        member = replacement;
        add(1,++revision,encode());
        member = saved;
    };
    variant(fields[0].default_value,RecordValueInput{Type::string,other});
    variant(fields[0].default_value,std::nullopt);
    variant(fields[0].nullable,false);
    variant(fields[1].fixed_width,std::size_t{3});
    variant(fields[1].type,Type::string);
    variant(fields[1].id,std::uint64_t{8});
    variant(features[0].payload,literal({9,8}));
    std::swap(fields[0],fields[1]);
    add(1,++revision,encode());
    std::swap(fields[0],fields[1]);
    check(std::get<Inventory>(match_schema_layouts(path,source,count,count)).empty(),"no exact match");
    add(10,1,base);
    add(2,10,base);
    add(2,2,base);
    ReadLimits limits;
    limits.context = OperationContext::create();
    const auto all = std::get<Inventory>(match_schema_layouts(path,source,count,count,4096,limits));
    check(all.size()==3 && all[0].key.layout_id==2 && all[0].key.layout_revision==2 &&
          all[1].key.layout_revision==10 && all[2].key.layout_id==10 &&
          !limits.context->usage().live_allocated_bytes,"keep every alias in numeric order");
    check(std::get<DocumentError>(match_schema_layouts(path,source,count-1,count)).code==Code::resource_limit &&
          std::get<DocumentError>(match_schema_layouts(path,source,count,count-1)).code==Code::resource_limit &&
          std::get<DocumentError>(match_schema_layouts(path,source,count,count,1)).code==Code::resource_limit,
          "bound nonmatching candidates and files");
    for (auto ctx : {OperationContext::create({.max_work=1}),
                     OperationContext::create({.max_live_allocated_bytes=1})}) {
        limits.context = ctx;
        check(std::get<DocumentError>(match_schema_layouts(path,source,count,count,4096,limits)).code==
              Code::resource_limit && !ctx->usage().live_allocated_bytes,"reverse cleanup");
    }
    limits.context = OperationContext::create();
    const auto attached = std::get<DocumentReader>(DocumentReader::open_memory(base,limits));
    limits.context->cancel();
    check(std::get<DocumentError>(match_schema_layouts(path,attached,count,count)).code==Code::cancelled,
          "inherit reverse cancellation");
    fs::copy_file(path/"schema-23-4-2-2.ddm",path/"schema-23-4-99-1.ddm");
    check(std::get<DocumentError>(match_schema_layouts(path,source,count+1,count+1)).code==
          Code::integrity_failure && all.back().field_count==2,"late failure and retained summaries");
}

// 7.1.9.4. Same-core blocks in two modes, with reversed descriptor order.
void mixed_batch(const fs::path& dir) {
    using Item = std::optional<RecordValueInput>;
    using Row = std::optional<SchemaBatchRow>;
    using Cell = std::optional<FieldValue>;
    const auto path = dir/"mixed";
    check(fs::create_directory(path),"batch directory");
    const SchemaInfo logical{41,2};
    const SchemaCatalogKey a{logical,7,1}, b{logical,7,2}, c{logical,9,1};
    const auto x = literal({65}), y = literal({66}), fallback = literal({67});
    const std::array fixed{SchemaFieldInput{4,Type::bytes,1},SchemaFieldInput{6,Type::bytes,1}};
    const std::array hybrid{SchemaFieldInput{6,Type::bytes,2,false,false,{},true},
        SchemaFieldInput{4,Type::bytes,2,true,false,RecordValueInput{Type::bytes,fallback}}};
    const std::array<Item,2> pair{RecordValueInput{Type::bytes,x},RecordValueInput{Type::bytes,y}};
    const std::array<Item,2> missing{RecordValueInput{Type::bytes,y},std::nullopt};
    const std::array one{RecordInput{pair}};
    const auto tail = literal({70,71,72,73});
    const std::array<Item,2> spilled{RecordValueInput{Type::bytes,tail},RecordValueInput{Type::bytes,y}};
    const std::array two{RecordInput{missing},RecordInput{spilled}};
    auto encode = [&](bool wide, std::span<const RecordInput> rows) {
        return std::get<Bytes>(encode_schema_records(logical,wide ? hybrid : fixed,rows,
            wide ? SchemaLayout::hybrid_capacity : SchemaLayout::inline_fields,{1,1,1,1,1}));
    };
    const auto empty = encode(false,{}), narrow = encode(false,one), wide = encode(true,two);
    check(!publish_schema_layout(path,a,empty) && !publish_schema_layout(path,b,encode(true,{})) &&
          !publish_schema_layout(path,c,empty),"batch descriptors");
    write_file(path/"empty",empty);
    write_file(path/"fixed",narrow);
    write_file(path/"wide",wide);
    const SchemaBatchFile gap{path/"empty",a}, first{path/"fixed",a}, second{path/"wide",b};
    const std::array files{gap,first,gap,second,SchemaBatchFile{first.path,c},gap};
    const auto total = 3*empty.size()+2*narrow.size()+wide.size();
    const SchemaBatchLimits exact{files.size(),total,4};
    ReadLimits limits;
    limits.context = OperationContext::create();
    // 7.1.9.5. Mode 5 has a 28-byte header. Mode 12 has a 32-byte
    // header and 12 bytes of bitmaps and slots before any tail.
    using Plan = std::vector<SchemaBatchRange>;
    const std::array expected_rows{
        literal({65,66}), literal({12,1,1,0,1,0,66,0,0,0,0,0,0}),
        literal({16,3,3,1,4,0,0,0,0,1,0,66,0,70,71,72,73}), literal({65,66})};
    const std::array<std::size_t,4> ordinals{1,3,3,4};
    const std::array<std::uint64_t,4> offsets{28,32,45,28};
    for (auto interval : {0u,1u}) {
        ReadLimits scan;
        std::size_t transfers = 0;
        std::array<std::pair<std::uint64_t,std::size_t>,256> trace{};
        std::size_t reads = 0;
        scan.trace_read = [&](std::uint64_t offset, std::size_t length) noexcept {
            if (reads<trace.size()) trace[reads++] = {offset,length};
            // This fixture uses single-byte framing reads. Payloads are at least two bytes.
            if (length > 1) ++transfers;
        };
        scan.list_checkpoint_interval = interval;
        scan.context = OperationContext::create({.max_live_allocated_bytes=1<<20,.max_work=1<<20});
        const auto batch = std::get<SchemaBatch>(SchemaBatch::open(path,files,exact,scan));
        const auto live = scan.context->usage().live_allocated_bytes;
        // 7.1.9.7. Compare every field and the full read sequence with
        // one direct pass over each of the three nonempty inputs.
        std::array<std::array<RecordFieldExtent,2>,4> expected{};
        reads = 0;
        for (auto start : {0u,1u,3u}) {
            const auto row = std::get<Row>(batch.locate(start));
            check(!row->reader.visit_records([&](std::uint64_t local, auto fields) {
                check(fields.size()==2 && start+local<4,"reference scan bounds");
                std::ranges::copy(fields,expected[start+local].begin());
                return true;
            }),"direct block scan");
        }
        const auto reference = trace;
        const auto count = reads;
        reads = 0;
        std::size_t seen = 0;
        check(!batch.visit_records([&](std::uint64_t global, const SchemaBatchRow& row, auto fields) {
            check(global==seen && seen<4 && row.block_index==ordinals[seen] &&
                  row.local_row==(seen==2 ? 1u : 0u),"batch scan order");
            const auto key = files[row.block_index].key;
            check(row.key.logical.id==41 && row.key.logical.revision==2 &&
                  row.key.layout_id==key.layout_id && row.key.layout_revision==key.layout_revision &&
                  row.reader.schema_layout()->fields[0].id==(row.block_index==3 ? 6u : 4u),
                  "bind by physical descriptor");
            check(std::ranges::equal(fields,expected[seen],[](auto left, auto right) {
                return left.storage==right.storage && left.offset==right.offset && left.length==right.length;
            }),"all field extents");
            if (seen==1) check(fields[1].storage==RecordStorage::missing,"do not apply default");
            if (seen==2) check(fields[0].offset==58 && fields[0].length==4,"overflow extent");
            ++seen;
            return true;
        }) && seen==4 && reads==count && reads>0 && reads<trace.size() &&
            std::equal(trace.begin(),trace.begin()+reads,reference.begin()),"sequential file reads");
        for (unsigned stop=1; stop<=4; ++stop) {
            seen = 0;
            check(!batch.visit_records([&](auto, const auto&, auto) { return ++seen<stop; }) &&
                  seen==stop && scan.context->usage().live_allocated_bytes==live,"stop entire batch");
        }
        struct Stop {};
        bool caught = false;
        try {
            const auto result = batch.visit_records([](auto global, const auto&, auto) {
                if (global==2) throw Stop{};
                return true;
            });
            check(!result,"unexpected exception translation");
        } catch (const Stop&) {
            caught = true;
        }
        check(caught && scan.context->usage().live_allocated_bytes==live,"propagate callback exception");
        for (std::size_t begin=0; begin<=4; ++begin) {
            for (auto end=begin; end<=4; ++end) {
                std::size_t segments = 0, bytes = 0;
                for (auto i=begin; i<end; ++i) {
                    if (i==begin || ordinals[i]!=ordinals[i-1]) ++segments;
                    bytes += expected_rows[i].size();
                }
                const auto plan = std::get<Plan>(batch.plan_range(begin,end-begin,segments,bytes));
                check(plan.size()==segments,"exact range count");
                auto i = begin;
                for (const auto& part : plan) {
                    check(i<end && part.global_row==i && part.block_index==ordinals[i] &&
                          part.local_row==(i==2 ? 1u : 0u) && part.offset==offsets[i],
                          "global, block and local origins");
                    const auto& input = files[part.block_index];
                    const auto data = read_file(input.path);
                    const auto start = i;
                    Bytes wanted;
                    do {
                        wanted.insert(wanted.end(),expected_rows[i].begin(),expected_rows[i].end());
                        ++i;
                    } while (i<end && ordinals[i]==part.block_index);
                    check(part.key.logical.id==41 && part.key.logical.revision==2 &&
                          part.key.layout_id==input.key.layout_id &&
                          part.key.layout_revision==input.key.layout_revision &&
                          part.row_count==i-start && part.length==wanted.size() &&
                          part.offset+part.length<=data.size() &&
                          std::ranges::equal(wanted,std::span{data}.subspan(part.offset,part.length)),
                          "complete frames and exact binding");
                }
                check(i==end,"cover every requested row once");
                if (segments) {
                    check(std::get<DocumentError>(batch.plan_range(begin,end-begin,segments-1,bytes)).code==
                          Code::resource_limit &&
                          std::get<DocumentError>(batch.plan_range(begin,end-begin,segments,bytes-1)).code==
                          Code::resource_limit,"short range budgets");
                }
                // 7.1.9.6. Verify actual transfers against the literal-checked plan.
                transfers = 0;
                if (segments) {
                    check(std::get<DocumentError>(batch.read_page(begin,end-begin,segments-1,bytes)).code==
                          Code::resource_limit &&
                          std::get<DocumentError>(batch.read_page(begin,end-begin,segments,bytes-1)).code==
                          Code::resource_limit && !transfers,"reject before payload copies");
                }
                {
                    const auto page = std::get<SchemaBatchPage>(batch.read_page(begin,end-begin,segments,bytes));
                    check(page.segments().size()==segments && transfers==segments,
                          "one payload transfer per intersection");
                    for (std::size_t j=0; j<segments; ++j) {
                        const auto& part = page.segments()[j];
                        const auto& r = part.range;
                        const auto& ref = plan[j];
                        check(r.block_index==ref.block_index && r.global_row==ref.global_row &&
                              r.local_row==ref.local_row && r.row_count==ref.row_count &&
                              r.offset==ref.offset && r.length==ref.length &&
                              r.key.logical.id==ref.key.logical.id && r.key.logical.revision==ref.key.logical.revision &&
                              r.key.layout_id==ref.key.layout_id && r.key.layout_revision==ref.key.layout_revision,
                              "page keeps range metadata");
                        const auto file = read_file(files[r.block_index].path);
                        check(std::ranges::equal(part.data.bytes(),std::span{file}.subspan(r.offset,r.length)),
                              "page contains complete frames");
                    }
                }
                check(scan.context->usage().live_allocated_bytes==live,"range lease cleanup");
            }
        }
        for (auto [start,n] : std::array<std::array<std::uint64_t,2>,4>{{
                 {4,1},{5,0},{UINT64_MAX,0},{1,UINT64_MAX}}})
            check(std::get<DocumentError>(batch.read_page(start,n,3,34)).code==Code::constraint_violation &&
                  std::get<DocumentError>(batch.plan_range(start,n,3,34)).code==
                  Code::constraint_violation,"reject invalid row interval");
        {
            auto [status,held] = OperationContext::AllocationLease::acquire(
                scan.context,scan.context->remaining().live_allocated_bytes);
            check(status==OperationStatus::ok &&
                  std::get<DocumentError>(batch.plan_range(0,4,3,34)).code==Code::resource_limit,
                  "exhaust plan storage");
        }
        seen = 0;
        const auto exhausted = batch.visit_records([&](auto, const auto&, auto) {
            ++seen;
            check(scan.context->charge_work(scan.context->remaining().work)==OperationStatus::ok,
                  "consume remaining work");
            return true;
        });
        check(exhausted && exhausted->code==Code::resource_limit && seen==1 &&
              scan.context->usage().live_allocated_bytes==live,"late work failure releases scratch");
        check(scan.context->charge_work(scan.context->remaining().work)==OperationStatus::ok &&
              std::get<DocumentError>(batch.plan_range(0,4,3,34)).code==Code::resource_limit,
              "exhaust range work");
        seen = 0;
        check(batch.visit_records([&](auto, const auto&, auto) { ++seen; return true; })->code==
              Code::resource_limit && !seen,"exhaust scan work");
    }
    const std::array duplicates{first,first};
    const auto repeated = std::get<SchemaBatch>(SchemaBatch::open(path,duplicates,{2,2*narrow.size(),2}));
    check(std::get<Plan>(repeated.plan_range(0,2,2,4)).size()==2,"never merge repeated files");
    const auto twice = std::get<SchemaBatchPage>(repeated.read_page(0,2,2,4));
    check(twice.segments().size()==2 && twice.segments()[1].range.block_index==1,"preserve repeated inputs");
    std::optional<SchemaBatchPage> saved;
    std::optional<ByteView> copy;
    {
        ReadLimits bounded;
        bounded.context = OperationContext::create({.max_retained_bytes=1<<20});
        const auto batch = std::get<SchemaBatch>(SchemaBatch::open(path,files,exact,bounded));
        const auto ctx = bounded.context;
        {
            auto [status,held] = OperationContext::RetainedLease::acquire(ctx,ctx->remaining().retained_bytes-2);
            const auto before = ctx->usage();
            check(status==OperationStatus::ok &&
                  std::get<DocumentError>(batch.read_page(0,4,3,34)).code==Code::resource_limit,
                  "second payload exceeds remaining retention");
            const auto after = ctx->usage();
            check(after.materialized_bytes==before.materialized_bytes+2 &&
                  after.retained_bytes==before.retained_bytes &&
                  after.live_allocated_bytes==before.live_allocated_bytes,"rollback only live charges");
        }
    }
    {
        const auto batch = std::get<SchemaBatch>(SchemaBatch::open(path,files,exact,limits));
        saved = std::get<SchemaBatchPage>(batch.read_page(2,1,1,17));
    }
    check(limits.context->usage().live_allocated_bytes==17+sizeof(SchemaBatchSegment) &&
          std::ranges::equal(saved->segments()[0].data.bytes(),expected_rows[2]),"page survives batch");
    copy = saved->segments()[0].data;
    saved.reset();
    check(limits.context->usage().live_allocated_bytes==17 && limits.context->usage().retained_bytes==17 &&
          std::ranges::equal(copy->bytes(),expected_rows[2]),"copied view survives page");
    copy.reset();
    check(!limits.context->usage().retained_bytes && !limits.context->usage().live_allocated_bytes,
          "last copy releases storage");
    Row retained;
    {
        const auto batch = std::get<SchemaBatch>(SchemaBatch::open(path,files,exact,limits));
        auto at = [&](std::uint64_t i) { return std::get<Row>(batch.locate(i)).value(); };
        check(batch.row_count()==4 && at(0).block_index==1 && at(1).block_index==3 &&
              at(1).key.layout_revision==2 && at(1).local_row==0 && at(2).local_row==1 &&
              at(3).block_index==4 && at(3).key.layout_id==9 && !std::get<Row>(batch.locate(4)) &&
              !std::get<Row>(batch.locate(UINT64_MAX)),"mixed row boundaries");
        check(std::get<Cell>(at(0).record_field(4))->bytes==x &&
              !std::get<Cell>(at(1).record_field(4)) &&
              std::get<Cell>(at(1).resolved_record_field(4))->bytes==fallback &&
              std::get<Cell>(at(2).record_field(4))->bytes==y,"field IDs and resolution");
        retained = at(3);
    }
    check(std::get<Cell>(retained->record_field(4))->bytes==x,"row retains block after batch");
    retained.reset();
    check(!limits.context->usage().live_allocated_bytes,"release retained batch");
    const std::array gaps{gap,gap};
    const auto zero = std::get<SchemaBatch>(SchemaBatch::open(path,gaps,{2,2*empty.size(),0}));
    check(std::get<Plan>(zero.plan_range(0,0,0,0)).empty() && !zero.row_count() && !std::get<Row>(zero.locate(0)),"only empty blocks");
    check(!zero.visit_records([](auto, const auto&, auto) {
        check(false,"empty block callback");
        return false;
    }) && zero.visit_records({})->code==Code::invalid_structure,"empty scan and invalid visitor");

    const std::array nullable{SchemaFieldInput{4,Type::bytes,2,true,true}};
    const std::array<Item,1> null{RecordValueInput{Type::null,{}}}, blank{RecordValueInput{Type::bytes,{}}};
    const std::array states{RecordInput{null},RecordInput{blank}};
    auto state_file = [&](std::span<const RecordInput> rows) {
        return std::get<Bytes>(encode_schema_records(logical,nullable,rows,
            SchemaLayout::hybrid_capacity,{1,1,1,1,1}));
    };
    const SchemaBatchFile special{path/"states",{logical,10,1}};
    check(!publish_schema_layout(path,special.key,state_file({})),"nullable descriptor");
    const auto encoded = state_file(states);
    write_file(special.path,encoded);
    const auto values = std::get<SchemaBatch>(SchemaBatch::open(path,std::array{special},{1,encoded.size(),2}));
    unsigned visited = 0;
    check(!values.visit_records([&](auto global, const auto&, auto fields) {
        ++visited;
        check(fields.size()==1 && (global==0 ? fields[0].storage==RecordStorage::null_value :
              fields[0].storage==RecordStorage::payload && fields[0].length==0),"null versus empty");
        return true;
    }) && visited==2,"nullable scan");
    auto reject = [&](std::span<const SchemaBatchFile> inputs, SchemaBatchLimits bounds, Code code) {
        const auto failed = SchemaBatch::open(path,inputs,bounds,limits);
        check(std::get<DocumentError>(failed).code==code && !limits.context->usage().live_allocated_bytes,
              "failed batch releases index and readers");
    };
    reject({},exact,Code::invalid_structure);
    reject(files,{5,total,4},Code::resource_limit);
    reject(files,{6,total-1,4},Code::resource_limit);
    reject(files,{6,total,3},Code::resource_limit);
    reject(files,{6,total,4,1},Code::resource_limit);
    auto bad = files;
    bad.back().key = b;
    reject(bad,exact,Code::integrity_failure);
    bad.back().key = {{41,3},7,1};
    reject(bad,exact,Code::constraint_violation);
    bad.back().key = {logical,7,0};
    reject(bad,exact,Code::invalid_structure);
    bad.back().key = {logical,7,3};
    reject(bad,exact,Code::constraint_violation);
    fs::copy_file(path/"schema-41-2-7-1.ddm",path/"schema-41-2-7-3.ddm");
    reject(bad,exact,Code::integrity_failure);
    limits.context = OperationContext::create({.max_live_allocated_bytes=1});
    reject(files,exact,Code::resource_limit);
    limits.context = OperationContext::create();
    const auto active = std::get<SchemaBatch>(SchemaBatch::open(path,files,exact,limits));
    unsigned callbacks = 0;
    const auto baseline = limits.context->usage().live_allocated_bytes;
    check(active.visit_records([&](auto global, const auto&, auto) {
        ++callbacks;
        if (global==3) limits.context->cancel();
        return global!=3;
    })->code==Code::cancelled && callbacks==4 &&
          limits.context->usage().live_allocated_bytes==baseline,"cancel at final stop");
    check(active.visit_records([&](auto, const auto&, auto) { ++callbacks; return true; })->code==
          Code::cancelled && callbacks==4,"cancel before scan");
    check(std::get<DocumentError>(active.read_page(1,1,1,13)).code==Code::cancelled &&
          std::get<DocumentError>(active.plan_range(1,1,1,13)).code==Code::cancelled &&
          std::get<DocumentError>(active.locate(0)).code==Code::cancelled &&
          std::get<DocumentError>(SchemaBatch::open(path,files,exact,limits)).code==Code::cancelled,
          "cancel batch open and lookup");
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
    // 7.1.9.1. Independent container and descriptor.
    using Match = std::optional<SchemaCatalogMatch>;
    const auto first = std::get<Match>(open_latest_schema_layout(dir,{23,4},8,1024));
    check(first && first->key.layout_revision==1 && first->descriptor.schema_layout()->mode==5,
          "discover independent catalog entry");
    // 7.1.9.2. Read the independent entry before adding any other revision.
    using Inventory = std::vector<SchemaLayoutSummary>;
    const auto inventory = std::get<Inventory>(list_schema_layouts(dir,{23,4},1024,1));
    check(inventory.size()==1 && inventory.front().key.layout_id==8 &&
          inventory.front().key.layout_revision==1 && inventory.front().mode==5 &&
          inventory.front().field_count==1,"independent catalog inventory");
    Bytes output(catalog.begin()+140, catalog.end());
    output[18] = std::byte{1};
    output.push_back(std::byte{42});
    // 7.1.9.3. The populated block has the independent descriptor.
    const auto block = std::get<DocumentReader>(DocumentReader::open_memory(output));
    const auto found = std::get<Inventory>(match_schema_layouts(dir,block,1024,1));
    check(found.size()==1 && found[0].key.layout_id==8 && found[0].key.layout_revision==1,
          "reverse lookup ignores validated rows");
    const auto container = std::get<DocumentReader>(DocumentReader::open_memory(catalog));
    check(std::get<DocumentError>(match_schema_layouts(dir,container,1024,1)).code==
          Code::unsupported_feature,"reverse lookup requires schema");
    auto invalid = output;
    invalid[23] = std::byte{1}; // BOOL with invalid payload 42
    const auto broken = std::get<DocumentReader>(DocumentReader::open_memory(invalid));
    check(broken.validate_all() && std::holds_alternative<DocumentError>(
          match_schema_layouts(dir,broken,1024,1)),"reject invalid source row");
    auto input = output;
    input[20] = std::byte{3};
    const auto src = dir / "v3";
    const auto dst = dir / "v4";
    write_file(src, input);
    const auto result = migrate_schema_file(src, dir, {{23,4},8,1}, dst);
    check(std::holds_alternative<SchemaMigrationReport>(result) && read_file(dst) == output &&
          read_file(entry) == catalog && read_file(src) == input, "independent catalog transaction");
    // 7.1.9.4. The exact independent catalog key binds the populated file.
    const std::array files{SchemaBatchFile{dst,{{23,4},8,1}}};
    const auto batch = std::get<SchemaBatch>(SchemaBatch::open(dir,files,{1,output.size(),1}));
    const auto row = std::get<std::optional<SchemaBatchRow>>(batch.locate(0));
    check(row && row->local_row==0 && row->key.layout_id==8 &&
          std::get<std::optional<FieldValue>>(row->record_field(1))->bytes==literal({42}),
          "independent batch row");
    // 7.1.9.5. The independent descriptor ends immediately before UINT 42.
    const auto ranges = std::get<std::vector<SchemaBatchRange>>(batch.plan_range(0,1,1,1));
    check(ranges.size()==1 && ranges[0].offset==25 && ranges[0].length==1 &&
          ranges[0].key.layout_id==8 && ranges[0].key.layout_revision==1 &&
          read_file(dst)[ranges[0].offset]==std::byte{42},"independent batch byte range");
    // 7.1.9.6. Read the literal UINT directly from the retained block.
    const auto page = std::get<SchemaBatchPage>(batch.read_page(0,1,1,1));
    check(page.segments().size()==1 && page.segments()[0].range.key.layout_id==8 &&
          page.segments()[0].range.offset==25 && page.segments()[0].data.read_uint_le(0,1)==42,
          "independent retained batch page");
    // 7.1.9.7. The independent layout binds a single stored field.
    unsigned visits = 0;
    check(!batch.visit_records([&](std::uint64_t global, const SchemaBatchRow& item,
                                   std::span<const RecordFieldExtent> fields) {
        ++visits;
        check(global==0 && item.block_index==0 && item.local_row==0 &&
              item.key.layout_id==8 && item.key.layout_revision==1 && fields.size()==1 &&
              fields[0].storage==RecordStorage::payload && fields[0].offset==25 && fields[0].length==1 &&
              std::get<ByteView>(item.reader.byte_view(fields[0].offset,1)).read_uint_le(0,1)==42,
              "independent visited field");
        return true;
    }) && visits==1,"independent batch scan");
    write_file(dir/"invalid-bool",invalid);
    const std::array damaged{files[0],SchemaBatchFile{dir/"invalid-bool",files[0].key}};
    check(std::get<DocumentError>(SchemaBatch::open(dir,damaged,{2,2*output.size(),2})).code==
          broken.validate_all()->code,"late invalid row fails batch");
    fs::copy_file(entry, dir / "schema-23-4-8-2.ddm");
    const auto mismatch = preview_schema_file(src, dir, {{23,4},8,2});
    check(std::get<DocumentError>(mismatch).code == Code::integrity_failure, "catalog key mismatch");
    const auto head = open_latest_schema_layout(dir,{23,4},8,1024);
    check(std::get<DocumentError>(head).code==Code::integrity_failure,"never mask mismatched head");

    const auto scan = dir/"lookup";
    auto lookup = [&](std::size_t count, ReadLimits limits = {}) {
        return open_latest_schema_layout(scan,{23,4},8,count,catalog.size(),limits);
    };
    check(std::get<DocumentError>(lookup(0)).code==Code::io_error,"missing directory");
    check(fs::create_directory(scan) && !std::get<Match>(lookup(0)),"empty directory");
    check(std::get<DocumentError>(open_latest_schema_layout(scan,{23,4},0,1)).code==
          Code::invalid_structure,"zero layout");
    std::size_t count = 0;
    for (const auto* name : {"schema-23-4-8-0.ddm","schema-23-4-8-010.ddm","schema-23-4-8-+99.ddm",
                             "schema-23-4-8-100.ddm.tmp","schema-23-4-8-1a.ddm","schema-23-4-8-.ddm",
                             "schema-23-4-8-18446744073709551616.ddm","schema-23-4-8-999999999999999999999.ddm",
                             "schema-23-4-80-55.ddm","schema-23-5-8-66.ddm","schema-24-4-8-77.ddm"}) {
        write_file(scan/name,catalog);
        ++count;
    }
    check(!std::get<Match>(lookup(count)),"ignore unrelated or noncanonical names");
    // Derived catalog controls. The fourth UINT starts at 132 and the
    // fixed UINT descriptor width is the final byte.
    auto add = [&](std::uint64_t revision, unsigned width) {
        auto data = catalog;
        for (unsigned i=0; i<8; ++i)
            data[132+i] = static_cast<std::byte>((revision >> (8*i)) & 255u);
        data.back() = static_cast<std::byte>(width);
        write_file(scan/("schema-23-4-8-"+std::to_string(revision)+".ddm"),data);
        ++count;
    };
    add(10,2);
    add(2,1);
    write_file(scan/"schema-23-4-8-1.ddm",literal({0}));
    ++count;
    const auto ten = std::get<Match>(lookup(count));
    check(ten && ten->key.logical.id==23 && ten->key.logical.revision==4 &&
          ten->key.layout_id==8 && ten->key.layout_revision==10 &&
          ten->descriptor.schema_layout()->fields[0].width==2,"numeric ordering and exact bound");
    for (auto n : {std::size_t{0},count-1})
        check(std::get<DocumentError>(lookup(n)).code==Code::resource_limit,"no partial result");
    ReadLimits limits;
    limits.context = OperationContext::create({.max_work=count});
    check(std::get<DocumentError>(lookup(count,limits)).code==Code::resource_limit &&
          !limits.context->usage().live_allocated_bytes,"share scan and open budget");
    limits.context->cancel();
    check(std::get<DocumentError>(lookup(count,limits)).code==Code::cancelled,"cancel lookup");
    check(std::get<DocumentError>(open_latest_schema_layout(scan,{23,4},8,count,catalog.size()-1)).code==
          Code::resource_limit,"short catalog read limit");
    add(UINT64_MAX,4);
    const auto last = std::get<Match>(lookup(count));
    check(last && last->key.layout_revision==UINT64_MAX &&
          last->descriptor.schema_layout()->fields[0].width==4 &&
          ten->descriptor.schema_layout()->fields[0].width==2 && !ten->descriptor.validate_all(),
          "maximum revision and retained earlier descriptor");
    const auto nonregular = dir/"nonregular";
    fs::create_directories(nonregular/"schema-23-4-8-2.ddm");
    fs::copy_file(entry,nonregular/entry.filename());
    check(std::get<DocumentError>(open_latest_schema_layout(nonregular,{23,4},8,2)).code==
          Code::io_error,"reject nonregular head");
#ifndef _WIN32
    fs::create_symlink(entry.filename(),nonregular/"schema-23-4-8-3.ddm");
    check(std::get<DocumentError>(open_latest_schema_layout(nonregular,{23,4},8,3)).code==
          Code::io_error,"reject symlink head");
#endif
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

constexpr MetadataWidths small{1,1,1,1,1};
constexpr MetadataWidths wide{2,2,2,2,2};

void nested(const fs::path& dir) {
    // Lengths of both DECIMAL components, the tuple and its embedded
    // discriminator grow. The numeric payload and sign extension stay put.
    const auto old_tuple = literal({1,7,6,2,42,0,2,255,255});
    const auto new_tuple = literal({1,0,7,0,8,0,2,0,42,0,2,0,255,255});
    const auto old_dynamic = literal({3,42});
    const auto new_dynamic = literal({3,0,42});
    const auto old_map = literal({1,3,1,7,5,1,65});
    const auto new_map = literal({1,0,3,0,1,0,7,5,0,1,0,65});
    const auto old_set = literal({1,3,1,7});
    const auto new_set = literal({1,0,3,0,1,0,7});
    const std::array in{
        SchemaFieldInput{5,Type::tuple,0,true,false,RecordValueInput{Type::tuple,old_tuple}},
        SchemaFieldInput{6,Type::dynamic,0,true,false,RecordValueInput{Type::dynamic,old_dynamic}},
        SchemaFieldInput{7,Type::map,0,true}, SchemaFieldInput{8,Type::set,0,true},
        SchemaFieldInput{9,Type::list,0,true}};
    const std::array out{
        SchemaFieldInput{5,Type::tuple,1,true,false,RecordValueInput{Type::tuple,new_tuple},true},
        SchemaFieldInput{6,Type::dynamic,4,true,false,RecordValueInput{Type::dynamic,new_dynamic}},
        SchemaFieldInput{7,Type::map,1,true,false,{},true}, SchemaFieldInput{8,Type::set,8,true},
        SchemaFieldInput{9,Type::list,8,true}};
    const std::array<std::optional<RecordValueInput>,5> absent{};
    const std::array<std::optional<RecordValueInput>,5> present{
        RecordValueInput{Type::tuple,old_tuple}, RecordValueInput{Type::dynamic,old_dynamic},
        RecordValueInput{Type::map,old_map}, RecordValueInput{Type::set,old_set},
        RecordValueInput{Type::list,old_set}};
    const std::array rows{RecordInput{absent}, RecordInput{present}};
    const auto source = dir / "nested";
    const auto dest = dir / "nested-wide";
    constexpr SchemaCatalogKey choice{{45,2},1,1};
    const auto old = std::get<Bytes>(encode_schema_records({45,1}, in, rows, SchemaLayout::presence, small));
    const auto desc = std::get<Bytes>(encode_schema_records(choice.logical, out, {}, SchemaLayout::hybrid_capacity, wide));
    check(!publish_snapshot(source, old) && !publish_schema_layout(dir, choice, desc), "nested fixtures");
    const auto plan = std::get<SchemaMigrationPlan>(compare_schema_layouts(
        std::get<DocumentReader>(DocumentReader::open_memory(old)),
        std::get<DocumentReader>(DocumentReader::open_memory(desc))));
    check(plan.fields[1].id == 6 && plan.fields[1].default_encoding_changed, "dynamic TYPE width changed");
    const std::array rules{SchemaFieldConstraint{6,true,false}};
    const auto raw = preview_schema_file(source, dir, choice, {.constraints=rules});
    check(std::get<DocumentError>(raw).code == Code::constraint_violation &&
          std::get<DocumentError>(raw).path.logical_index == 0, "raw absence under required constraint");
    const auto result = migrate_schema_file(source, dir, choice, dest,
                                            {.constraints=rules, .resolve_defaults=true});
    const auto& report = std::get<SchemaMigrationReport>(result);
    check(report.missing_cells == 5 && report.missing_with_default == 2 && report.metadata_widths_changed &&
          report.target_layout == SchemaLayout::hybrid_capacity, "resolved hybrid conversion");
    const auto reader = std::get<DocumentReader>(DocumentReader::open_file(dest));
    const auto cell = [&](std::uint64_t row, std::uint64_t id) {
        return std::get<std::optional<FieldValue>>(reader.resolved_record_field(row, id)).value();
    };
    check(!std::get<std::optional<FieldValue>>(reader.record_field(0,5)) &&
          cell(0,5).bytes == new_tuple && cell(1,5).bytes == new_tuple &&
          cell(0,6).type == Type::unsigned_integer && cell(0,6).bytes == literal({42}) &&
          cell(1,7).bytes == new_map && cell(1,8).bytes == new_set && cell(1,9).bytes == new_set,
          "independent widened payloads");
    auto changed = out;
    auto different = new_dynamic;
    different.back() = std::byte{43};
    changed[1].default_value = RecordValueInput{Type::dynamic,different};
    const auto altered = std::get<Bytes>(encode_schema_records(choice.logical, changed, {},
                                                              SchemaLayout::hybrid_capacity, wide));
    const SchemaCatalogKey other{choice.logical,2,1};
    check(!publish_schema_layout(dir, other, altered), "alternative default");
    const auto incompatible = preview_schema_file(source, dir, other);
    check(std::get<DocumentError>(incompatible).field_id == 6, "changed default rejected");
}

void boundaries(const fs::path& dir) {
    const auto src = dir / "zero";
    const auto dst = dir / "empty";
    auto source = original;
    source.resize(30);
    source[18] = std::byte{0};
    write_file(src, source);
    const std::array rule{SchemaFieldConstraint{99,true}};
    const auto unknown = migrate_schema_file(src,dir,key,dst,{.constraints=rule});
    check(std::get<DocumentError>(unknown).field_id == 99 && !fs::exists(dst), "unknown zero-row rule");
    check(std::get<SchemaMigrationReport>(migrate_schema_file(src,dir,key,dst)).rows == 0 &&
          read_file(dst) == descriptor(), "zero rows preserve descriptor");
    auto narrow = descriptor();
    narrow[28] = std::byte{1};
    constexpr SchemaCatalogKey choice{{7,2},19,1};
    check(!publish_schema_layout(dir, choice, narrow), "narrow layout");
    source = original;
    source.back() = std::byte{1}; // UINT 256 in row one
    write_file(src, source);
    const auto denied = preview_schema_file(src,dir,choice);
    const auto& e = std::get<DocumentError>(denied);
    check(e.code == Code::constraint_violation && e.field_id == 4 && e.path.logical_index == 1,
          "lossy integer narrowing");
}

void scale(const fs::path& dir, std::size_t count) {
    const auto src = dir / "many";
    const auto dst = dir / "indexed";
    const auto data = literal({65,66,67});
    const std::array cell{std::optional{RecordValueInput{Type::string,data}}};
    const std::array fields{SchemaFieldInput{1, Type::string,0}};
    const std::vector<RecordInput> rows(count, RecordInput{cell});
    const std::array features{FeatureEnvelope{610,false,literal({42,0,65})}};
    const auto input = std::get<Bytes>(encode_schema_records({81,1}, fields, rows, SchemaLayout::inline_fields,
                                                            wide, 8<<20, features));
    constexpr SchemaCatalogKey choice{{81,2},4,1};
    const auto target = std::get<Bytes>(encode_schema_records(choice.logical, fields, {},
                                                             SchemaLayout::offset_tail, wide));
    check(!publish_snapshot(src,input) && !publish_schema_layout(dir,choice,target), "indexed source");
    auto ctx = OperationContext::create({.max_live_allocated_bytes = 8<<20});
    SchemaMigrationOptions options;
    options.limits.context = ctx;
    options.limits.list_checkpoint_interval = 4;
    options.max_bytes = 4<<20;
    const auto result = migrate_schema_file(src,dir,choice,dst,options);
    const auto& report = std::get<SchemaMigrationReport>(result);
    const auto reader = std::get<DocumentReader>(DocumentReader::open_file(dst));
    const auto usage = ctx->usage();
    check(report.rows == count && report.target_bytes == fs::file_size(dst) && !reader.validate_all() &&
          reader.features().size() == 1 && reader.features()[0].payload == features[0].payload &&
          !usage.live_allocated_bytes && !usage.temp_storage_bytes && usage.peak_allocated_bytes <= (8<<20),
          "indexed rewrite and preserved envelope");
    std::printf("rows=%zu source=%zu target=%zu peak=%zu work=%zu\n", count, input.size(),
                static_cast<std::size_t>(report.target_bytes), static_cast<std::size_t>(usage.peak_allocated_bytes),
                static_cast<std::size_t>(usage.work));
}
} // namespace

int main(int argc, char** argv) {
    baseline();
    comparison();
    check(argc == 2 || argc == 3, "scratch path");
    const fs::path dir(argv[1]);
    check(fs::create_directory(dir), "fresh test directory");
    transaction(dir);
    independent_catalog(dir);
    mixed_batch(dir);
    reverse_catalog(dir);
    catalog_inventory(dir);
    failures(dir);
    nested(dir);
    boundaries(dir);
    const auto count = argc == 3 ? std::stoul(argv[2]) : 128ul;
    check(count > 0 && count <= 16384, "scale rows in 1..16384");
    scale(dir, count);
    capacity_growth(dir);
    fit_files(dir);
    hybrid_fit(dir);
    wide_fit();
    batch_fit(dir);
    fs::remove_all(dir);
}
