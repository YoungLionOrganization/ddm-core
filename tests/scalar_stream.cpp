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

void reading() {
    constexpr std::array types{Type::string,Type::bytes,Type::integer,Type::unsigned_integer,Type::boolean,Type::null};
    constexpr std::array<std::size_t,6> sizes{3,0,9,1,1,0};
    for (const bool indexed : {false,true}) {
        ReadLimits limits;
        limits.max_value_bytes = 1;
        limits.index_fields = indexed;
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(mixed,limits));
        check(!reader.validate_scalar_fields(), "one-byte validation");
        std::size_t cursor = 42;
        for (std::size_t i=0; i<types.size(); ++i) {
            std::ostringstream out;
            auto info = std::get<std::optional<ScalarFieldInfo>>(reader.stream_scalar_field(i+1,out));
            check(info && info->type == types[i] && info->length == sizes[i] &&
                  out.str() == raw(mixed).substr(cursor+2,sizes[i]), "typed scalar payload");
            cursor += 2+sizes[i];
        }
        std::ostringstream absent;
        check(!std::get<std::optional<ScalarFieldInfo>>(reader.stream_scalar_field(99,absent)), "missing field");
        std::istringstream input(raw(target)+"!");
        std::ostringstream text;
        auto info = std::get<std::optional<ScalarFieldInfo>>(DocumentReader::read_streamed_scalar_field(
            input,target.size(),1,text,limits));
        check(info && info->type == Type::string && text.str()=="Ali" && input.get()=='!', "1.0 exact input");
    }
}
struct Forward final : std::stringbuf {
    explicit Forward(const std::string& data) : std::stringbuf(data,std::ios::in) {}
    pos_type seekoff(off_type, std::ios_base::seekdir, std::ios_base::openmode) override { return pos_type(-1); }
    pos_type seekpos(pos_type, std::ios_base::openmode) override { return pos_type(-1); }
};

void malformed() {
    ReadLimits limits;
    limits.max_value_bytes = 1;
    for (const auto& text : {literal({0xe2,0x7f,0xa1}),literal({0xe0,0x80,0x80}),
                             literal({0xed,0xa0,0x80}),literal({0xf4,0x90,0x80,0x80}),
                             literal({0xc0,0xaf}),literal({0xf0,0x9f,0x98})}) {
        auto bytes = join({literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,21,0,1,1,5,1,'a',1,1,
                                    static_cast<unsigned char>(text.size())}),text});
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes,limits));
        const auto e = reader.validate_scalar_fields();
        check(e && e->code == Code::invalid_utf8 && e->field_id == 1 &&
              e->offset == (text.front()==std::byte{0xe2} ? 25u : 24u), "absolute UTF-8 error");
        const auto normal = std::get<DocumentReader>(DocumentReader::open_memory(bytes)).validate_all();
        check(normal && normal->code == e->code && normal->offset == e->offset, "ordinary validation agrees");
    }
    auto late = mixed;
    late[66] = std::byte{5};
    Forward stream(raw(late));
    std::istream input(&stream);
    std::ostringstream output;
    check(std::get<DocumentError>(DocumentReader::read_streamed_scalar_field(
        input,late.size(),1,output,limits)).code == Code::invalid_structure, "duplicate after selected field");
    late = mixed;
    late[65] = std::byte{2};
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(late,limits));
    check(reader.validate_scalar_fields()->field_id == 5, "invalid bool in unselected field");
    Forward skip(raw(late)+"!");
    std::istream skipped(&skip);
    std::ostringstream partial;
    check(std::get<std::optional<ScalarFieldInfo>>(DocumentReader::read_streamed_scalar_field(
              skipped,late.size(),1,partial,limits))->length == 3 && skipped.get()=='!', "forward framing only");
    limits.max_validation_bytes = 13;
    const auto bounded = std::get<DocumentReader>(DocumentReader::open_memory(mixed,limits));
    check(bounded.validate_scalar_fields()->code == Code::resource_limit, "full validation byte cap");
}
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
int main() { baseline(); reading(); malformed(); }
