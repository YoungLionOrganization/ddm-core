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
int main() { baseline(); relocation(); rejections(); }
