// SPDX-License-Identifier: LGPL-3.0-only
// DDM-09 · 6.1.8. Independent field-root oracles.
#include "container_examples.hpp"
#include "ddm/document.hpp"
#include "ddm/writer.hpp"
#include "ddm/storage.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace {
using namespace ddm;
using namespace container_examples;
using Code = DocumentErrorCode;
using Type = ValueType;
namespace fs = std::filesystem;

void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr,"scalar stream check failed: %s\n",message);
        std::exit(EXIT_FAILURE);
    }
}

std::string raw(const Bytes& bytes) {
    return {reinterpret_cast<const char*>(bytes.data()),bytes.size()};
}

// standard-bytes-fields.md, ddm-conformance 8821845.
const auto byte_fields = literal({
    68,68,77,0,1,1,1,0,1,1,1,1,1,0,32,0,
    2,1,6,4,100,97,116,97,2,6,5,101,109,112,116,121,
    2,1,5,0,255,97,98,99,2,0});

// Header = 16 + 1 + 6 * 4. Body = 1 + 6 * 2 + 14.
const auto mixed = literal({
    68,68,77,0,1,1,1,0,1,1,1,1,1,0,41,0,
    6,1,5,1,'s',2,6,1,'b',3,2,1,'i',4,3,1,'u',5,1,1,'f',6,0,1,'n',
    6,1,3,0xe2,0x82,0xac,2,0,3,9,1,2,3,4,5,6,7,8,255,4,1,0,5,1,0,6,0});

void baseline() {
    for (const auto* bytes : {&target,&byte_fields,&mixed}) {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(*bytes));
        check(!reader.validate_all(), "valid independent input");
    }
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(mixed));
    std::ostringstream out;
    check(std::get<DocumentError>(reader.stream_bytes_field(1,out)).code == Code::unsupported_feature &&
          out.str().empty(), "legacy BYTES rejects STRING");
    check(std::get<bool>(reader.stream_bytes_field(2,out)) && out.str().empty(), "empty BYTES");
}
}
int main() { baseline(); }
