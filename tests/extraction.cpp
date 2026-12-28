// SPDX-License-Identifier: LGPL-3.0-only
// DDM-06, 4.3.5 and 4.3.6. Independent byte expectations.
#include "ddm/document.hpp"
#include "ddm/extraction.hpp"
#include "ddm/writer.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace {
using namespace ddm;
using Id = std::uint64_t;
using Bytes = std::vector<std::byte>;
using Code = DocumentErrorCode;
namespace fs = std::filesystem;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "extraction check failed: %s\n", what);
        std::exit(EXIT_FAILURE);
    }
}

Bytes literal(std::initializer_list<unsigned char> values) {
    Bytes result;
    for (auto b : values) result.push_back(std::byte{b});
    return result;
}

// ddm-conformance 8821845, standard-field.md, STD-FIELD-001.
const Bytes target = literal({
    0x44,0x44,0x4d,0,1,0,1,0,1,1,2,1,2,0,42,0,3,0,
    1,5,4,0,110,97,109,101,2,3,3,0,97,103,101,3,5,5,0,115,99,111,112,101,
    3,0,1,3,0,65,108,105,2,1,0,20,3,4,0,114,101,97,100});
const Bytes link_child = literal({
    0x44,0x44,0x4d,0,1,1,1,0,1,1,1,1,1,0,21,0,1,1,0x15,1,114,1,1,1,9});
const Bytes prefix = literal({0x44,0x44,0x4d,0,1,1,0x14,0,1,1,1,1,1,0,17,0,0});

Bytes join(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
}
const Bytes source = join({prefix, literal({3,7,1,1,33,25, 4,255,0,58,1, 9,1,1,59,61}),
                           link_child,literal({0xab}),target});
const Bytes expected = join({prefix, literal({2,7,1,1,28,25, 9,1,1,53,61}),link_child,target});
constexpr std::array<Id,1> roots{7};
// Repeated nested 7 -> 265, self loop, back edge and a shared target.
// Inner section 7 -> 9 belongs to a separate scope.
Bytes cycles() {
    const auto tuple = literal({3,21,2,9,1,21,2,9,1,21,2,7,0});
    const auto back = literal({7,0});
    const std::array tuple_def{FieldDefinition{1,"items",ValueType::tuple}};
    const std::array ref_def{FieldDefinition{1,"next",ValueType::reference}};
    const std::array items{FieldInput{1,tuple}};
    const std::array next{FieldInput{1,back}};
    constexpr MetadataWidths widths{1,1,1,2,1};
    const std::array children{ContainerFieldSection{7,true,tuple_def,items,widths},
                              ContainerFieldSection{265,false,ref_def,next,widths},
                              ContainerFieldSection{8,true,ref_def,next,widths}};
    const std::array nested{ContainerSection{9,20,true,expected}};
    return std::get<Bytes>(encode_container_with_fields(nested,children));
}

void scopes() {
    const auto bytes = cycles();
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    const auto all = std::get<SectionGraph>(reader.section_dependencies(5));
    check(all.edges == std::vector<SectionEdge>{{7,7},{7,265},{8,7},{265,7}}, "scoped unique edges");
    check(std::get<DocumentError>(reader.section_dependencies(4)).code == Code::resource_limit,
          "cap before deduplication");
    check(!reader.validate_all(), "ordinary validation after graph failure");
    auto nested = std::get<std::optional<DocumentReader>>(reader.section(9)).value();
    check(std::get<SectionGraph>(nested.section_dependencies()).edges ==
          std::vector<SectionEdge>{{7,9}}, "separate inner graph");
    for (auto id : {4,6}) {
        auto bad = source;
        bad[57] = static_cast<std::byte>(id);
        auto invalid = std::get<DocumentReader>(DocumentReader::open_memory(bad));
        const auto error = std::get<DocumentError>(invalid.section_dependencies());
        check(error.code == (id == 4 ? Code::unsupported_feature : Code::invalid_structure) &&
              error.path.section_chain == std::vector<Id>{7}, "unknown or missing target");
    }
}

void extraction() {
    const auto result = std::get<ContainerExtraction>(extract_container(source,roots));
    check(result.bytes == expected, "independent 114-byte export");
    const auto plan = std::get<ExtractionPlan>(plan_container_extraction(source,roots));
    check(plan.source_bytes == 120 && plan.output_bytes == 114 && plan.sections.size() == 2 &&
          plan.sections[0].requested && !plan.sections[1].requested &&
          plan.sections[1].original.offset == 59 && plan.sections[1].offset == 53 &&
          plan.dependencies.edges == std::vector<SectionEdge>{{7,9}}, "plan extents and identity");
    const auto strict = plan_container_extraction(source,roots,{.require_complete=true});
    check(std::get<DocumentError>(strict).code == Code::constraint_violation &&
          std::get<DocumentError>(strict).path.section_chain == std::vector<Id>{9}, "missing strict target");
    const std::array<Id,2> reversed{9,7};
    check(std::get<ContainerExtraction>(extract_container(source,reversed,{.require_complete=true})).bytes ==
          expected, "strict complete preserves directory order");
    const auto bytes = cycles();
    const auto cycle = std::get<ContainerExtraction>(extract_container(bytes,roots));
    check(cycle.plan.sections.size() == 2 && cycle.plan.dependencies.edges ==
          std::vector<SectionEdge>{{7,7},{7,265},{265,7}}, "exclude inbound-only and nested scopes");
}

void publication(const fs::path& dir) {
    const auto path = dir / "export.ddm";
    auto input = source;
    check(fs::create_directory(dir), "fresh directory");
    check(std::get<ExtractionPlan>(plan_container_extraction(input,roots)).output_bytes == 114 &&
          fs::is_empty(dir), "preview leaves directory empty");
    const auto fail = [&](ExtractionOptions options, Code code) {
        auto result = publish_container_extraction(path,input,roots,options);
        check(std::get<DocumentError>(result).code == code && fs::is_empty(dir), "failure leaves no files");
        if (const auto& ctx = options.limits.context)
            check(!ctx->usage().live_allocated_bytes && !ctx->usage().temp_storage_bytes, "release on failure");
    };
    input.back() = std::byte{255};
    fail({},Code::invalid_utf8);
    input = source;
    fail({.require_complete=true},Code::constraint_violation);
    fail({.max_output_bytes=113},Code::resource_limit);
    fail({.limits={.context=OperationContext::create({.max_work=1})}},Code::resource_limit);
    fail({.limits={.context=OperationContext::create({.max_reference_steps=0})}},Code::resource_limit);
    fail({.limits={.context=OperationContext::create({.max_live_allocated_bytes=1})}},Code::resource_limit);
    fail({.limits={.context=OperationContext::create({.max_temp_storage_bytes=113})}},Code::resource_limit);
    auto ctx = OperationContext::create();
    ExtractionOptions options;
    options.limits.context = ctx;
    options.limits.trace_read = [&](auto, auto) {
        if (ctx->usage().temp_storage_bytes) ctx->cancel();
    };
    fail(options, Code::cancelled);
    check(ctx->usage().peak_temp_storage_bytes == 114, "cancel during staging");
    ctx = OperationContext::create({.max_temp_storage_bytes=114});
    {
        const auto report = std::get<ExtractionPlan>(publish_container_extraction(
            path,input,roots,{.limits={.context=ctx},.max_references=1,.max_output_bytes=114}));
        check(report.output_bytes == 114 && ctx->usage().live_allocated_bytes >=
              report.sections.size()*sizeof(SectionRelocation) + sizeof(SectionEdge), "charged retained plan");
    }
    check(!ctx->usage().live_allocated_bytes && !ctx->usage().temp_storage_bytes, "release report");
    constexpr std::array<Id,1> other{4};
    check(std::get<DocumentError>(publish_container_extraction(path,input,other)).code ==
          Code::destination_exists, "no replacement");
    std::ifstream in(path,std::ios::binary);
    Bytes bytes(114);
    check(in.read(reinterpret_cast<char*>(bytes.data()),114) && in.peek() == EOF && bytes == expected &&
          input == source && std::distance(fs::directory_iterator(dir),fs::directory_iterator{}) == 1,
          "exact output, preserved source and no residue");
    in.close();
    check(fs::remove(path) && fs::remove(dir), "clean test files");
}
void boundaries() {
    constexpr std::array<Id,2> repeat{7,7};
    constexpr std::array<Id,1> absent{17}, opaque{4}, last{9};
    const auto invalid = [](const Bytes& bytes, std::span<const Id> ids, Code reason = Code::invalid_structure) {
        check(std::get<DocumentError>(extract_container(bytes, ids)).code == reason, "invalid request");
    };
    invalid(source,{});
    invalid(source,repeat);
    invalid(source,absent);
    invalid(target,roots);
    auto bad = source;
    bad[23] = std::byte{7};
    invalid(bad,roots);
    bad = source;
    bad[26] = std::byte{57};
    invalid(bad,roots);
    bad = source;
    bad[25] = std::byte{1};
    invalid(bad,roots,Code::unsupported_feature);
    bad = source;
    bad[57] = std::byte{42};
    invalid(bad,last);
    bad = source;
    bad[20] = std::byte{3};
    invalid(bad,last); // Too short even for the encryption envelope.
    // Independent container-encrypted.md fixture.
    bad = literal({
        0x44,0x44,0x4D,0x00,0x01,0x01,0x14,0x00,0x01,0x01,0x01,0x01,0x01,0x00,
        0x11,0x00,0x00,0x01,0x07,0x01,0x03,0x17,0x36,0x09,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0xA3,0x55,0x7F,0x8E,0xA4,0xD3,0x05,0x28,0x3E,0x64,0x1E,0x38,0xE1,
        0xD4,0xC8,0x14,0x8A,0xE3,0x0D,0x3D,0x4C,0x60,0x6A,0x6E,0x06,0x4F,0xC4,
        0xD2,0xBB,0xF3,0x8C,0x18,0x72,0x60,
    });
    bool key_requested = false;
    ExtractionOptions options;
    options.limits.section_key = [&](Id) { key_requested = true; return Aes256Key{}; };
    check(std::get<DocumentError>(extract_container(bad,roots,options)).code == Code::unsupported_feature &&
          !key_requested, "reject encrypted directory without key lookup");
    const auto raw = std::get<ContainerExtraction>(extract_container(source,opaque));
    check(raw.bytes == join({prefix,literal({1,4,255,0,23,1,0xab})}) && raw.plan.dependencies.edges.empty(),
          "opaque optional section");
    const auto nested = cycles();
    const auto copy = std::get<ContainerExtraction>(extract_container(nested,last));
    check(copy.plan.sections.size() == 1 && copy.plan.dependencies.edges.empty() &&
          std::ranges::equal(std::span{copy.bytes}.last(expected.size()),expected), "whole inner container");
}

void mixed() {
    const auto age = literal({20});
    const std::array fields{SchemaFieldInput{1,ValueType::unsigned_integer,1,true,false,
                                             RecordValueInput{ValueType::unsigned_integer,age}}};
    const std::array<std::optional<RecordValueInput>,1> missing{};
    const std::array records{RecordInput{missing}};
    const auto schema = std::get<Bytes>(encode_schema_records(
        {55,2},fields,records,SchemaLayout::presence,{1,1,1,1,1}));
    const std::array sections{ContainerSection{9,2,false,schema},ContainerSection{8,1,true,target},
                              ContainerSection{7,1,true,link_child}};
    const std::array features{FeatureEnvelope{610,false,literal({0,66,0})}};
    const auto input = std::get<Bytes>(encode_container(sections,4096,{},features));
    const auto result = std::get<ContainerExtraction>(extract_container(input,roots));
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(result.bytes));
    check(reader.sections().size() == 2 && !reader.sections().front().required &&
          reader.features().size() == 1 && reader.features()[0].payload == features[0].payload, "retain metadata");
    auto child = std::get<std::optional<DocumentReader>>(reader.section(7)).value();
    auto ref = std::get<std::optional<FieldValue>>(child.field(1)).value();
    auto resolved = std::get<DocumentReader>(child.resolve_reference(ref));
    check(resolved.profile() == Profile::schema &&
          !std::get<std::optional<FieldValue>>(resolved.record_field(0,1)) &&
          std::get<std::optional<FieldValue>>(resolved.resolved_record_field(0,1))->bytes == age,
          "schema target with raw absence and default");
}

void chain(std::size_t count) {
    check(count >= 2 && count <= 16384, "chain size");
    const std::array defs{FieldDefinition{1,"next",ValueType::reference}};
    std::vector<std::array<std::byte,2>> refs(count);
    std::vector<FieldInput> values(count);
    std::vector<ContainerFieldSection> children;
    for (std::size_t i = 1; i < count; ++i) {
        refs[i] = {static_cast<std::byte>((i+1)&255),static_cast<std::byte>((i+1)>>8)};
        values[i] = FieldInput{1,refs[i]};
        children.push_back({i,true,defs,std::span{values}.subspan(i,1),{1,1,1,2,1}});
    }
    const std::array leaves{ContainerSection{count,1,true,target}, ContainerSection{0,1,false,target}};
    const auto bytes = std::get<Bytes>(encode_container_with_fields(leaves,children));
    constexpr std::array<Id,1> start{1};
    auto ctx = OperationContext::create({.max_live_allocated_bytes=32<<20});
    {
        const auto result = std::get<ContainerExtraction>(extract_container(
            bytes,start,{.limits={.context=ctx},.max_references=count-1}));
        const auto& plan = result.plan;
        check(plan.sections.size() == count && plan.dependencies.edges.size() == count-1 &&
              plan.sections.front().original.id == count && plan.sections[1].requested &&
              plan.output_bytes < plan.source_bytes, "long transitive chain");
        const auto usage = ctx->usage();
        std::printf("sections=%zu edges=%zu source=%zu output=%zu work=%zu peak=%zu\n", count,
                    plan.dependencies.edges.size(),bytes.size(),result.bytes.size(),
                    static_cast<std::size_t>(usage.work),static_cast<std::size_t>(usage.peak_allocated_bytes));
    }
    check(!ctx->usage().live_allocated_bytes, "release chain allocation");
}
void graph() {
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(source));
    auto graph = std::get<SectionGraph>(reader.section_dependencies());
    check(graph.edges == std::vector<SectionEdge>{{7,9}}, "direct edge");
    check(std::get<DocumentError>(reader.section_dependencies(0)).code == Code::resource_limit, "edge limit");
}
void baseline() {
    for (const auto* input : {&source,&expected}) {
        auto reader = std::get<DocumentReader>(DocumentReader::open_memory(*input));
        check(!reader.validate_all(), "valid parent");
        auto child = std::get<std::optional<DocumentReader>>(reader.section(7)).value();
        auto ref = std::get<std::optional<FieldValue>>(child.field(1)).value();
        auto resolved = std::get<DocumentReader>(child.resolve_reference(ref));
        check(std::get<std::optional<FieldValue>>(resolved.field(2))->bytes == literal({20}), "target age");
    }
    const auto alone = join({prefix,literal({1,7,1,1,23,25}),link_child});
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(alone));
    auto error = reader.validate_all();
    check(error && error->code == Code::invalid_structure &&
          error->path.section_chain == std::vector<Id>{7}, "dangling without dependency");
}
}
int main(int argc, char** argv) {
    baseline();
    graph();
    scopes();
    extraction();
    boundaries();
    mixed();
    chain(argc == 3 ? std::stoul(argv[2]) : 128ul);
    check(argc >= 2, "test directory");
    publication(argv[1]);
}
