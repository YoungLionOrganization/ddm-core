// SPDX-License-Identifier: LGPL-3.0-only
// DDM-06, 4.3.5 and 4.3.6. Independent byte expectations.
#include "ddm/document.hpp"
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
int main() { baseline(); }
