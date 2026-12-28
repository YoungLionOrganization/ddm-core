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
    auto wrong = merged;
    wrong[118] = std::byte{9};
    const auto reader = std::get<ddm::DocumentReader>(ddm::DocumentReader::open_memory(wrong));
    check(!reader.validate_all() && field(child(reader,9),2).bytes != field(child(reader,1),2).bytes,
          "structural validation alone accepts a misdirected link");
}
