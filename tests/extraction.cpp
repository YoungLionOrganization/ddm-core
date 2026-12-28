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
    check(argc >= 2, "test directory");
    publication(argv[1]);
}
