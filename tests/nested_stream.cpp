// SPDX-License-Identifier: LGPL-3.0-only
// DDM-11 · 6.1.8.2. Independent nested field-root oracles.
#include "container_examples.hpp"
#include "ddm/document.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

namespace {
using namespace ddm;
using namespace container_examples;
using Code = DocumentErrorCode;
using Type = ValueType;
using Info = std::optional<ScalarFieldInfo>;
using Path = std::initializer_list<std::uint64_t>;
namespace fs = std::filesystem;

void check(bool ok, const char* why) {
    if (!ok) {
        std::fprintf(stderr,"nested stream check failed: %s\n",why);
        std::exit(EXIT_FAILURE);
    }
}

// ddm-conformance 8821845, nested-values.md and dynamic-field.md.
const auto list = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,21,0,
    1,1,17,1,'x',1,1,10,2,3,1,42,20,4,1,5,1,65});
const auto record = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,29,0,
    3,1,16,1,'r',2,3,1,'u',3,25,1,'v',2,1,4,1,2,1,9,3,3,1,1,1});
const auto tagged = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,25,0,
    2,1,27,1,'d',2,26,1,'x',2,1,2,3,42,2,2,170,187});

void backed(const Bytes& bytes, std::uint64_t id, Path path, std::optional<Type> type, std::string expected) {
    for (bool index : {false,true}) {
        ReadLimits limits;
        limits.index_fields = index;
        limits.max_value_bytes = 1;
        auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes,limits));
        std::ostringstream output;
        auto info = std::get<Info>(reader.stream_scalar_path(id,path,output));
        check(info.has_value()==type.has_value() && (!info || (info->type==*type &&
              info->length==expected.size())) && output.str()==expected, "independent nested payload");
    }
}

void malformed() {
    const auto reject = [](const Bytes& bytes, Path path, Code code, std::uint64_t offset) {
        auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
        std::ostringstream out;
        auto error = std::get<DocumentError>(reader.stream_scalar_path(1,path,out));
        check(error.code==code && error.offset==offset && error.field_id==1, "nested diagnostic");
    };
    auto bad = list;
    bad[32] = std::byte{2};
    reject(bad,{1,0},Code::truncated_input,33);
    bad = record;
    bad[34] = std::byte{2}; // The next root field exists beyond this record.
    reject(bad,{2},Code::truncated_input,35);
    bad = record;
    bad[33] = std::byte{4};
    reject(bad,{2},Code::invalid_structure,33);
    bad = record;
    bad[31] = std::byte{7};
    bad[32] = std::byte{2};
    bad.insert(bad.begin()+36,{std::byte{2},std::byte{1},std::byte{7}});
    reject(bad,{2},Code::invalid_structure,36);
    bad = tagged;
    bad[28] = std::byte{27};
    reject(bad,{},Code::unsupported_feature,28);
    bad = list;
    bad[33] = std::byte{255};
    reject(bad,{1,0},Code::invalid_utf8,33);
    backed(bad,1,{0},Type::unsigned_integer,"*"); // Skip invalid sibling payload.
    bad = list;
    bad[29] = std::byte{5};
    reject(bad,{0},Code::truncated_input,30);
    bad = list;
    bad[24] = std::byte{1};
    reject(bad,{0},Code::invalid_structure,28);
    reject(list,{0,0},Code::invalid_structure,27);
    reject(list,{},Code::unsupported_feature,24);
}
}

int main() {
    malformed();
    backed(list,1,{1,0},Type::string,"A");
    backed(list,1,{0},Type::unsigned_integer,"*");
    backed(record,1,{2},Type::unsigned_integer,"\t");
    backed(record,3,{0},Type::boolean,"\1");
    backed(tagged,1,{},Type::unsigned_integer,"*");
    backed(record,1,{3},std::nullopt,"");
    backed(list,9,{0},std::nullopt,"");
}
