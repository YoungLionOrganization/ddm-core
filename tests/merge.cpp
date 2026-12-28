// SPDX-License-Identifier: LGPL-3.0-only
// DDM-07 · 4.3.6.2. No writer is involved in constructing this oracle.
#include "container_examples.hpp"
#include "ddm/writer.hpp"
#include "ddm/merge.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace {
using namespace ddm;
using namespace container_examples;
using Id = std::uint64_t;
using Code = DocumentErrorCode;
namespace fs = std::filesystem;

void check(bool ok, const char* name) {
    if (!ok) {
        std::fprintf(stderr, "merge check failed: %s\n", name);
        std::exit(EXIT_FAILURE);
    }
}

Bytes decoy() {
    auto bytes = target;
    bytes[53] = std::byte{21};
    return bytes;
}

const auto base = join({prefix,literal({1,9,1,1,23,61}),decoy()});
const auto& incoming = expected; // 7 -> 9, age 20
const auto merged = join({prefix,literal({3,9,1,1,33,61, 7,1,1,94,25, 1,1,1,119,61}),
                          decoy(),literal({0x44,0x44,0x4d,0,1,1,1,0,1,1,1,1,1,0,21,0,
                                          1,1,0x15,1,114,1,1,1,1}),target});

DocumentReader child(const DocumentReader& reader, Id id) {
    return std::get<std::optional<DocumentReader>>(reader.section(id)).value();
}

FieldValue field(const DocumentReader& reader, Id id) {
    return std::get<std::optional<FieldValue>>(reader.field(id)).value();
}

Bytes directory(const std::vector<Id>& ids) {
    std::vector<ContainerSection> entries;
    for (Id id : ids) entries.push_back({id,1,true,target});
    return std::get<Bytes>(encode_container(entries));
}

void identity() {
    const auto left = directory({UINT64_MAX,0,7});
    const auto right = directory({7,1,UINT64_MAX,0});
    const auto report = std::get<MergePlan>(plan_container_merge(left,right));
    const std::array<Id,7> ids{UINT64_MAX,0,7,3,1,4,2};
    check(report.collisions == 3 && report.sections.size() == ids.size(), "all original IDs reserved");
    for (std::size_t i=0; i<ids.size(); ++i) {
        const auto& item = report.sections[i];
        check(item.incoming == (i >= 3) && item.result.id == ids[i] &&
              item.result.length == item.original.length, "ordered sections and collision rank");
    }
    const auto permuted = std::get<MergePlan>(plan_container_merge(left,directory({0,UINT64_MAX,7,1})));
    check(permuted.sections[3].result.id == 2 && permuted.sections[4].result.id == 4 &&
          permuted.sections[5].result.id == 3 && permuted.sections[6].result.id == 1, "stable ID allocation");
    const auto strict = plan_container_merge(left,right,{.reject_collisions=true});
    check(std::get<DocumentError>(strict).code == Code::conflict &&
          std::get<DocumentError>(strict).path.section_chain == std::vector<Id>{0}, "strict collision");
    const auto plan = std::get<MergePlan>(plan_container_merge(base,incoming));
    check(plan.base_bytes == 84 && plan.incoming_bytes == 114 && plan.output_bytes == 180 &&
          plan.dependencies.edges == std::vector<SectionEdge>{{7,1}} &&
          plan.sections[2].original.offset == 53 && plan.sections[2].result.offset == 119,
          "independent plan");
}

// ID 1 references itself and 2 twice. The BYTES item is deliberately identical
// to the old reference payload. ID 2 links back to 1.
Bytes cycle(const Bytes& tuple) {
    const auto back = literal({1});
    const std::array a{FieldDefinition{1,"tuple",ValueType::tuple}};
    const std::array b{FieldDefinition{1,"back",ValueType::reference}};
    const std::array first{FieldInput{1,tuple}}, second{FieldInput{1,back}};
    constexpr MetadataWidths widths{1,1,1,1,1};
    const std::array fields{ContainerFieldSection{1,true,a,first,widths},
                            ContainerFieldSection{2,false,b,second,widths}};
    return std::get<Bytes>(encode_container_with_fields({},fields));
}

void widening() {
    std::vector<Id> occupied;
    for (Id id=1; id<=255; ++id) occupied.push_back(id);
    const auto left = directory(occupied);
    const auto tuple = literal({4,21,1,1,21,1,2,21,1,2,6,1,2});
    const auto right = cycle(tuple);
    const auto result = std::get<ContainerMerge>(merge_containers(left,right));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(result.bytes));
    const auto first = child(reader,256);
    const auto second = child(reader,257);
    check(reader.info().id_width == 2 && first.info().ref_width == 2 && second.info().ref_width == 2 &&
          !reader.sections().back().required && result.plan.dependencies.edges ==
          std::vector<SectionEdge>{{256,256},{256,257},{257,256}}, "wider self and cyclic links");
    check(field(first,1).bytes == literal({4,21,2,0,1,21,2,1,1,21,2,1,1,6,1,2}) &&
          field(second,1).bytes == literal({0,1}), "typed tuple extent repair");
    auto full = literal({84});
    for (int i=0; i<84; ++i) {
        full.push_back(std::byte{21});
        full.push_back(std::byte{1});
        full.push_back(std::byte{2});
    }
    check(std::get<DocumentError>(merge_containers(left,cycle(full))).code == Code::invalid_width,
          "widened tuple no longer fits LEN");
    const auto clean = std::get<ContainerMerge>(merge_containers(directory({3}),right,{.reject_collisions=true}));
    check(!clean.plan.collisions && clean.plan.dependencies.edges ==
          std::vector<SectionEdge>{{1,1},{1,2},{2,1}}, "disjoint cyclic graph");
}

void profile_policy() {
    const auto both = std::get<ContainerMerge>(merge_containers(incoming,incoming));
    check(both.plan.dependencies.edges == std::vector<SectionEdge>{{1,2},{7,9}},
          "identical graphs retain separate namespaces");
    const std::array fields{SchemaFieldInput{1,ValueType::unsigned_integer,1}};
    const auto schema = std::get<Bytes>(encode_schema_records(
        {55,2},fields,{},SchemaLayout::presence,{1,1,1,1,1}));
    const auto file = [&](Id id) {
        const std::array list{ContainerSection{id,2,true,schema}};
        return std::get<Bytes>(encode_container(list));
    };
    const auto conflict = merge_containers(incoming,file(9));
    check(std::get<DocumentError>(conflict).code == Code::unsupported_feature,
          "no implicit schema remap");
    const auto clean = std::get<ContainerMerge>(merge_containers(incoming,file(3)));
    check(std::ranges::equal(std::span{clean.bytes}.last(schema.size()),schema),
          "unchanged disjoint schema");
}

void scopes() {
    const std::array nested{ContainerSection{9,20,true,incoming}};
    const auto right = std::get<Bytes>(encode_container(nested));
    const auto result = std::get<ContainerMerge>(merge_containers(base,right));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(result.bytes));
    check(result.plan.dependencies.edges.empty() && std::get<SectionGraph>(child(reader,1).section_dependencies()).edges ==
          std::vector<SectionEdge>{{7,9}} && std::ranges::equal(std::span{result.bytes}.last(incoming.size()),incoming),
          "nested namespace survives outer rename");
    auto bad = incoming;
    bad[28] = std::byte{1};
    check(std::holds_alternative<DocumentError>(merge_containers(base,bad)), "bad child");
    bad = incoming;
    bad[23] = std::byte{8};
    check(std::get<DocumentError>(merge_containers(base,bad)).code == Code::invalid_structure,
          "base cannot repair missing incoming target");
    check(std::get<DocumentError>(merge_containers(base,source)).code == Code::unsupported_feature,
          "opaque section");
    check(std::get<DocumentError>(merge_containers(target,incoming)).code == Code::invalid_structure,
          "non-container");
    auto encrypted = base;
    encrypted[20] = std::byte{3};
    bool called = false;
    MergeOptions options;
    options.limits.section_key = [&](Id) { called = true; return Aes256Key{}; };
    check(std::get<DocumentError>(merge_containers(base,encrypted,options)).code == Code::unsupported_feature &&
          !called, "no key lookup");
    const std::array entries{ContainerSection{9,1,true,target}};
    const std::array features{FeatureEnvelope{600,false,literal({42})}};
    const auto extended = std::get<Bytes>(encode_container(entries,4096,{},features));
    check(std::get<DocumentError>(merge_containers(base,extended)).code == Code::unsupported_feature,
          "no implicit feature merge");
    const auto opaque = cycle(literal({1,26,1,9}));
    check(std::get<DocumentError>(merge_containers(directory({1}),opaque)).code == Code::unsupported_feature,
          "opaque typed value during ID rewrite");
}

void verify(const Bytes& bytes) {
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    check(!reader.validate_all() && field(child(reader,9),2).bytes == literal({21}), "base value");
    auto link = child(reader,7);
    auto resolved = std::get<DocumentReader>(link.resolve_reference(field(link,1)));
    check(field(resolved,2).bytes == literal({20}), "reference stays in incoming namespace");
}

void publication(const fs::path& dir) {
    const auto dst = dir / "result.ddm";
    auto left = base, right = incoming;
    check(fs::create_directory(dir), "fresh scratch");
    check(std::get<MergePlan>(plan_container_merge(left,right)).output_bytes == 180 && fs::is_empty(dir),
          "preview does not publish");
    const auto deny = [&](MergeOptions options, Code code) {
        const auto result = publish_container_merge(dst,left,right,options);
        check(std::get<DocumentError>(result).code == code && fs::is_empty(dir), "clean rejection");
        if (const auto& ctx = options.limits.context)
            check(!ctx->usage().live_allocated_bytes && !ctx->usage().temp_storage_bytes, "release failure leases");
    };
    right[23] = std::byte{8};
    deny({},Code::invalid_structure);
    right = incoming;
    deny({.reject_collisions=true},Code::conflict);
    deny({.max_references=0},Code::resource_limit);
    deny({.max_staging_bytes=1},Code::resource_limit);
    deny({.max_output_bytes=179},Code::resource_limit);
    deny({.limits={.context=OperationContext::create({.max_work=1})}},Code::resource_limit);
    deny({.limits={.context=OperationContext::create({.max_reference_steps=1})}},Code::resource_limit);
    deny({.limits={.context=OperationContext::create({.max_temp_storage_bytes=179})}},Code::resource_limit);
    auto ctx = OperationContext::create();
    MergeOptions cancellation;
    cancellation.limits.context = ctx;
    cancellation.limits.trace_read = [&](auto, auto) {
        if (ctx->usage().temp_storage_bytes) ctx->cancel();
    };
    deny(cancellation,Code::cancelled);
    check(ctx->usage().peak_temp_storage_bytes == 180, "cancel staged verification");
    ctx = OperationContext::create({.max_temp_storage_bytes=180});
    {
        auto report = std::get<MergePlan>(publish_container_merge(
            dst,left,right,{.limits={.context=ctx},.max_references=1,.max_output_bytes=180}));
        check(ctx->usage().live_allocated_bytes >= 3*sizeof(MergedSection)+sizeof(SectionEdge) &&
              report.output_bytes == merged.size(), "retained plan storage");
    }
    check(!ctx->usage().live_allocated_bytes && !ctx->usage().temp_storage_bytes, "report cleanup");
    check(std::get<DocumentError>(publish_container_merge(dst,left,left)).code == Code::destination_exists,
          "preserve existing destination");
    std::ifstream in(dst,std::ios::binary);
    Bytes stored(180);
    check(in.read(reinterpret_cast<char*>(stored.data()),180) && in.peek()==EOF && stored==merged &&
          left==base && right==incoming, "exact published bytes and immutable inputs");
    in.close();
    verify(stored);
    check(fs::remove(dst) && fs::remove(dir), "no other files");
}

void scale(std::size_t n) {
    check(n > 0 && n <= 8192, "range");
    std::vector<Id> ids;
    for (std::size_t i=0; i<n; ++i) ids.push_back(i+1);
    const auto input = directory(ids);
    auto ctx = OperationContext::create({.max_live_allocated_bytes=32<<20});
    {
        const auto result = std::get<ContainerMerge>(merge_containers(input,input,{.limits={.context=ctx}}));
        const auto& plan = result.plan;
        check(plan.collisions == n && plan.sections.size() == n*2 &&
              plan.sections.back().result.id == n*2, "no coalescing identical inputs");
        auto usage = ctx->usage();
        std::printf("sections=%zu collisions=%zu each=%zu output=%zu peak=%zu work=%zu\n",
                    plan.sections.size(),plan.collisions,input.size(),result.bytes.size(),
                    static_cast<std::size_t>(usage.peak_allocated_bytes),static_cast<std::size_t>(usage.work));
    }
    check(!ctx->usage().live_allocated_bytes, "free large candidate");
}
}

int main(int argc, char** argv) {
    verify(merged);
    auto result = std::get<ContainerMerge>(merge_containers(base,incoming));
    check(result.bytes == merged, "independent 180-byte export");
    verify(result.bytes);
    identity();
    widening();
    scopes();
    profile_policy();
    check(argc >= 2, "scratch path");
    publication(argv[1]);
    scale(argc==3 ? std::stoul(argv[2]) : 64ul);
    auto wrong = merged;
    wrong[118] = std::byte{9};
    const auto reader = std::get<ddm::DocumentReader>(ddm::DocumentReader::open_memory(wrong));
    check(!reader.validate_all() && field(child(reader,9),2).bytes != field(child(reader,1),2).bytes,
          "structural validation alone accepts a misdirected link");
}
