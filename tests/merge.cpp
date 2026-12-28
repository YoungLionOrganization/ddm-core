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
}

int main() {
    verify(merged);
    auto result = std::get<ContainerMerge>(merge_containers(base,incoming));
    check(result.bytes == merged, "independent 180-byte export");
    verify(result.bytes);
    identity();
    widening();
    scopes();
    auto wrong = merged;
    wrong[118] = std::byte{9};
    const auto reader = std::get<ddm::DocumentReader>(ddm::DocumentReader::open_memory(wrong));
    check(!reader.validate_all() && field(child(reader,9),2).bytes != field(child(reader,1),2).bytes,
          "structural validation alone accepts a misdirected link");
}
