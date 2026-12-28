// SPDX-License-Identifier: LGPL-3.0-only
// DDM-08 · 4.3.6.4. Independent ContainerDDM 1.1 relocation expectations.
#include "container_examples.hpp"
#include "ddm/extraction.hpp"
#include "ddm/merge.hpp"
#include "ddm/writer.hpp"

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

void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "relocation check failed: %s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

// ddm-conformance 8821845 container-encrypted.md. The fixed key and nonce
// belong only to this independent input. No encryption uses a fixed nonce.
const Bytes envelope = literal({
    9,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,
    0xa3,0x55,0x7f,0x8e,0xa4,0xd3,0x05,0x28,0x3e,0x64,0x1e,0x38,0xe1,0xd4,0xc8,0x14,
    0x8a,0xe3,0x0d,0x3d,0x4c,0x60,0x6a,0x6e,0x06,0x4f,0xc4,0xd2,0xbb,0xf3,0x8c,0x18,0x72,0x60});
const Bytes single = join({prefix,literal({1,7,1,3,23,54}),envelope});
const Bytes plain = join({prefix,literal({1,9,1,1,23,61}),target});
const Bytes pair_bytes = join({prefix,literal({2,9,1,1,28,61,7,1,3,89,54}),target,envelope});
constexpr std::array<Id,1> roots{7};

std::optional<Aes256Key> resolve(Id id) {
    return id == 9 ? std::optional{Aes256Key{}} : std::nullopt;
}

constexpr auto policy = SectionRelocationPolicy::preserve_authenticated;

void relocation() {
    ExtractionOptions take;
    take.relocation = policy;
    MergeOptions combine;
    combine.relocation = policy;
    const auto missing = aes_gcm_available() ? Code::key_unavailable : Code::provider_unavailable;
    check(std::get<DocumentError>(plan_container_extraction(pair_bytes,roots,take)).code == missing &&
          std::get<DocumentError>(plan_container_merge(plain,single,combine)).code == missing,
          "missing provider or key");
    take.limits.section_key = resolve;
    combine.limits.section_key = resolve;
    auto unknown = single;
    unknown[19] = std::byte{255};
    unknown[20] = std::byte{2};
    check(std::get<DocumentError>(extract_container(unknown,roots,take)).code == Code::unsupported_feature,
          "no opaque encrypted relocation");
    bool requested = false;
    auto collision = combine;
    collision.limits.section_key = [&](Id id) { requested = true; return resolve(id); };
    check(std::get<DocumentError>(merge_containers(single,single,collision)).code == Code::conflict &&
          !requested, "no encrypted rename");
    if (!aes_gcm_available()) {
        check(std::get<DocumentError>(merge_containers(plain,single,combine)).code == Code::provider_unavailable,
              "provider gate with resolver");
        return;
    }
    const auto extracted = std::get<ContainerExtraction>(extract_container(pair_bytes,roots,take));
    check(extracted.bytes == single && extracted.plan.sections[0].original.offset == 89 &&
          extracted.plan.sections[0].offset == 23, "exact independent extraction");
    const auto merged = std::get<ContainerMerge>(merge_containers(plain,single,combine));
    check(merged.bytes == pair_bytes && merged.plan.sections[1].original.offset == 23 &&
          merged.plan.sections[1].result.offset == 89 && merged.plan.sections[1].result.encrypted,
          "exact independent merge");
    const auto reverse = std::get<ContainerMerge>(merge_containers(single,plain,combine));
    check(reverse.bytes == join({prefix,literal({2,7,1,3,28,54,9,1,1,82,61}),envelope,target}),
          "encrypted base preserved");
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(merged.bytes,combine.limits));
    auto empty = std::get<std::optional<DocumentReader>>(reader.section(7));
    check(empty && !empty->info().entry_count && !reader.validate_all(), "reopened authenticated child");
}
void rejections() {
    ExtractionOptions take;
    take.relocation = policy;
    take.limits.section_key = resolve;
    MergeOptions combine;
    combine.relocation = policy;
    combine.limits.section_key = resolve;
    auto short_envelope = single;
    short_envelope.resize(23+36);
    short_envelope[22] = std::byte{36};
    check(std::get<DocumentError>(extract_container(short_envelope,roots,take)).code ==
          Code::invalid_structure, "empty ciphertext");
    if (!aes_gcm_available()) return;
    constexpr std::array<Id,1> only_plain{9};
    // Unknown key, changed ID, profile, required flag, nonce, tag or ciphertext.
    for (std::size_t position : std::array<std::size_t,7>{89,23,24,25,97,109,142}) {
        auto bytes = pair_bytes;
        bytes[position] ^= position == 24 ? std::byte{3} : std::byte{1};
        const auto reason = position == 89 ? Code::key_unavailable : Code::integrity_failure;
        const auto id = position == 23 ? Id{6} : Id{7};
        const auto result = plan_container_extraction(bytes,only_plain,take);
        const auto& e = std::get<DocumentError>(result);
        check(e.code == reason && e.offset == 89 && e.path.section_chain == std::vector<Id>{id},
              "validate omitted encrypted source with stored offset");
        const auto other = join({prefix,literal({1,8,1,1,23,61}),target});
        const auto m = std::get<DocumentError>(merge_containers(other,bytes,combine));
        check(m.code == reason && m.offset == 89, "invalid incoming authentication");
    }
    take.limits.section_key = [](Id) { return std::optional<Aes256Key>{}; };
    check(std::get<DocumentError>(extract_container(single,roots,take)).code == Code::key_unavailable,
          "resolver refuses");
    take.limits.section_key = resolve;
    take.limits.max_value_bytes = 17;
    check(std::get<DocumentError>(extract_container(single,roots,take)).code == Code::resource_limit,
          "bounded authenticated child");
}

std::optional<Aes256Key> chain_key(Id id) {
    if (id != 11 && id != 12) return std::nullopt;
    Aes256Key key{};
    key.front() = static_cast<std::byte>(id);
    return key;
}

Bytes seal(Id id, Id key_id, const Bytes& child) {
    return std::get<Bytes>(encode_encrypted_section({id,1,true,child},key_id,chain_key(key_id).value()));
}

DocumentReader follow(const DocumentReader& child) {
    auto ref = std::get<std::optional<FieldValue>>(child.field(1)).value();
    return std::get<DocumentReader>(child.resolve_reference(ref));
}

void dependencies() {
    auto link = link_child;
    link.back() = std::byte{10};
    const auto root = seal(7,11,link_child);
    const auto next = seal(9,12,link);
    const auto leaf = seal(10,11,target);
    const std::array entries{ContainerSection{8,1,true,target},ContainerSection{7,1,true,root,true},
                             ContainerSection{9,1,true,next,true},ContainerSection{10,1,true,leaf,true}};
    ExtractionOptions take;
    take.relocation = policy;
    take.limits.section_key = chain_key;
    const auto bytes = std::get<Bytes>(encode_container(entries,4096,take.limits));
    take.require_complete = true;
    const auto strict = std::get<DocumentError>(extract_container(bytes,roots,take));
    check(strict.code == Code::constraint_violation && strict.path.section_chain == std::vector<Id>{9},
          "strict selection after authentication");
    take.require_complete = false;
    take.max_references = 1;
    check(std::get<DocumentError>(extract_container(bytes,roots,take)).code == Code::resource_limit,
          "reference cap on decrypted edges");
    take.max_references = 2;
    const auto subset = std::get<ContainerExtraction>(extract_container(bytes,roots,take));
    check(subset.plan.sections.size() == 3 && subset.plan.dependencies.edges ==
          std::vector<SectionEdge>{{7,9},{9,10}}, "transitive encrypted graph");
    for (const auto& item : subset.plan.sections) {
        const auto& entry = item.original;
        check(entry.encrypted && item.offset < entry.offset &&
              std::ranges::equal(std::span{bytes}.subspan(entry.offset,entry.length),
                                 std::span{subset.bytes}.subspan(item.offset,entry.length)),
              "stored envelope preserved");
    }
    // With two 61-byte leading sections the final stored offset is 297.
    const std::array left{ContainerSection{300,1,true,target},ContainerSection{301,1,true,target}};
    const auto other = std::get<Bytes>(encode_container(left));
    MergeOptions combine;
    combine.relocation = policy;
    combine.limits.section_key = chain_key;
    const auto merged = std::get<ContainerMerge>(merge_containers(other,subset.bytes,combine));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(merged.bytes,combine.limits));
    const auto first = std::get<std::optional<DocumentReader>>(reader.section(7)).value();
    const auto last = follow(follow(first));
    check(reader.info().id_width == 2 && reader.info().offset_width == 2 && reader.sections().back().offset == 297 &&
          merged.plan.dependencies.edges == subset.plan.dependencies.edges &&
          std::get<std::optional<FieldValue>>(last.field(2))->bytes == literal({20}),
          "resolvable encrypted graph after growth");
}

void scale(std::size_t count) {
    check(count && count <= 4096, "scale count");
    std::vector<Bytes> payloads;
    std::vector<ContainerSection> entries;
    std::vector<Id> selected;
    payloads.reserve(count);
    entries.push_back({0,1,true,target});
    for (std::size_t i=1; i<=count; ++i) {
        auto& bytes = payloads.emplace_back(seal(i,11+i%2,target));
        entries.push_back({i,1,true,bytes,true});
        selected.push_back(i);
    }
    ExtractionOptions options;
    options.relocation = policy;
    options.limits.section_key = chain_key;
    const auto input = std::get<Bytes>(encode_container(entries,1<<20,options.limits));
    const auto ctx = OperationContext::create({.max_live_allocated_bytes=16<<20});
    options.limits.context = ctx;
    {
        const auto result = std::get<ContainerExtraction>(extract_container(input,selected,options));
        const auto usage = ctx->usage();
        check(result.plan.sections.size() == count && result.bytes.size() < input.size() &&
              usage.live_allocated_bytes >= result.bytes.size(), "charged encrypted output");
        std::printf("sections=%zu input=%zu output=%zu peak=%zu work=%zu\n",count,input.size(),
                    result.bytes.size(),static_cast<std::size_t>(usage.peak_allocated_bytes),
                    static_cast<std::size_t>(usage.work));
    }
    check(!ctx->usage().live_allocated_bytes, "released authenticated allocations");
}

void verify_disk(const fs::path& path, const Bytes& expected_bytes) {
    std::ifstream file(path,std::ios::binary);
    Bytes actual(expected_bytes.size());
    check(file.read(reinterpret_cast<char*>(actual.data()),static_cast<std::streamsize>(actual.size())) &&
          file.peek()==EOF && actual==expected_bytes, "exact stored result");
    ReadLimits limits;
    limits.section_key = resolve;
    const auto reader = std::get<DocumentReader>(DocumentReader::open_file(path,limits));
    check(!reader.validate_all() && !std::get<std::optional<DocumentReader>>(reader.section(7))->info().entry_count,
          "authenticate published result");
}

void publication(const fs::path& dir) {
    check(fs::create_directory(dir), "fresh test path");
    const auto path = dir / "subset.ddm";
    const auto merged = dir / "merged.ddm";
    ExtractionOptions take;
    take.relocation = policy;
    take.limits.section_key = resolve;
    MergeOptions combine;
    combine.relocation = policy;
    combine.limits.section_key = resolve;
    if (!aes_gcm_available()) {
        check(std::get<DocumentError>(publish_container_extraction(path,pair_bytes,roots,take)).code ==
              Code::provider_unavailable &&
              std::get<DocumentError>(publish_container_merge(merged,plain,single,combine)).code ==
              Code::provider_unavailable && fs::remove(dir), "no output without provider");
        return;
    }
    auto input = pair_bytes;
    check(std::get<ExtractionPlan>(plan_container_extraction(input,roots,take)).output_bytes == 77 &&
          std::get<MergePlan>(plan_container_merge(plain,single,combine)).output_bytes == 143 &&
          fs::is_empty(dir), "preview without staging");
    const auto deny = [&](Code reason) {
        const auto result = publish_container_extraction(path,input,roots,take);
        check(std::get<DocumentError>(result).code == reason && fs::is_empty(dir), "no subset residue");
        if (const auto& ctx = take.limits.context)
            check(!ctx->usage().live_allocated_bytes && !ctx->usage().temp_storage_bytes, "release subset charges");
    };
    input.back() ^= std::byte{1};
    deny(Code::integrity_failure);
    input = pair_bytes;
    take.max_output_bytes = 76;
    deny(Code::resource_limit);
    take.max_output_bytes = 77;
    take.limits.context = OperationContext::create({.max_live_allocated_bytes=1});
    deny(Code::resource_limit);
    take.limits.context = OperationContext::create({.max_temp_storage_bytes=76});
    deny(Code::resource_limit);
    const auto interrupted = OperationContext::create();
    take.limits.context = interrupted;
    take.limits.trace_read = [&](auto,auto) {
        if (interrupted->usage().temp_storage_bytes) interrupted->cancel();
    };
    deny(Code::cancelled);
    check(interrupted->usage().peak_temp_storage_bytes == 77, "canceled during staged validation");
    take.limits.trace_read = {};
    take.limits.context = OperationContext::create({.max_temp_storage_bytes=77});

    const auto ctx = OperationContext::create({.max_temp_storage_bytes=143});
    combine.limits.context = ctx;
    combine.limits.section_key = [&](Id id) {
        return ctx->usage().temp_storage_bytes ? std::optional<Aes256Key>{} : resolve(id);
    };
    check(std::get<DocumentError>(publish_container_merge(merged,plain,single,combine)).code ==
          Code::key_unavailable && ctx->usage().peak_temp_storage_bytes == 143 &&
          !ctx->usage().temp_storage_bytes && !ctx->usage().live_allocated_bytes && fs::is_empty(dir),
          "key denied on staged reopen");
    combine.limits.section_key = resolve;
    check(std::get<MergePlan>(publish_container_merge(merged,plain,single,combine)).output_bytes == 143 &&
          std::get<ExtractionPlan>(publish_container_extraction(path,input,roots,take)).output_bytes == 77 &&
          input == pair_bytes, "fresh retry");
    check(std::get<DocumentError>(publish_container_merge(path,plain,single,combine)).code ==
          Code::destination_exists &&
          std::get<DocumentError>(publish_container_extraction(merged,input,roots,take)).code ==
          Code::destination_exists, "preserve both destinations");
    verify_disk(path,single);
    verify_disk(merged,pair_bytes);
    check(!ctx->usage().live_allocated_bytes && !ctx->usage().temp_storage_bytes &&
          !take.limits.context->usage().live_allocated_bytes && !take.limits.context->usage().temp_storage_bytes &&
          fs::remove(path) && fs::remove(merged) && fs::remove(dir), "publication cleanup");
}
void baseline() {
    bool called = false;
    ReadLimits limits;
    limits.section_key = [&](Id id) { called = true; return resolve(id); };
    check(std::get<DocumentError>(extract_container(pair_bytes,roots,{.limits=limits})).code ==
          Code::unsupported_feature && !called, "default extraction guard");
    check(std::get<DocumentError>(merge_containers(plain,single,{.limits=limits})).code ==
          Code::unsupported_feature && !called, "default merge guard");
    for (auto input : {&single,&pair_bytes}) {
        auto reader = std::get<DocumentReader>(DocumentReader::open_memory(*input,limits));
        const auto error = reader.validate_all();
        if (aes_gcm_available()) {
            check(!error && called, "independent input validated");
            const auto child = std::get<std::optional<DocumentReader>>(reader.section(7));
            check(child && !child->info().entry_count, "logical empty field root");
        } else {
            check(error && error->code == Code::provider_unavailable && !called, "no provider");
        }
    }
}
}
int main(int argc, char** argv) {
    baseline();
    relocation();
    rejections();
    check(argc >= 2, "scratch path");
    publication(argv[1]);
    if (aes_gcm_available()) {
        dependencies();
        scale(argc == 3 ? std::stoul(argv[2]) : 32ul);
    }
}
