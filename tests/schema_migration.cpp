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
} // namespace

int main() {
    baseline();
}
