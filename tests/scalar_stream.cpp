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
#include <iostream>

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
    Forward() : std::stringbuf(std::ios::out) {}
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

const auto payload = raw(literal({0xe2,0x82,0xac,1,2,3,4,5,6,7,8,255,0,0}));
auto fields(std::istream& in) {
    return std::array{StreamedScalarField{1,"s",Type::string,in,3},
                      StreamedScalarField{2,"b",Type::bytes,in,0},
                      StreamedScalarField{3,"i",Type::integer,in,9},
                      StreamedScalarField{4,"u",Type::unsigned_integer,in,1},
                      StreamedScalarField{5,"f",Type::boolean,in,1},
                      StreamedScalarField{6,"n",Type::null,in,0}};
}

void writing() {
    Forward source_bytes(payload+"!");
    std::istream in(&source_bytes);
    Forward destination;
    std::ostream out(&destination);
    check(!write_standard_scalar_fields(fields(in),out,68) && in.get()=='!' && destination.str()==raw(mixed),
          "exact mixed output");
    std::istringstream data(raw(literal({0,255,97,98,99})));
    const std::array bytes{StreamedScalarField{1,"data",Type::bytes,data,5},
                           StreamedScalarField{2,"empty",Type::bytes,data,0}};
    std::ostringstream other;
    check(!write_standard_scalar_fields(bytes,other) && other.str()==raw(byte_fields), "exact BYTES output");
    std::istringstream untouched(payload);
    auto items = fields(untouched);
    const auto reject = [&](Code code,std::uint64_t limit=1000) {
        std::ostringstream output;
        const auto error = write_standard_scalar_fields(items,output,limit);
        check(error && error->code==code && output.str().empty() && untouched.tellg()==0, "preflight failure");
    };
    reject(Code::resource_limit,67);
    items[5].length = 1;
    reject(Code::invalid_structure);
    items[5].length = 0;
    items[2].length = 0;
    reject(Code::invalid_structure);
    items[2].length = 9;
    items[4].type = Type::tuple;
    reject(Code::unsupported_feature);
    items[4].type = Type::boolean;
    items[4].id = 3;
    reject(Code::invalid_structure);
    items[4].id = 5;
    items[4].name = "\xff";
    reject(Code::invalid_utf8);
    items[4].name = "f";
    items[0].length = UINT64_MAX;
    reject(Code::resource_limit,UINT64_MAX);

    std::istringstream text(std::string(65535,'a')+"\xf0\x9f\x98\x80"+std::string(1,'\0'));
    const std::array split{StreamedScalarField{256,"split",Type::string,text,65540}};
    std::ostringstream result;
    check(!write_standard_scalar_fields(split,result), "split UTF-8 across writer chunks");
    const auto encoded = result.str();
    ReadLimits limits;
    limits.max_value_bytes = 2;
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(std::span{encoded}),limits));
    std::ostringstream copied;
    check(reader.info().id_width == 2 && reader.info().length_width == 3 &&
          std::get<std::optional<ScalarFieldInfo>>(reader.stream_scalar_field(256,copied))->length==65540 &&
          copied.str()==text.str(), "width growth and embedded zero");
    std::istringstream truncated("a");
    std::ostringstream sink;
    const auto short_read = write_standard_scalar_fields(fields(truncated),sink);
    check(short_read && short_read->code==Code::truncated_input && short_read->field_id==1,
          "short source");
    std::istringstream invalid(payload.substr(0,13)+char(2));
    const auto bad = write_standard_scalar_fields(fields(invalid),sink);
    check(bad && bad->code==Code::invalid_structure && bad->offset==65 && bad->field_id==5, "bad BOOL");
    sink.setstate(std::ios::badbit);
    check(write_standard_scalar_fields(fields(untouched),sink)->code==Code::io_error, "failed output");
}

void publication(const fs::path& dir) {
    check(fs::create_directory(dir), "fresh path");
    const auto dst = dir / "mixed.ddm";
    ReadLimits limits;
    limits.max_value_bytes = 1;
    const auto deny = [&](std::string data, Code reason, bool before=false) {
        std::istringstream in(data);
        const auto e = publish_standard_scalar_fields(dst,fields(in),68,limits);
        check(e && e->code==reason && fs::is_empty(dir) && (!before || in.tellg()==0), "private rejection");
        const auto& ctx = limits.context;
        if (ctx) check(!ctx->usage().live_allocated_bytes && !ctx->usage().temp_storage_bytes, "release leases");
    };
    limits.context = OperationContext::create({.max_temp_storage_bytes=67});
    deny(payload,Code::resource_limit,true);
    limits.context = OperationContext::create({.max_output_bytes=67});
    deny(payload,Code::resource_limit,true);
    limits.context = OperationContext::create();
    deny(payload.substr(0,12),Code::truncated_input);
    auto invalid = payload;
    invalid[2] = 0;
    deny(invalid,Code::invalid_utf8);
    std::istringstream late(std::string(65536,'a')+"\xe2\x82");
    const std::array bad{StreamedScalarField{8,"last",Type::string,late,65538}};
    auto error = publish_standard_scalar_fields(dst,bad,70000,limits);
    check(error && error->code==Code::invalid_utf8 && error->field_id==8 && fs::is_empty(dir),
          "invalid final chunk");
    limits.max_validation_bytes = 13;
    deny(payload,Code::resource_limit);
    limits.max_validation_bytes = 14;
    const auto ctx = OperationContext::create();
    limits.context = ctx;
    limits.trace_read = [&](auto,auto) { if (ctx->usage().temp_storage_bytes) ctx->cancel(); };
    deny(payload,Code::cancelled);
    check(ctx->usage().peak_temp_storage_bytes == 68, "cancel while staged");
    limits.trace_read = {};
    limits.context = OperationContext::create({.max_output_bytes=68,.max_temp_storage_bytes=68});
    std::istringstream retry(payload);
    check(!publish_standard_scalar_fields(dst,fields(retry),68,limits), "corrected retry");
    const auto usage = limits.context->usage();
    check(!usage.live_allocated_bytes && !usage.temp_storage_bytes && usage.output_bytes==68, "one output charge");
    std::istringstream other(std::string(14,'\0'));
    check(publish_standard_scalar_fields(dst,fields(other),68)->code == Code::destination_exists, "no replacement");
    std::ifstream saved(dst,std::ios::binary);
    std::ostringstream bytes;
    bytes << saved.rdbuf();
    saved.close();
    check(bytes.str()==raw(mixed) && fs::remove(dst) && fs::remove(dir), "exact published file and cleanup");
}
struct Generated final : std::streambuf {
    std::uint64_t limit = UINT64_MAX;
    std::streamsize largest{};
    std::uint64_t count{};
    std::streamsize xsgetn(char* data, std::streamsize n) override {
        largest = std::max(largest,n);
        n = static_cast<std::streamsize>(std::min(limit-count,static_cast<std::uint64_t>(n)));
        count += static_cast<std::uint64_t>(n);
        std::fill_n(data,n,'x');
        return n;
    }
};

struct CountingSink final : std::streambuf {
    std::streamsize largest{};
    std::uint64_t count{};
    std::streamsize xsputn(const char* data, std::streamsize n) override {
        largest = std::max(largest,n);
        count += static_cast<std::uint64_t>(n);
        return std::all_of(data,data+n,[](char c){ return c=='x'; }) ? n : 0;
    }
};

void scale(const fs::path& dir, std::uint64_t size, bool eof) {
    check(fs::create_directory(dir), "scale directory");
    const auto file = dir / "generated.ddm";
    Generated source;
    if (eof) source.limit = size;
    CountingSink sink;
    std::istream input(&source);
    std::ostream output(&sink);
    const std::array items{StreamedScalarField{1,"large",Type::string,input,size}};
    ReadLimits limits;
    limits.max_value_bytes = 4096;
    limits.context = OperationContext::create({.max_live_allocated_bytes=128*1024,.max_materialized_bytes=128});
    if (eof) {
        const std::array unknown{EofScalarField{1,"large",Type::string,input}};
        check(!publish_standard_eof_fields(file,unknown,64*1024*1024,limits), "bounded EOF publication");
    } else {
        check(!publish_standard_scalar_fields(file,items,64*1024*1024,limits), "bounded publication");
    }
    {
        auto reader = std::get<DocumentReader>(DocumentReader::open_file(file,limits));
        auto info = std::get<std::optional<ScalarFieldInfo>>(reader.stream_scalar_field(1,output));
        check(info && info->length==size && info->type==Type::string, "generated extent");
    }
    const auto usage = limits.context->usage();
    check(source.count==size && source.largest<=65536 && sink.count==size && sink.largest<=4096,
          "bounded transfers");
    check(!usage.live_allocated_bytes && !usage.temp_storage_bytes &&
          usage.peak_temp_storage_bytes==fs::file_size(file)+(eof ? size : 0), "bounded accounting");
    std::cout << "EOF=" << eof << " scratch=" << usage.peak_temp_storage_bytes << " payload=" << size << " encoded=" << fs::file_size(file)
              << " inputChunk=" << source.largest << " outputChunk=" << sink.largest
              << " materialized=" << usage.materialized_bytes << " peak=" << usage.peak_allocated_bytes << " work=" << usage.work << '\n';
    check(fs::remove(file) && fs::remove(dir), "scale cleanup");
}

void eof_sources(const fs::path& dir) {
    check(fs::create_directory(dir), "EOF scratch");
    Forward binary(raw(literal({0,255,97,98,99})));
    std::istream in(&binary);
    in.exceptions(std::ios::failbit | std::ios::badbit | std::ios::eofbit);
    std::istringstream empty;
    const std::array items{EofScalarField{1,"data",Type::bytes,in},
                           EofScalarField{2,"empty",Type::bytes,empty}};
    Forward destination;
    std::ostream out(&destination);
    check(!write_standard_eof_fields(dir,items,out,42) && destination.str()==raw(byte_fields),
          "EOF independent BYTES");
    std::istringstream first("unused"), second;
    std::array invalid{EofScalarField{1,"a",Type::string,first},EofScalarField{1,"b",Type::bytes,second}};
    const auto reject = [&](Code reason, ReadLimits limits = {}) {
        std::ostringstream sink;
        const auto error = write_standard_eof_fields(dir,invalid,sink,100,limits);
        check(error && error->code==reason && first.tellg()==0 && sink.str().empty() &&
              fs::is_empty(dir), "EOF preflight");
    };
    reject(Code::invalid_structure);
    invalid[1].id = 2;
    invalid[1].type = Type::tuple;
    reject(Code::unsupported_feature);
    invalid[1].type = Type::bytes;
    invalid[1].name = "\xff";
    reject(Code::invalid_utf8);
    invalid[1].name = "b";
    ReadLimits limits;
    limits.max_fields = 1;
    reject(Code::resource_limit,limits);

    for (const auto& text : {std::string(65536,'a'),std::string(65535,'a')+"\xf0\x9f\x98\x80"}) {
        std::istringstream source(text);
        const std::array split{EofScalarField{256,"split",Type::string,source}};
        std::ostringstream encoded;
        limits.context = OperationContext::create({.max_temp_storage_bytes=text.size()});
        check(!write_standard_eof_fields(dir,split,encoded,70000,limits), "EOF boundary");
        auto bytes = encoded.str();
        auto reader = std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(std::span{bytes})));
        std::ostringstream copied;
        check(reader.info().length_width==3 && reader.info().id_width==2 &&
              std::get<std::optional<ScalarFieldInfo>>(reader.stream_scalar_field(256,copied))->length==text.size()
              && copied.str()==text && !limits.context->usage().temp_storage_bytes, "EOF width growth");
    }
    std::ostringstream broken;
    broken.setstate(std::ios::badbit);
    check(write_standard_eof_fields(dir,invalid,broken)->code==Code::io_error, "EOF output failure");
    for (int cap = 0; cap < 3; ++cap) {
        OperationLimits budget;
        if (cap==0) budget.max_input_bytes = 3;
        if (cap==1) budget.max_work = 4; // One declaration plus three input bytes.
        if (cap==2) budget.max_live_allocated_bytes = 1;
        limits.context = OperationContext::create(budget);
        std::istringstream input("abcde");
        const std::array data{EofScalarField{1,"x",Type::bytes,input}};
        std::ostringstream sink;
        auto error = write_standard_eof_fields(dir,data,sink,100,limits);
        const auto usage = limits.context->usage();
        check(error && error->code==Code::resource_limit && input.get()==(cap==2 ? 'a' : 'd') &&
              !usage.live_allocated_bytes && !usage.temp_storage_bytes && sink.str().empty() &&
              fs::is_empty(dir), "EOF operation limits");
    }
    for (auto type : {Type::boolean,Type::integer,Type::unsigned_integer}) {
        std::istringstream input(type==Type::boolean ? "x" : "");
        const std::array data{EofScalarField{2,"bad",type,input}};
        std::ostringstream sink;
        auto error = write_standard_eof_fields(dir,data,sink,100);
        check(error && error->code==Code::invalid_structure && error->field_id==2 &&
              fs::is_empty(dir), "EOF scalar rejection");
    }
    check(fs::remove(dir), "EOF spool removed");
}

struct ThrowingSource final : std::streambuf {
    std::streamsize xsgetn(char*, std::streamsize) override { throw std::ios_base::failure("input"); }
};

void eof_publication(const fs::path& dir) {
    check(fs::create_directory(dir), "EOF publication directory");
    const auto dst = dir / "mixed.ddm";
    ReadLimits limits;
    const auto attempt = [&](std::string last = {}) {
        std::istringstream s(payload.substr(0,3)), b, i(payload.substr(3,9)),
                           u(payload.substr(12,1)), f(payload.substr(13)), n(last);
        const std::array items{EofScalarField{1,"s",Type::string,s},EofScalarField{2,"b",Type::bytes,b},
            EofScalarField{3,"i",Type::integer,i},EofScalarField{4,"u",Type::unsigned_integer,u},
            EofScalarField{5,"f",Type::boolean,f},EofScalarField{6,"n",Type::null,n}};
        auto error = publish_standard_eof_fields(dst,items,68,limits);
        auto usage = limits.context->usage();
        check(!usage.temp_storage_bytes && !usage.live_allocated_bytes, "EOF release");
        return error;
    };
    limits.context = OperationContext::create({.max_temp_storage_bytes=81});
    check(attempt()->code==Code::resource_limit && fs::is_empty(dir), "combined scratch denial");
    limits.context = OperationContext::create({.max_output_bytes=67});
    check(attempt()->code==Code::resource_limit && fs::is_empty(dir), "encoded limit");
    limits.context = OperationContext::create();
    auto error = attempt("x");
    check(error && error->code==Code::invalid_structure && error->field_id==6 && fs::is_empty(dir),
          "nonempty final NULL");
    limits.trace_read = [&](auto,auto){ limits.context->cancel(); };
    check(attempt()->code==Code::cancelled && fs::is_empty(dir), "EOF verification cancelled");
    limits.trace_read = {};
    limits.context = OperationContext::create();
    ThrowingSource broken;
    std::istream source(&broken);
    source.exceptions(std::ios::badbit);
    const std::array items{EofScalarField{7,"bad",Type::bytes,source}};
    error = publish_standard_eof_fields(dst,items,128,limits);
    check(error && error->code==Code::io_error && error->field_id==7 && fs::is_empty(dir) &&
          !limits.context->usage().temp_storage_bytes, "throwing source");
    for (const auto& data : {std::string("a\xe2\x82"),std::string("\xff")}) {
        std::istringstream in(data);
        const std::array bad{EofScalarField{8,"text",Type::string,in}};
        check(publish_standard_eof_fields(dst,bad,128,limits)->code==Code::invalid_utf8 &&
              fs::is_empty(dir), "EOF invalid final text");
    }
    std::istringstream over("abcdef");
    const std::array more{EofScalarField{8,"text",Type::string,over}};
    check(publish_standard_eof_fields(dir/".."/"bad",more)->code==Code::io_error &&
          over.tellg()==0, "invalid path");
    limits.context = OperationContext::create({.max_temp_storage_bytes=5});
    check(publish_standard_eof_fields(dst,more,128,limits)->code==Code::resource_limit &&
          over.get()=='f' && fs::is_empty(dir) && !limits.context->usage().temp_storage_bytes,
          "scratch bound leaves next byte");
    limits.context = OperationContext::create({.max_output_bytes=68,.max_temp_storage_bytes=82});
    check(!attempt() && limits.context->usage().peak_temp_storage_bytes==82 &&
          limits.context->usage().output_bytes==68, "exact combined limits");
    limits.context = OperationContext::create();
    check(publish_standard_eof_fields(dst,more,128,limits).has_value(), "EOF collision");
    std::ifstream file(dst,std::ios::binary);
    std::ostringstream actual;
    actual << file.rdbuf();
    file.close();
    check(actual.str()==raw(mixed) && fs::remove(dst) && fs::remove(dir), "EOF mixed bytes");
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
int main(int argc, char** argv) {
    baseline();
    reading();
    malformed();
    check(argc >= 2, "scratch directory");
    eof_sources(argv[1]);
    writing();
    eof_publication(argv[1]);
    publication(argv[1]);
    for (bool eof : {false,true}) scale(argv[1],argc>2 ? std::stoull(argv[2]) : 131075,eof);
}
