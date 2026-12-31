// SPDX-License-Identifier: LGPL-3.0-only
// DDM-11 · 6.1.8.2. Independent nested field-root oracles.
#include "container_examples.hpp"
#include "ddm/document.hpp"
#include "ddm/storage.hpp"
#include "ddm/writer.hpp"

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

struct Forward final : std::stringbuf {
    explicit Forward(const Bytes& bytes)
        : std::stringbuf(std::string(reinterpret_cast<const char*>(bytes.data()),bytes.size())+"!",std::ios::in) {}
    pos_type seekoff(off_type, std::ios_base::seekdir, std::ios_base::openmode) override { return pos_type(-1); }
    pos_type seekpos(pos_type, std::ios_base::openmode) override { return pos_type(-1); }
};

void expect_path(const Bytes& bytes, std::uint64_t id, Path path, std::optional<Type> type, std::string expected) {
    for (int mode : {0,1,2}) {
        ReadLimits limits;
        limits.index_fields = mode!=0;
        limits.max_value_bytes = 1;
        std::ostringstream output;
        Info info;
        if (mode==2) {
            Forward source(bytes);
            std::istream input(&source);
            info = std::get<Info>(DocumentReader::read_streamed_scalar_path(input,bytes.size(),id,path,output,limits));
            check(input.get()=='!', "forward exact boundary");
        } else {
            auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes,limits));
            info = std::get<Info>(reader.stream_scalar_path(id,path,output));
        }
        check(info.has_value()==type.has_value() && (!info || (info->type==*type &&
              info->length==expected.size())) && output.str()==expected, "independent nested payload");
    }
}

void budgets(const Bytes& bytes) {
    const std::array<std::uint64_t,2> keys{1,0};
    for (int scenario=0; scenario<8; ++scenario) {
        ReadLimits limits;
        limits.max_value_depth = scenario==1 ? 1 : 2;
        limits.max_fields = scenario==2 ? 1 : 2;
        limits.max_canonical_work = scenario==3 ? 2 : 3;
        OperationLimits cap;
        cap.max_output_bytes = scenario==4 ? 0 : 1;
        cap.max_recursion_depth = scenario==5 ? 1 : 2;
        auto ctx = OperationContext::create(cap);
        limits.context = ctx;
        {
            auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes,limits));
            const auto before = ctx->usage().live_allocated_bytes;
            if (scenario==6) ctx->cancel();
            std::ostringstream sink;
            if (scenario==7) sink.setstate(std::ios::badbit);
            auto result = reader.stream_scalar_path(1,keys,sink);
            if (scenario==0) {
                check(std::get<Info>(result)->length==1 && sink.str()=="A" &&
                      ctx->usage().output_bytes==1, "exact path budgets");
            } else {
                const auto expected = scenario==6 ? Code::cancelled :
                                      scenario==7 ? Code::io_error : Code::resource_limit;
                check(std::get<DocumentError>(result).code==expected, "path limit rejection");
            }
            check(ctx->usage().live_allocated_bytes==before, "path leases");
        }
        check(!ctx->usage().live_allocated_bytes, "reader release");
    }
}
struct Sink final : std::streambuf {
    char expected = 'x';
    std::uint64_t count{};
    std::streamsize largest{};
    std::streamsize xsputn(const char* p, std::streamsize n) override {
        if (!std::all_of(p,p+n,[this](char c){ return c==expected; })) return 0;
        count += static_cast<std::uint64_t>(n);
        largest = std::max(largest,n);
        return n;
    }
};

struct MeteredFile final : std::filebuf {
    std::streamsize largest{};
    std::streamsize xsgetn(char* data, std::streamsize size) override {
        largest = std::max(largest,size);
        return std::filebuf::xsgetn(data,size);
    }
};

void scale_whole(const fs::path& file, std::uint64_t encoded) {
    const auto dst = file.parent_path() / "copy.ddm";
    for (int mode : {0,1,2}) {
        ReadLimits limits;
        limits.max_value_bytes = 4096;
        limits.context = OperationContext::create({.max_live_allocated_bytes=128*1024,
            .max_materialized_bytes=128,.max_temp_storage_bytes=encoded});
        std::uint64_t traced = 0;
        std::size_t largest = 0;
        limits.trace_read = [&](auto, std::size_t n) {
            traced += n;
            largest = std::max(largest,n);
        };
        if (!mode) {
            auto reader = std::get<DocumentReader>(DocumentReader::open_file(file,limits));
            check(!reader.validate_nested_fields(), "large backed validation");
        } else {
            MeteredFile source;
            check(source.open(file,std::ios::in|std::ios::binary)!=nullptr, "metered input");
            std::istream input(&source);
            auto error = mode==1 ? DocumentReader::validate_streamed_fields(input,encoded,limits)
                                 : import_standard_fields(dst,input,encoded,limits);
            check(!error && input.peek()==std::istream::traits_type::eof(), "large stream consumed");
            largest = std::max(largest,static_cast<std::size_t>(source.largest));
        }
        auto usage = limits.context->usage();
        check((mode==1 || traced==encoded) && largest==4096 && !usage.live_allocated_bytes &&
              !usage.temp_storage_bytes && usage.peak_temp_storage_bytes==(mode==2 ? encoded : 0) &&
              usage.output_bytes==(mode==2 ? encoded : 0), "full bounded transfers");
        std::cout << "whole=" << mode << " encoded=" << encoded << " peak=" << usage.peak_allocated_bytes
                  << " materialized=" << usage.materialized_bytes << " largest=" << largest << " scratch=" << usage.peak_temp_storage_bytes
                  << " work=" << usage.work << '\n';
    }
    {
        std::ifstream original(file,std::ios::binary), copy(dst,std::ios::binary);
        check(fs::file_size(dst)==encoded, "exact import size");
        std::array<char,4096> a{}, b{};
        for (std::uint64_t pos=0; pos<encoded; pos+=a.size()) {
            const auto n = static_cast<std::streamsize>(std::min<std::uint64_t>(encoded-pos,a.size()));
            check(original.read(a.data(),n) && copy.read(b.data(),n) &&
                  std::equal(a.begin(),a.begin()+n,b.begin()), "large byte identity");
        }
    }
    check(fs::remove(dst), "remove import");
}

void scale(const fs::path& dir, std::uint64_t size) {
    check(size>4096 && size<=(UINT32_MAX-14)/2 && fs::create_directory(dir), "scale parameters");
    const auto file = dir/"list.ddm";
    {
        std::ofstream out(file,std::ios::binary);
        const auto header = literal({68,68,77,0,1,1,1,0,1,1,4,1,4,0,27,0,
            1,0,0,0,1,17,1,0,0,0,'x',1,0,0,0,1});
        out.write(reinterpret_cast<const char*>(header.data()),static_cast<std::streamsize>(header.size()));
        const auto put = [&](std::uint64_t value) {
            for (unsigned i=0; i<4; ++i) out.put(static_cast<char>((value>>(8*i))&255));
        };
        put(14+2*size);
        put(2);
        for (char tag : {char(6),char(5)}) {
            out.put(tag);
            put(size);
            const std::string block(4096,tag==6 ? 'z' : 'x');
            for (std::uint64_t pos=0; pos<size; pos+=4096)
                out.write(block.data(),static_cast<std::streamsize>(std::min<std::uint64_t>(size-pos,4096)));
        }
        out.close();
        check(out.good(), "generated list");
    }
    const auto encoded = fs::file_size(file);
    check(encoded==50+size*2, "independent encoded size");
    scale_whole(file,encoded);
    const std::array<std::uint64_t,1> path{1};
    {
        MeteredFile source;
        check(source.open(file, std::ios::binary | std::ios::in) != nullptr, "verified scale input");
        std::istream input(&source);
        Sink sink;
        std::ostream out(&sink);
        ReadLimits limits;
        limits.max_value_bytes = 4096;
        limits.context = OperationContext::create({.max_output_bytes = size,
            .max_live_allocated_bytes = 128 * 1024, .max_materialized_bytes = 128});
        auto info = std::get<Info>(DocumentReader::read_verified_scalar_path(
            input, encoded, 1, path, out, limits));
        const auto usage = limits.context->usage();
        check(info && info->length == size && info->type == Type::string && sink.count == size &&
              sink.largest <= 4096 && source.largest <= 4096 && usage.output_bytes == size &&
              !usage.live_allocated_bytes && !usage.peak_temp_storage_bytes, "verified bounded extraction");
        std::cout << "verified encoded=" << encoded << " payload=" << size
                  << " peak=" << usage.peak_allocated_bytes << " chunk=" << sink.largest << '\n';
    }
    for (bool forward : {false,true}) {
        ReadLimits limits;
        limits.max_value_bytes = 4096;
        limits.context = OperationContext::create({.max_live_allocated_bytes=128*1024,.max_materialized_bytes=128});
        std::uint64_t reads = 0;
        limits.trace_read = [&](std::uint64_t offset,std::size_t length) {
            check(offset+length<=45 || offset>=45+size, "skipped payload read");
            reads += length;
        };
        Sink sink;
        std::ostream out(&sink);
        Info info;
        if (forward) {
            std::ifstream input(file,std::ios::binary);
            info = std::get<Info>(DocumentReader::read_streamed_scalar_path(input,encoded,1,path,out,limits));
            check(input.peek()==std::istream::traits_type::eof(), "complete stream");
        } else {
            auto reader = std::get<DocumentReader>(DocumentReader::open_file(file,limits));
            info = std::get<Info>(reader.stream_scalar_path(1,path,out));
            check(reads>=size && reads<=size+100, "bounded file traffic");
        }
        auto usage = limits.context->usage();
        check(info && info->length==size && info->type==Type::string && sink.count==size &&
              sink.largest<=4096 && !usage.live_allocated_bytes, "bounded extraction");
        std::cout << "forward=" << forward << " encoded=" << encoded << " payload=" << size
                  << " traced=" << reads << " peak=" << usage.peak_allocated_bytes
                  << " chunk=" << sink.largest << " work=" << usage.work << '\n';
    }
    check(fs::remove(file) && fs::remove(dir), "scratch cleanup");
}

// DDM-12. Full validation must inspect siblings that projection skips.
void whole(const Bytes& bytes, std::optional<Code> expected = {}, std::uint64_t offset = 0,
           std::uint64_t id = 1) {
    for (int mode : {0,1,2}) {
        ReadLimits limits;
        limits.max_value_bytes = 1;
        limits.index_fields = mode!=0;
        std::optional<DocumentError> error;
        if (mode==2) {
            Forward buffer(bytes);
            std::istream input(&buffer);
            error = DocumentReader::validate_streamed_fields(input,bytes.size(),limits);
            if (!error) check(input.get()=='!', "full forward boundary");
        } else {
            auto opened = DocumentReader::open_memory(bytes,limits);
            if (auto* failure = std::get_if<DocumentError>(&opened)) error = *failure;
            else error = std::get<DocumentReader>(opened).validate_nested_fields();
        }
        check(error.has_value()==expected.has_value(), "full validation outcome");
        if (expected) check(error->code==*expected && error->offset==offset && error->field_id==id,
                            "full nested diagnostic");
    }
}

// DDM-15. ddm-conformance 8821845, map-set.md.
const auto collections = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,25,0,
    2,1,18,1,'m',2,19,1,'s',2,1,7,1,3,1,1,5,1,65,2,8,2,3,1,1,3,2,0,1});

// 6.2.6. Independent list-registry.md, first example.
void list_paths() {
    using Layout = SequenceLayout;
    const auto golden = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,1,34,0,0,
        1,0,1,10,0,0,0,1,2,5,5,1,115,9,3,1,110,
        0,1,16,8,2,9,2,0,1,5,1,65});
    const auto body = literal({2,9,2,0,1,5,1,65});
    const std::array items{RecordValueInput{Type::record,body}};
    const std::array registry{FieldDefinition{5,"s",Type::string},FieldDefinition{9,"n",Type::unsigned_integer}};
    check(std::get<Bytes>(encode_registered_sequence(Profile::standard,Layout::heterogeneous,
        Type::record,items,registry,{1,1,1,1,1})) == golden,"list registry wire");
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(golden));
    std::ostringstream output;
    auto info = std::get<Info>(reader.stream_list_scalar_path(0,Path{5},output));
    check(info && info->type == Type::string && info->length == 1 && output.str()=="A","list record");
    check(!std::get<Info>(reader.stream_list_scalar_path(0,Path{6},output)) &&
          !std::get<Info>(reader.stream_list_scalar_path(1,{},output)) && output.str()=="A","missing");
    const auto dynamic = literal({1,7,4,25,5,1,65});
    const std::array rows{RecordValueInput{Type::record,dynamic},RecordValueInput{Type::record,dynamic}};
    const std::array definitions{FieldDefinition{7,"x",Type::dynamic}};
    for (auto layout : {Layout::heterogeneous,Layout::variable,Layout::fixed,Layout::adaptive,Layout::offsets}) {
        auto wire = std::get<Bytes>(encode_registered_sequence(Profile::standard,layout,Type::record,
            rows,definitions,{1,1,1,1,1}));
        for (auto interval : {0u,1u}) {
            ReadLimits limits;
            limits.list_checkpoint_interval = interval;
            auto source = std::get<DocumentReader>(DocumentReader::open_memory(wire,limits));
            std::ostringstream out;
            auto value = std::get<Info>(source.stream_list_scalar_path(1,Path{7,0},out));
            check(value && value->type==Type::string && out.str()=="A","dynamic union in list");
        }
        for (auto tag : {27,255}) {
            wire[wire.size()-4] = static_cast<std::byte>(tag);
            auto source = std::get<DocumentReader>(DocumentReader::open_memory(wire));
            auto error = std::get<DocumentError>(source.stream_list_scalar_path(1,Path{7,0},output));
            check(error.code==Code::unsupported_feature && error.path.logical_index==1 &&
                  error.offset==wire.size()-4,"bad actual tag");
            check(std::get<Info>(source.stream_list_scalar_path(0,Path{7,0},output)).has_value(),
                  "unrelated ordinal excluded");
        }
    }
    const std::array nullable{RecordValueInput{Type::null,{}},RecordValueInput{Type::bytes,{}}};
    auto encoded = std::get<Bytes>(encode_sequence(Profile::standard,Layout::offsets,Type::bytes,
        nullable,{1,1,1,1,1}));
    auto source = std::get<DocumentReader>(DocumentReader::open_memory(encoded));
    check(std::get<Info>(source.stream_list_scalar_path(0,{},output))->type==Type::null &&
          std::get<Info>(source.stream_list_scalar_path(1,{},output))->type==Type::bytes,"validity bit");
    auto fields = std::get<DocumentReader>(DocumentReader::open_memory(list));
    check(std::get<DocumentError>(fields.stream_list_scalar_path(0,{},output)).code==
          Code::unsupported_feature,"reject fields");
}

void list_limits() {
    const auto frame = [](Type type, const Bytes& payload) {
        const std::array item{RecordValueInput{type,payload}};
        return std::get<Bytes>(encode_sequence(Profile::standard,SequenceLayout::heterogeneous,
            type,item,{1,1,1,1,1}));
    };
    const auto wire = frame(Type::list,literal({2,3,1,42,20,4,1,5,1,65}));
    for (int mode=0; mode<8; ++mode) {
        ReadLimits limits;
        limits.max_validation_bytes = mode==1 ? 9 : 10;
        limits.max_validation_nodes = mode==2 ? 3 : 4;
        limits.max_value_depth = mode==3 ? 1 : 2;
        limits.max_canonical_work = mode==4 ? 2 : 3;
        limits.context = OperationContext::create({.max_output_bytes = mode==5 ? 0u : 1u});
        auto reader = std::get<DocumentReader>(DocumentReader::open_memory(wire,limits));
        if (mode==6) limits.context->cancel();
        std::ostringstream out;
        if (mode==7) out.setstate(std::ios::badbit);
        auto result = reader.stream_list_scalar_path(0,Path{1,0},out);
        if (!mode) {
            check(std::get<Info>(result) && out.str()=="A","list exact limits");
        } else {
            auto expected = mode==6 ? Code::cancelled : mode==7 ? Code::io_error : Code::resource_limit;
            check(std::get<DocumentError>(result).code==expected,"list limits");
        }
    }
    for (auto key : {0u,9u}) {
        auto bad = wire;
        bad.back() = std::byte{255};
        std::ostringstream out;
        auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bad));
        auto error = std::get<DocumentError>(reader.stream_list_scalar_path(0,Path{key},out));
        check(error.code==Code::invalid_utf8 && error.offset==bad.size()-1 &&
              out.str()==(key ? "" : "*"),"late sibling or absent branch");
        bad[bad.size()-2] = std::byte{2};
        auto truncated = std::get<DocumentReader>(DocumentReader::open_memory(bad));
        check(std::get<DocumentError>(truncated.stream_list_scalar_path(0,Path{key},out)).code==
              Code::truncated_input,"child exceeds tuple");
    }
    auto map = frame(Type::map,literal({1,3,1,42,19,7,2,3,1,65,3,1,66}));
    std::ostringstream out;
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(map));
    check(std::get<Info>(reader.stream_list_scalar_path(0,Path{1,0},out)) && out.str()=="A",
          "map value to set member");
    const auto shared = std::make_shared<const Bytes>(map);
    ReadLimits limited;
    limited.context = OperationContext::create();
    static_cast<void>(std::get<DocumentReader>(DocumentReader::open_shared_memory(shared,limited)));
    const auto header = limited.context->usage().materialized_bytes;
    for (auto cap : {2u,3u}) {
        limited.context = OperationContext::create({.max_materialized_bytes=header+cap});
        auto bounded = std::get<DocumentReader>(DocumentReader::open_shared_memory(shared,limited));
        const auto baseline = limited.context->usage().live_allocated_bytes;
        auto result = bounded.stream_list_scalar_path(0,Path{9},out);
        check(cap==2 ? std::get<DocumentError>(result).code==Code::resource_limit :
              !std::get<Info>(result), "map and set identity budget");
        check(limited.context->usage().live_allocated_bytes==baseline,"identity cleanup");
    }
    map.back() = std::byte{65};
    auto duplicate = std::get<DocumentReader>(DocumentReader::open_memory(map));
    check(std::get<DocumentError>(duplicate.stream_list_scalar_path(0,Path{0},out)).code==
          Code::invalid_structure,"unselected set duplicate");
    const auto data = literal({42});
    const std::array values{RecordValueInput{Type::unsigned_integer,data}};
    auto packed = std::get<Bytes>(encode_sequence(Profile::packed,SequenceLayout::fixed,
        Type::unsigned_integer,values,{1,1,1,1,1}));
    auto other = std::get<DocumentReader>(DocumentReader::open_memory(packed));
    check(std::get<DocumentError>(other.stream_list_scalar_path(0,Path{0},out)).code==
          Code::unsupported_feature,"reject Packed");
}

void list_scale(std::uint64_t size) {
    check(size>4096 && size<=(UINT32_MAX-14)/2,"list scale size");
    auto payload = literal({1,0,0,0,6});
    for (unsigned i=0; i<4; ++i) payload.push_back(static_cast<std::byte>((size>>(8*i))&255));
    payload.resize(static_cast<std::size_t>(size)+9,std::byte{'x'});
    const std::array item{RecordValueInput{Type::tuple,payload}};
    auto wire = std::make_shared<const Bytes>(std::get<Bytes>(encode_sequence(
        Profile::standard,SequenceLayout::variable,Type::tuple,item,{1,1,4,1,4})));
    ReadLimits limits;
    limits.max_value_bytes = 4096;
    limits.context = OperationContext::create({.max_output_bytes = size,
        .max_live_allocated_bytes = 128*1024, .max_materialized_bytes = 128});
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_shared_memory(wire,limits));
        const auto baseline = limits.context->usage().live_allocated_bytes;
        check(std::get<DocumentError>(reader.at(0)).code==Code::resource_limit,"item exceeds cap");
        Sink sink;
        std::ostream out(&sink);
        auto info = std::get<Info>(reader.stream_list_scalar_path(0,Path{0},out));
        const auto usage = limits.context->usage();
        check(info && info->type==Type::bytes && info->length==size && sink.count==size &&
              sink.largest<=4096 && usage.output_bytes==size && usage.live_allocated_bytes==baseline,
              "bounded tuple projection");
        std::cout << "list payload=" << size << " peak=" << usage.peak_allocated_bytes
                  << " materialized=" << usage.materialized_bytes << " chunk=" << sink.largest << '\n';
    }
    check(!limits.context->usage().live_allocated_bytes,"list reader release");
}

void verified_paths() {
    auto run = [](const Bytes& bytes, std::uint64_t id, Path path, std::string expected,
                  ReadLimits limits = {}) {
        Forward source(bytes);
        std::istream input(&source);
        std::ostringstream output;
        limits.max_value_bytes = 1;
        auto result = DocumentReader::read_verified_scalar_path(input, bytes.size(), id, path, output, limits);
        check(output.str() == expected, "verified output");
        if (std::holds_alternative<Info>(result)) check(input.get() == '!', "verified boundary");
        return result;
    };
    auto select = [&](const Bytes& bytes, std::uint64_t id, Path path, Type type, std::string expected) {
        auto info = std::get<Info>(run(bytes, id, path, expected));
        check(info && info->type == type && info->length == expected.size(), "verified metadata");
    };
    select(collections, 1, {0}, Type::unsigned_integer, "\1");
    select(collections, 1, {1}, Type::string, "A");
    select(collections, 2, {1}, Type::unsigned_integer, std::string("\0\1", 2));
    select(list, 1, {1,0}, Type::string, "A");
    select(record, 1, {2}, Type::unsigned_integer, "\t");
    select(record, 3, {0}, Type::boolean, "\1");
    select(tagged, 1, {}, Type::unsigned_integer, "*");
    auto empty = list;
    empty.pop_back();
    empty[23] = std::byte{9};
    empty[29] = std::byte{3};
    empty[32] = std::byte{0};
    select(empty, 1, {1,0}, Type::string, "");
    check(!std::get<Info>(run(list, 9, {}, "")) &&
          !std::get<Info>(run(record, 1, {3}, "")), "validated absence");
    auto duplicate = collections;
    duplicate[43] = std::byte{1};
    duplicate[44] = std::byte{0};
    for (auto id : {1u, 9u}) {
        auto error = std::get<DocumentError>(run(duplicate, id, {1}, id == 1 ? "A" : ""));
        check(error.code == Code::invalid_structure && error.offset == 43 && error.field_id == 2,
              "later duplicate invalidates projection");
    }
    auto malformed = list;
    malformed.back() = std::byte{255};
    auto error = std::get<DocumentError>(run(malformed, 1, {0}, "*"));
    check(error.code == Code::invalid_utf8 && error.offset == 33 && error.field_id == 1,
          "validate unselected sibling");
    check(std::get<DocumentError>(run(list, 1, {0,0}, "")).code == Code::invalid_structure,
          "path through scalar");
}

void verified_limits() {
    const std::array<std::uint64_t,1> path{1};
    for (int mode = 0; mode < 8; ++mode) {
        ReadLimits limits;
        limits.max_validation_bytes = mode == 1 ? 14 : 15;
        limits.max_validation_nodes = mode == 2 ? 5 : 6;
        limits.max_value_bytes = 1;
        limits.max_value_depth = mode == 3 ? 0 : 1;
        limits.context = OperationContext::create({.max_output_bytes = mode == 4 ? 0u : 1u,
                                                    .max_materialized_bytes = mode == 5 ? 28u : 29u});
        if (mode == 6) limits.context->cancel();
        Forward source(collections);
        std::istream input(&source);
        std::ostringstream output;
        if (mode == 7) output.setstate(std::ios::badbit);
        auto result = DocumentReader::read_verified_scalar_path(
            input, collections.size(), 1, path, output, limits);
        const auto usage = limits.context->usage();
        check(!usage.live_allocated_bytes, "verified release");
        if (!mode) {
            check(std::get<Info>(result) && output.str() == "A" && usage.output_bytes == 1 &&
                  usage.materialized_bytes == 29 && input.get() == '!', "verified exact budgets");
        } else {
            const auto expected = mode == 6 ? Code::cancelled :
                                  mode == 7 ? Code::io_error : Code::resource_limit;
            check(std::get<DocumentError>(result).code == expected, "verified limit or sink error");
        }
    }
    auto bytes = collections;
    bytes.pop_back();
    bytes.pop_back(); // Forward adds one sentinel, still one byte short.
    Forward short_source(bytes);
    std::istream input(&short_source);
    std::ostringstream output;
    auto result = DocumentReader::read_verified_scalar_path(input, collections.size(), 1, path, output);
    check(std::get<DocumentError>(result).code == Code::truncated_input && output.str() == "A",
          "late short read");
}

void collection_cases() {
    expect_path(collections,1,{1},Type::string,"A");
    expect_path(collections,1,{0},Type::unsigned_integer,"\1");
    expect_path(collections,2,{1},Type::unsigned_integer,std::string("\0\1",2));
    expect_path(collections,1,{UINT64_MAX},std::nullopt,"");
    whole(collections);
    auto duplicate = collections;
    duplicate[43] = std::byte{1};
    duplicate[44] = std::byte{0};
    expect_path(duplicate,2,{1},Type::unsigned_integer,std::string("\1\0",2));
    whole(duplicate,Code::invalid_structure,43,2);
    auto pair = collections;
    pair[27] = std::byte{13};
    pair[28] = std::byte{2};
    const auto extra = literal({3,1,2,5,1,66});
    pair.insert(pair.begin()+35,extra.begin(),extra.end());
    expect_path(pair,1,{2},Type::unsigned_integer,"\2");
    expect_path(pair,1,{3},Type::string,"B");
    whole(pair);
    pair[37] = std::byte{1};
    whole(pair,Code::invalid_structure,37);
    for (const auto* bytes : {&duplicate,&pair}) {
        auto reader = std::get<DocumentReader>(DocumentReader::open_memory(*bytes));
        check(reader.validate_all()->code==Code::invalid_structure,"ordinary duplicate");
    }
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(collections));
    check(!reader.validate_all(),"ordinary collections");
}
Bytes collection(unsigned char type, const Bytes& payload) {
    check(payload.size()<256,"collection fixture length");
    return join({literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,21,0,1,1,type,1,'c',
                          1,1,static_cast<unsigned char>(payload.size())}),payload});
}

void collection_projection() {
    const auto nested = collection(18,literal({1,0,0,19,4,1,5,1,65}));
    expect_path(nested,1,{0},Type::null,"");
    expect_path(nested,1,{1,0},Type::string,"A");
    budgets(nested);
    expect_path(collection(27,literal({18,1,0,0,18,5,1,0,0,6,0})),1,{1,1},Type::bytes,"");
    expect_path(collection(19,literal({0})),1,{0},std::nullopt,"");
    expect_path(collection(18,literal({0})),1,{1},std::nullopt,"");
    expect_path(collection(19,literal({1,8,2,255,255})),1,{0},Type::timestamp,std::string(2,'\xff'));
    expect_path(collection(18,literal({1,9,1,1,0,0})),1,{0},Type::duration,"\1");
    expect_path(collection(19,literal({1,3,9,1,0,0,0,0,0,0,0,0})),1,{0},
                Type::unsigned_integer,std::string("\1",1)+std::string(8,'\0'));

    auto reject = [](const Bytes& bytes, Path path, Code code, std::uint64_t offset,
                     const std::string& prefix = "") {
        for (int mode : {0,1,2}) {
            ReadLimits limits;
            limits.index_fields = mode!=0;
            limits.max_value_bytes = 1;
            std::ostringstream sink;
            Forward buffer(bytes);
            std::istream in(&buffer);
            const auto result = mode==2
                ? DocumentReader::read_streamed_scalar_path(in,bytes.size(),1,path,sink,limits)
                : std::get<DocumentReader>(DocumentReader::open_memory(bytes,limits)).stream_scalar_path(1,path,sink);
            auto error = std::get_if<DocumentError>(&result);
            check(error && error->code==code && error->offset==offset && error->field_id==1 &&
                  sink.str()==prefix, "collection path diagnostic");
        }
    };
    reject(nested,{0,0},Code::invalid_structure,27);
    reject(collection(19,literal({1,5,1,255})),{0},Code::invalid_utf8,27);
    reject(collection(19,literal({1,8,0})),{0},Code::invalid_structure,27);
    reject(collection(19,literal({1,17,1,0})),{0},Code::unsupported_feature,27);
    reject(collection(18,literal({1,17,1,0,0,0})),{0},Code::unsupported_feature,27);
    reject(collection(18,literal({1,0,0})),{1},Code::truncated_input,27);
    reject(collection(18,literal({1,5,1,65,6,1})),{0},Code::truncated_input,30,"A");
    reject(collection(19,literal({1,5,1,65,0})),{0},Code::invalid_structure,28,"A");
}

void identities() {
    // Member 2 begins at byte 28. Its payload starts at 30.
    for (unsigned char type : std::array<unsigned char,3>{2,8,9}) {
        for (unsigned char value : std::array<unsigned char,2>{0,255}) {
            const auto bytes = collection(19,literal({2,type,1,value,type,2,value,value}));
            whole(bytes,Code::invalid_structure,30);
            auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
            check(reader.validate_all()->offset==30,"ordinary sign extension");
        }
        whole(collection(19,literal({2,type,1,255,type,2,255,0})));
    }
    whole(collection(19,literal({2,3,1,0,3,10,0,0,0,0,0,0,0,0,0,0})),Code::invalid_structure,30);
    whole(collection(19,literal({2,0,0,0,0})),Code::invalid_structure,29);
    whole(collection(19,literal({2,5,1,65,5,1,65})),Code::invalid_structure,30);
    whole(collection(19,literal({2,6,1,255,6,1,255})),Code::invalid_structure,30);
    whole(collection(19,literal({1,1,1,2})),Code::invalid_structure,27);
    whole(collection(19,literal({1,5,1,255})),Code::invalid_utf8,27);
    whole(collection(19,literal({1,17,1,0})),Code::unsupported_feature,27);
    whole(collection(18,literal({1,17,1,0,0,0})),Code::unsupported_feature,27);
    whole(collection(18,literal({1,0,0})),Code::truncated_input,27);
    whole(collection(18,literal({0,0})),Code::invalid_structure,25);
    whole(collection(18,literal({1,0,0,5,1,255})),Code::invalid_utf8,29);
    whole(collection(19,literal({8,0,0,1,1,0,2,1,0,3,1,0,8,1,0,9,1,0,5,1,0,6,1,0})));
    whole(collection(19,literal({0})));
    whole(collection(18,literal({0})));
    // The repeated key belongs to a different collection.
    whole(collection(27,literal({18,1,0,0,18,5,1,0,0,0,0})));
    whole(collection(18,literal({1,0,0,16,1,0})));
    whole(collection(18,literal({1,0,0,19,5,2,0,0,0,0})),Code::invalid_structure,34);
}

void collection_limits() {
    for (int scenario=0; scenario<7; ++scenario) {
        ReadLimits limits;
        limits.max_validation_bytes = scenario==1 ? 14 : 15;
        limits.max_validation_nodes = scenario==2 ? 5 : 6;
        limits.max_canonical_work = scenario==3 ? 3 : 4;
        limits.max_value_depth = scenario==4 ? 0 : 1;
        limits.max_value_bytes = 1;
        // Registry header 25 plus four bytes retained for the three identities.
        limits.context = OperationContext::create({.max_materialized_bytes=scenario==5 ? 28u : 29u});
        const auto ctx = limits.context;
        if (scenario==6) limits.trace_read = [&](auto pos,auto){ if (pos==43) ctx->cancel(); };
        {
            auto reader = std::get<DocumentReader>(DocumentReader::open_memory(collections,limits));
            auto before = ctx->usage().live_allocated_bytes;
            auto error = reader.validate_nested_fields();
            if (scenario==0)
                check(!error && ctx->usage().materialized_bytes==29,"exact identity budget");
            else check(error && error->code==(scenario==6 ? Code::cancelled : Code::resource_limit),
                       "identity limit");
            check(ctx->usage().live_allocated_bytes==before,"identity release");
        }
        check(!ctx->usage().live_allocated_bytes,"collection reader release");
    }
    ReadLimits limits;
    limits.max_fields = 1;
    const auto map = collection(18,literal({1,0,0,0,0}));
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(map,limits));
    check(reader.validate_nested_fields()->code==Code::resource_limit,"pair count expansion");
}
void collection_import(const fs::path& dir) {
    check(fs::create_directory(dir),"collection directory");
    const auto dst = dir/"map.ddm";
    ReadLimits limits;
    limits.context = OperationContext::create();
    auto attempt = [&](const Bytes& bytes) {
        Forward source(bytes);
        std::istream in(&source);
        auto error = import_standard_fields(dst,in,bytes.size(),limits);
        auto usage = limits.context->usage();
        check(!usage.temp_storage_bytes && !usage.live_allocated_bytes,"collection stage release");
        return error;
    };
    auto bad = collections;
    bad[43] = std::byte{1};
    bad[44] = std::byte{0};
    check(attempt(bad)->code==Code::invalid_structure && fs::is_empty(dir),"duplicate import");
    bad = collections;
    bad[34] = std::byte{255};
    check(attempt(bad)->code==Code::invalid_utf8 && fs::is_empty(dir),"invalid map value");
    limits.trace_read = [&](auto offset,auto){ if (offset==43) limits.context->cancel(); };
    check(attempt(collections)->code==Code::cancelled && fs::is_empty(dir),"cancelled map import");
    limits.trace_read = {};
    limits.context = OperationContext::create();
    check(!attempt(collections),"collection retry");
    check(attempt(target)->code==Code::destination_exists,"collection collision");
    std::ifstream file(dst,std::ios::binary);
    std::ostringstream bytes;
    bytes << file.rdbuf();
    file.close();
    check(bytes.str()==std::string(reinterpret_cast<const char*>(collections.data()),collections.size()) &&
          fs::remove(dst) && fs::remove(dir),"exact collection import");
}

void project_map_file(const fs::path& file, std::uint64_t size, bool large_key) {
    const auto key_length = large_key ? size : 1;
    const auto value_length = large_key ? 1 : size;
    for (bool key : {true,false}) for (bool forward : {false,true}) {
        const auto expected = key ? key_length : value_length;
        const auto skip = key ? 50+key_length : 45;
        const auto skipped = key ? value_length : key_length;
        const Path path{key ? 0u : 1u};
        ReadLimits limits;
        limits.max_value_bytes = 4096;
        limits.context = OperationContext::create({.max_live_allocated_bytes=128*1024,.max_materialized_bytes=128});
        std::uint64_t reads = 0;
        limits.trace_read = [&](std::uint64_t pos,std::size_t length) {
            check(length<=4096 && (pos+length<=skip || pos>=skip+skipped),"MAP skip");
            reads += length;
        };
        Sink sink;
        sink.expected = key ? 'k' : 'v';
        std::ostream output(&sink);
        Info info;
        if (forward) {
            MeteredFile source;
            check(source.open(file,std::ios::in|std::ios::binary)!=nullptr,"MAP file");
            std::istream in(&source);
            info = std::get<Info>(DocumentReader::read_streamed_scalar_path(in,size+51,1,path,output,limits));
            check(in.peek()==std::istream::traits_type::eof() && source.largest==4096,"MAP input");
        } else {
            auto reader = std::get<DocumentReader>(DocumentReader::open_file(file,limits));
            info = std::get<Info>(reader.stream_scalar_path(1,path,output));
            check(reads==expected+50,"MAP traffic");
        }
        const auto usage = limits.context->usage();
        check(info && info->type==Type::bytes && info->length==expected && sink.count==expected &&
              sink.largest<=4096 && usage.output_bytes==expected && !usage.live_allocated_bytes &&
              !usage.peak_temp_storage_bytes,"MAP bounded output");
        std::cout << "map_key=" << key << " forward=" << forward << " selected=" << expected
                  << " traced=" << reads << " peak=" << usage.peak_allocated_bytes << '\n';
    }
}

void map_scale(const fs::path& dir,std::uint64_t size) {
    check(size>4096 && size<=UINT32_MAX-15 && fs::create_directory(dir),"map scale");
    const auto file = dir/"large.ddm";
    for (bool large_key : {false,true}) {
        std::ofstream out(file,std::ios::binary);
        const auto prefix = literal({68,68,77,0,1,1,1,0,1,1,4,1,4,0,27,0,
            1,0,0,0,1,18,1,0,0,0,'m',1,0,0,0,1});
        out.write(reinterpret_cast<const char*>(prefix.data()),static_cast<std::streamsize>(prefix.size()));
        auto put = [&](std::uint64_t n) {
            for (unsigned i=0;i<4;++i) out.put(static_cast<char>((n>>(8*i))&255));
        };
        put(15+size);
        put(1);
        for (bool key : {true,false}) {
            out.put(6);
            const auto length = key==large_key ? size : 1;
            put(length);
            const std::string block(4096,key ? 'k' : 'v');
            for (std::uint64_t pos=0;pos<length;pos+=4096)
                out.write(block.data(),static_cast<std::streamsize>(std::min<std::uint64_t>(length-pos,4096)));
        }
        out.close();
        check(out.good() && fs::file_size(file)==size+51,"map size");
        project_map_file(file,size,large_key);
        if (!large_key) {
            scale_whole(file,size+51);
        } else {
            ReadLimits limits;
            limits.context = OperationContext::create({.max_live_allocated_bytes=128*1024,.max_materialized_bytes=128});
            limits.trace_read = [](auto pos,auto){ check(pos<45,"oversized key read"); };
            auto reader = std::get<DocumentReader>(DocumentReader::open_file(file,limits));
            auto error = reader.validate_nested_fields();
            check(error && error->code==Code::resource_limit && error->offset==45,"oversized identity");
        }
        check(fs::remove(file),"map file cleanup");
    }
    check(fs::remove(dir),"map scale cleanup");
}
// ddm-conformance 8821845, scalar-values.md.
const auto numbers = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,33,0,
    4,1,4,1,'f',2,7,1,'d',3,8,1,'t',4,9,1,'n',
    4,1,4,0,0,128,63,2,5,2,57,48,1,253,3,1,255,4,1,1});

std::string raw_bytes(const Bytes& bytes) {
    return std::string(reinterpret_cast<const char*>(bytes.data()),bytes.size());
}

void decimal_widths() {
    for (unsigned char width=1; width<=8; ++width) {
        const auto header = static_cast<unsigned char>(19+2*width);
        auto bytes = literal({68,68,77,0,1,1,1,0,1,1,width,1,width,0,header,0});
        auto count = [&](unsigned char n) {
            bytes.push_back(std::byte{n});
            bytes.insert(bytes.end(),width-1,std::byte{0});
        };
        count(1);
        bytes.insert(bytes.end(),{std::byte{1},std::byte{7}});
        count(1);
        bytes.push_back(std::byte{'d'});
        count(1);
        bytes.push_back(std::byte{1});
        const auto len = bytes.size();
        count(static_cast<unsigned char>(2*width+2));
        const auto start = bytes.size();
        count(1);
        bytes.push_back(std::byte{255});
        count(1);
        bytes.push_back(std::byte{0});
        whole(bytes);
        expect_path(bytes,1,{},Type::decimal,raw_bytes(bytes).substr(start));
        auto huge = bytes;
        std::fill_n(huge.begin()+static_cast<std::ptrdiff_t>(start),width,std::byte{255});
        whole(huge,Code::truncated_input,start+width);
        bytes.resize(bytes.size()-2);
        bytes[len] = std::byte{static_cast<unsigned char>(2*width)};
        whole(bytes,Code::truncated_input,start+width+1);
    }
}

// ddm-conformance 8821845, type-registry.md.
const auto count300 = literal({
    0x44,0x44,0x4D,0x00,0x01,0x01,0x01,0x00,0x01,0x02,0x01,0x01,0x01,0x00,0x62,0x00,
    0x01,0x01,0x2C,0x01,0x01,0x63,0x02,0x00,0x01,0x45,0x00,0x00,0x00,0x01,0x10,0x11,
    0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19,0x1A,0x1B,0x1C,0x1D,0x1E,0x1F,0x07,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x2C,0x01,0x00,0x01,0x02,0x03,0x04,0x05,
    0x06,0x07,0x08,0x09,0x0A,0x0B,0x0C,0x0D,0x0E,0x0F,0x03,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x03,0x08,0x05,0x6F,0x72,0x67,0x2E,0x74,0x65,0x73,0x74,0x43,0x6F,0x75,
    0x6E,0x74,0x01,0x01,0x02,0x2A,0x00});
const auto total400 = literal({
    0x44,0x44,0x4D,0x00,0x01,0x01,0x01,0x00,0x01,0x02,0x01,0x01,0x01,0x00,0x62,0x00,
    0x01,0x01,0x90,0x01,0x01,0x63,0x02,0x00,0x01,0x45,0x00,0x00,0x00,0x01,0x10,0x11,
    0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19,0x1A,0x1B,0x1C,0x1D,0x1E,0x1F,0x07,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x90,0x01,0x00,0x01,0x02,0x03,0x04,0x05,
    0x06,0x07,0x08,0x09,0x0A,0x0B,0x0C,0x0D,0x0E,0x0F,0x03,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x03,0x08,0x05,0x6F,0x72,0x67,0x2E,0x74,0x65,0x73,0x74,0x54,0x6F,0x74,
    0x61,0x6C,0x01,0x01,0x01,0x2A});
const auto other300 = literal({
    0x44,0x44,0x4D,0x00,0x01,0x01,0x01,0x00,0x01,0x02,0x01,0x01,0x01,0x00,0x63,0x00,
    0x01,0x01,0x2C,0x01,0x01,0x63,0x02,0x00,0x01,0x46,0x00,0x00,0x00,0x01,0x10,0x11,
    0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19,0x1A,0x1B,0x1C,0x1D,0x1E,0x1F,0x07,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x2C,0x01,0x00,0x01,0x02,0x03,0x04,0x05,
    0x06,0x07,0x08,0x09,0x0A,0x0B,0x0C,0x0D,0x0E,0x0F,0x03,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x03,0x09,0x05,0x6F,0x72,0x67,0x2E,0x6F,0x74,0x68,0x65,0x72,0x43,0x6F,
    0x75,0x6E,0x74,0x01,0x01,0x01,0x2A});

void registry_fields() {
    for (const auto* doc : {&count300,&total400,&other300}) {
        const auto id = doc==&total400 ? 400u : 300u;
        const auto type = static_cast<Type>(id);
        const auto payload = doc==&count300 ? std::string("*\0",2) : std::string("*");
        whole(*doc);
        expect_path(*doc,1,{},type,payload);
        {
            Forward source(*doc);
            std::istream input(&source);
            std::ostringstream output;
            auto selected = std::get<Info>(DocumentReader::read_verified_scalar_path(
                input, doc->size(), 1, {}, output));
            check(selected && selected->type == type && output.str() == payload &&
                  input.get() == '!', "verified registered identity");
        }
        auto reader = std::get<DocumentReader>(DocumentReader::open_memory(*doc));
        auto def = reader.type_definition(id);
        const auto ordinary = std::get<std::optional<FieldValue>>(reader.field(1));
        check(def && def->base==Type::unsigned_integer && def->revision==3 &&
              def->name_space==(doc==&other300 ? "org.other" : "org.test") &&
              ordinary && ordinary->type==type && raw_bytes(ordinary->bytes)==payload &&
              !reader.validate_all() && !reader.validate_scalar_fields(),"registry parity");
        for (int mode : {0,1,2}) {
            ReadLimits limits;
            limits.index_fields = mode!=0;
            limits.max_value_bytes = 1;
            Forward source(*doc);
            std::istream input(&source);
            std::ostringstream out;
            auto result = mode==2
                ? DocumentReader::read_streamed_scalar_field(input,doc->size(),1,out,limits)
                : std::get<DocumentReader>(DocumentReader::open_memory(*doc,limits)).stream_scalar_field(1,out);
            const auto info = std::get<Info>(result);
            check(info && info->type==type && info->length==payload.size() && out.str()==payload &&
                  (mode!=2 || input.get()=='!'),"registered direct scalar");
        }
    }
}

// Local derivatives of count300. The definition's base is at 82.
// The static field starts at 99, with payload at 101.
Bytes registered(unsigned char base, const Bytes& payload, unsigned char declaration=0) {
    auto doc = count300;
    if (declaration) {
        doc[18] = std::byte{declaration};
        doc[19] = std::byte{0};
    }
    doc[82] = std::byte{base};
    doc.resize(101);
    check(payload.size()<256,"registered fixture size");
    doc[100] = static_cast<std::byte>(payload.size());
    return join({doc,payload});
}

void registry_cases() {
    const auto local = static_cast<Type>(300);
    const auto dynamic = registered(5,literal({44,1,226,130,172}),27);
    whole(dynamic);
    expect_path(dynamic,1,{},local,"\xe2\x82\xac");
    const auto list_value = registered(3,literal({1,44,1,1,42}),17);
    whole(list_value);
    expect_path(list_value,1,{0},local,"*");
    expect_path(list_value,1,{1},{},"");
    const auto map_value = registered(5,literal({1,0,0,0,44,1,1,65}),18);
    whole(map_value);
    expect_path(map_value,1,{1},local,"A");
    whole(registered(3,literal({1,44,1,1,42}),19),Code::unsupported_feature,105);
    whole(registered(3,literal({1,44,1,1,42,0,0,0}),18),Code::unsupported_feature,105);
    whole(registered(5,literal({255})),Code::invalid_utf8,101);
    whole(registered(1,literal({2})),Code::invalid_structure,101);
    whole(registered(4,literal({1,2,3})),Code::invalid_structure,101);
    whole(registered(7,literal({1,1,0})),Code::invalid_structure,104);
    const auto sequence = registered(17,literal({2,3,0,1,42,5,0,1,255}));
    expect_path(sequence,1,{0},Type::unsigned_integer,"*");
    whole(sequence,Code::invalid_utf8,109);
    const auto choice = registered(25,literal({5,0,1,65}));
    whole(choice);
    expect_path(choice,1,{0},Type::string,"A");
    auto object = registered(16,literal({1,2,1,42}));
    object[14] = std::byte{103};
    object[16] = std::byte{2};
    const auto field = literal({2,3,0,1,'u'});
    object.insert(object.begin()+22,field.begin(),field.end());
    whole(object);
    expect_path(object,1,{2},Type::unsigned_integer,"*");
    auto absent = count300;
    absent[18] = std::byte{45};
    whole(absent,Code::unsupported_feature,101);
    absent = count300;
    absent[24] = std::byte{0};
    whole(absent,Code::unsupported_feature,101);
    whole(registered(3,literal({45,1,42}),27),Code::unsupported_feature,101);
    auto wide = registered(3,literal({44,1,0,0,1,0,0,0,42}),27);
    wide[9] = std::byte{8};
    wide[14] = std::byte{104};
    wide.insert(wide.begin()+20,6,std::byte{0});
    whole(wide,Code::unsupported_feature,107);
    const auto bytes = registered(6,literal({42}));
    std::ostringstream sink;
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    check(std::get<DocumentError>(reader.stream_bytes_field(1,sink)).code==Code::unsupported_feature &&
          sink.str().empty(),"custom bytes retain identity");
    for (int i=0;i<5;++i) {
        ReadLimits limits;
        limits.max_value_depth = i==0 ? 0 : 1;
        limits.max_canonical_work = i==1 ? 0 : 1;
        limits.max_validation_nodes = i==2 ? 1 : 2;
        limits.context = OperationContext::create({.max_output_bytes=0});
        {
            auto r = std::get<DocumentReader>(DocumentReader::open_memory(choice,limits));
            if (i==3) limits.context->cancel();
            auto error = r.validate_nested_fields();
            if (i==4) {
                check(!error,"exact registered bounds");
                auto result = r.stream_scalar_path(1,Path{0},sink);
                check(std::get<DocumentError>(result).code==Code::resource_limit && sink.str().empty(),
                      "registered output cap");
            } else check(error && error->code==(i==3 ? Code::cancelled : Code::resource_limit),
                         "registered limits");
        }
        check(!limits.context->usage().live_allocated_bytes,"registry release");
    }
}

void registered_imports(const fs::path& dir) {
    check(fs::create_directory(dir),"registry directory");
    const auto dst = dir/"new.ddm";
    auto attempt = [&](const Bytes& doc) {
        Forward source(doc);
        std::istream input(&source);
        ReadLimits limits;
        limits.max_value_bytes = 1;
        limits.context = OperationContext::create();
        auto error = import_standard_fields(dst,input,doc.size(),limits);
        const auto usage = limits.context->usage();
        check(!usage.live_allocated_bytes && !usage.temp_storage_bytes,"registered stage release");
        if (!error) check(input.get()=='!',"import boundary");
        return error;
    };
    auto error = attempt(registered(5,literal({255})));
    check(error && error->code==Code::invalid_utf8 && error->offset==101 && error->field_id==1 &&
          fs::is_empty(dir),"registered import rollback");
    for (const auto* doc : {&count300,&total400,&other300}) {
        check(!attempt(*doc),"registered retry");
        auto occupied = attempt(tagged);
        check(occupied && occupied->code==Code::destination_exists,"registered collision");
        std::ifstream file(dst,std::ios::binary);
        std::ostringstream bytes;
        bytes << file.rdbuf();
        file.close();
        check(bytes.str()==raw_bytes(*doc) && fs::remove(dst) && fs::is_empty(dir),"registered exact import");
    }
    check(fs::remove(dir),"registered cleanup");
}

void large_registered(const fs::path& dir,std::uint64_t size) {
    check(size>4096 && size<=UINT32_MAX && fs::create_directory(dir),"large registered directory");
    const auto file = dir/"input.ddm";
    // Widen registry count and name LEN. Feature envelope lengths are fixed.
    Bytes header(count300.begin(),count300.begin()+98);
    header[10] = header[12] = std::byte{4};
    header[14] = std::byte{104};
    header[82] = std::byte{5};
    header.insert(header.begin()+21,3,std::byte{0});
    header.insert(header.begin()+17,3,std::byte{0});
    {
        std::ofstream out(file,std::ios::binary);
        out << raw_bytes(header);
        out.write("\1\0\0\0\1",5);
        for (unsigned i=0;i<4;++i) out.put(static_cast<char>((size>>(8*i))&255));
        const std::string block(4096,'x');
        for (std::uint64_t i=0;i<size;i+=4096)
            out.write(block.data(),static_cast<std::streamsize>(std::min<std::uint64_t>(size-i,4096)));
        out.close();
        check(out.good() && fs::file_size(file)==size+113,"large registry size");
    }
    scale_whole(file,size+113);
    for (bool forward : {false,true}) {
        ReadLimits limits;
        limits.max_value_bytes = 4096;
        limits.context = OperationContext::create({.max_live_allocated_bytes=128*1024,.max_materialized_bytes=128});
        Sink sink;
        std::ostream out(&sink);
        Info info;
        if (forward) {
            MeteredFile source;
            check(source.open(file,std::ios::in|std::ios::binary)!=nullptr,"registered source");
            std::istream in(&source);
            info = std::get<Info>(DocumentReader::read_streamed_scalar_field(in,size+113,1,out,limits));
            check(in.peek()==std::istream::traits_type::eof() && source.largest==4096,"registered input");
        } else {
            auto r = std::get<DocumentReader>(DocumentReader::open_file(file,limits));
            info = std::get<Info>(r.stream_scalar_path(1,{},out));
        }
        auto usage = limits.context->usage();
        check(info && info->type==static_cast<Type>(300) && info->length==size && sink.count==size &&
              sink.largest==4096 && !usage.live_allocated_bytes && !usage.peak_temp_storage_bytes,
              "registered projection");
        std::cout << "registered=" << size << " forward=" << forward << " peak=" << usage.peak_allocated_bytes
                  << " materialized=" << usage.materialized_bytes << '\n';
    }
    check(fs::remove(file) && fs::remove(dir),"registered scale cleanup");
}

void opaque_fields() {
    const auto opaque = raw_bytes(literal({170,187}));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(tagged));
    check(!reader.validate_all() && !reader.validate_scalar_fields(),"direct dynamic validation");
    const auto value = std::get<std::optional<FieldValue>>(reader.field(2));
    check(value && value->type==Type::opaque && raw_bytes(value->bytes)==opaque &&
          std::get<DocumentError>(reader.canonical_bytes(*value)).code==Code::unsupported_feature,
          "ordinary opaque contract");
    auto direct = [](const Bytes& doc, std::uint64_t id, std::optional<Type> type, std::string expected,
                     std::optional<Code> code = {}, std::uint64_t offset = 0) {
        for (int mode : {0,1,2}) {
            ReadLimits limits;
            limits.index_fields = mode!=0;
            limits.max_value_bytes = 1;
            Forward buffer(doc);
            std::istream input(&buffer);
            std::ostringstream sink;
            auto result = mode==2
                ? DocumentReader::read_streamed_scalar_field(input,doc.size(),id,sink,limits)
                : std::get<DocumentReader>(DocumentReader::open_memory(doc,limits)).stream_scalar_field(id,sink);
            if (code) {
                const auto* error = std::get_if<DocumentError>(&result);
                check(error && error->code==*code && error->offset==offset && error->field_id==id &&
                      sink.str().empty(),"direct tag error");
            } else {
                const auto info = std::get<Info>(result);
                check(info.has_value()==type.has_value() && (!info || (info->type==*type &&
                      info->length==expected.size())) && sink.str()==expected &&
                      (mode!=2 || input.get()=='!'),"direct opaque payload");
            }
        }
    };
    direct(tagged,1,Type::unsigned_integer,"*");
    direct(tagged,2,Type::opaque,opaque);
    expect_path(tagged,2,{},Type::opaque,opaque);
    direct(collection(26,{}),1,Type::opaque,"");
    direct(collection(27,literal({26})),1,Type::opaque,"");
    direct(collection(27,literal({26})),2,{},"");
    const auto wide = literal({68,68,77,0,1,1,1,0,1,2,1,1,1,0,22,0,
                               1,1,27,0,1,'d',1,1,5,26,0,0,255,128});
    whole(wide);
    direct(wide,1,Type::opaque,std::string("\0\xff\x80",3));
    auto bad = wide;
    bad[24] = std::byte{1};
    bad.resize(26);
    direct(bad,1,{},"",Code::truncated_input,25);
    whole(bad,Code::truncated_input,25);
    bad = wide;
    bad[26] = std::byte{1};
    direct(bad,1,{},"",Code::unsupported_feature,25);
    bad = tagged;
    bad[28] = std::byte{27};
    direct(bad,1,{},"",Code::unsupported_feature,28);
    direct(collection(27,literal({1,2})),1,{},"",Code::invalid_structure,25);
    direct(collection(27,literal({21,1})),1,{},"",Code::unsupported_feature,25);
    const auto nested = collection(27,literal({17,1,26,2,170,187}));
    whole(nested);
    expect_path(nested,1,{0},Type::opaque,opaque);
    direct(nested,1,{},"",Code::unsupported_feature,25);
    check(std::get<DocumentReader>(DocumentReader::open_memory(nested)).validate_scalar_fields()->code==
          Code::unsupported_feature,"direct composites denied");
    whole(collection(19,literal({1,26,0})),Code::unsupported_feature,27);
    whole(collection(18,literal({1,26,0,0,0})),Code::unsupported_feature,27);
    auto legacy = collection(26,{});
    legacy[5] = std::byte{0};
    direct(legacy,1,{},"",Code::unsupported_feature,24);
    for (const auto& doc : {collection(26,{}),collection(27,literal({6,1}))}) {
        std::ostringstream out;
        auto r = std::get<DocumentReader>(DocumentReader::open_memory(doc));
        check(std::get<DocumentError>(r.stream_bytes_field(1,out)).code==Code::unsupported_feature &&
              out.str().empty(),"strict byte-only lookup");
    }
    for (bool cancel : {false,true}) {
        ReadLimits limits;
        limits.context = OperationContext::create({.max_output_bytes=1});
        {
            auto r = std::get<DocumentReader>(DocumentReader::open_memory(wide,limits));
            if (cancel) limits.context->cancel();
            std::ostringstream out;
            auto result = r.stream_scalar_field(1,out);
            check(std::get<DocumentError>(result).code==(cancel ? Code::cancelled : Code::resource_limit) &&
                  out.str().empty(),"opaque output limit");
        }
        check(!limits.context->usage().live_allocated_bytes,"opaque leases");
    }
}

void numeric_fields() {
    decimal_widths();
    whole(numbers);
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(numbers));
    check(!reader.validate_all() && !reader.validate_scalar_fields(),"ordinary numeric fixture");
    constexpr std::array types{Type::floating,Type::decimal,Type::timestamp,Type::duration};
    constexpr std::array<std::size_t,4> offsets{36,42,49,52}, sizes{4,5,1,1};
    for (std::size_t i=0;i<types.size();++i) {
        const auto expected = raw_bytes(numbers).substr(offsets[i],sizes[i]);
        expect_path(numbers,i+1,{},types[i],expected);
        for (int mode : {0,1,2}) {
            ReadLimits limits;
            limits.index_fields = mode!=0;
            limits.max_value_bytes = 1;
            Forward source(numbers);
            std::istream input(&source);
            std::ostringstream out;
            const auto result = mode==2
                ? DocumentReader::read_streamed_scalar_field(input,numbers.size(),i+1,out,limits)
                : std::get<DocumentReader>(DocumentReader::open_memory(numbers,limits)).stream_scalar_field(i+1,out);
            const auto info = std::get<Info>(result);
            check(info && info->type==types[i] && info->length==sizes[i] && out.str()==expected &&
                  (mode!=2 || input.get()=='!'),"direct numeric payload");
        }
    }
    std::ostringstream out;
    check(std::get<DocumentError>(reader.stream_bytes_field(2,out)).code==Code::unsupported_feature &&
          out.str().empty(),"DECIMAL is not BYTES");
    auto bad = numbers;
    bad[45] = std::byte{0};
    whole(bad,Code::invalid_structure,46,2);
    const auto ordinary = std::get<DocumentReader>(DocumentReader::open_memory(bad)).validate_all();
    check(ordinary && ordinary->code==Code::invalid_structure && ordinary->offset==46,"decimal parity");
    expect_path(bad,3,{},Type::timestamp,"\xff");
    bad = numbers;
    bad[35] = std::byte{3};
    bad.erase(bad.begin()+39);
    whole(bad,Code::invalid_structure,36);
    for (const auto& bits : {literal({0,0,0,128}),literal({1,0,0,0}),literal({0,0,128,127}),
                             literal({1,0,128,255}),literal({1,0,0,0,0,0,240,127})}) {
        const auto doc = collection(4,bits);
        whole(doc);
        expect_path(doc,1,{},Type::floating,raw_bytes(bits));
    }
    for (unsigned char type : std::array<unsigned char,2>{8,9}) {
        whole(collection(type,{}),Code::invalid_structure,24);
        expect_path(collection(type,Bytes(17,std::byte{255})),1,{},static_cast<Type>(type),std::string(17,'\xff'));
    }
    whole(collection(19,literal({1,4,4,0,0,0,0})),Code::unsupported_feature,27);
    whole(collection(18,literal({1,7,4,1,1,1,1,0,0})),Code::unsupported_feature,27);
    whole(collection(7,{}),Code::truncated_input,24);
    whole(collection(7,literal({0})),Code::invalid_structure,25);
    whole(collection(7,literal({2,1})),Code::truncated_input,25);
    whole(collection(7,literal({1,1})),Code::truncated_input,26);
    whole(collection(7,literal({1,1,1})),Code::truncated_input,27);
    whole(collection(7,literal({1,1,1,1,0})),Code::invalid_structure,28);
    const auto dynamic = collection(27,literal({17,1,7,4,1,1,1,2}));
    whole(dynamic);
    expect_path(dynamic,1,{0},Type::decimal,"\1\1\1\2");
    auto legacy = numbers;
    legacy[5] = std::byte{0};
    auto old = DocumentReader::open_memory(legacy);
    if (auto* r = std::get_if<DocumentReader>(&old))
        check(std::get<DocumentError>(r->stream_scalar_field(1,out)).code==Code::unsupported_feature,
              "1.0 numeric rejection");
    else check(std::get<DocumentError>(old).code==Code::unsupported_feature,"1.0 descriptor rejection");
}

void whole_cases() {
    whole(list);
    whole(record);
    whole(target);
    whole(literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,21,0,
        1,1,17,1,'x',1,1,7,2,17,1,0,20,1,0}));
    auto bad = list;
    bad[33] = std::byte{255};
    whole(bad,Code::invalid_utf8,33);
    bad = record;
    bad.back() = std::byte{2};
    whole(bad,Code::invalid_structure,40,3);
    bad = tagged;
    bad[28] = std::byte{27};
    whole(bad,Code::unsupported_feature,28);
    whole(tagged);
    bad = list;
    bad[24] = std::byte{3};
    whole(bad,Code::truncated_input,34);
    bad = list;
    bad[24] = std::byte{1};
    whole(bad,Code::invalid_structure,28);
    bad = record;
    bad[33] = std::byte{4};
    whole(bad,Code::invalid_structure,33);
    bad = record;
    bad[31] = std::byte{7};
    bad[32] = std::byte{2};
    bad.insert(bad.begin()+36,{std::byte{2},std::byte{1},std::byte{7}});
    whole(bad,Code::invalid_structure,36);
    bad = list;
    bad[32] = std::byte{2};
    whole(bad,Code::truncated_input,33);
}

void whole_limits() {
    for (int test=0; test<6; ++test) {
        ReadLimits limits;
        limits.max_validation_bytes = test==1 ? 9 : 10;
        limits.max_validation_nodes = test==2 ? 3 : 4;
        limits.max_value_depth = test==3 ? 1 : 2;
        limits.max_canonical_work = test==4 ? 2 : 3;
        limits.context = OperationContext::create({.max_output_bytes=0});
        const auto ctx = limits.context;
        if (test==5) limits.trace_read = [&](auto offset,auto){ if (offset==27) ctx->cancel(); };
        {
            auto reader = std::get<DocumentReader>(DocumentReader::open_memory(list,limits));
            const auto before = ctx->usage().live_allocated_bytes;
            auto error = reader.validate_nested_fields();
            if (test==0) check(!error, "full exact budgets");
            else check(error && error->code==(test==5 ? Code::cancelled : Code::resource_limit),
                       "whole traversal limit");
            check(ctx->usage().live_allocated_bytes==before && !ctx->usage().output_bytes,
                  "whole scratch release");
        }
        check(!ctx->usage().live_allocated_bytes, "whole reader release");
    }
    ReadLimits limits;
    limits.max_validation_bytes = 6; // RECORD 4 plus UNION 3.
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(record,limits));
    check(reader.validate_nested_fields()->code==Code::resource_limit, "common root byte limit");
    check(std::get<DocumentReader>(DocumentReader::open_memory(list)).validate_scalar_fields()->code==
          Code::unsupported_feature, "direct validation stays strict");
}
void imports(const fs::path& dir) {
    check(fs::create_directory(dir), "fresh import directory");
    const auto dst = dir / "fields.ddm";
    ReadLimits limits;
    limits.max_value_bytes = 1;
    const auto reject = [&](const Bytes& bytes, Code reason, bool untouched=false) {
        Forward source(bytes);
        std::istream input(&source);
        const auto error = import_standard_fields(dst,input,list.size(),limits);
        check(error && error->code==reason && fs::is_empty(dir) && (!untouched || input.get()=='D'),
              "rejected import");
        const auto usage = limits.context->usage();
        check(!usage.temp_storage_bytes && !usage.live_allocated_bytes, "import cleanup");
    };
    for (int test=0; test<4; ++test) {
        OperationLimits cap;
        if (test==0) cap.max_input_bytes = 67;
        if (test==1) cap.max_output_bytes = 33;
        if (test==2) cap.max_temp_storage_bytes = 33;
        limits.max_file_bytes = test==3 ? 33 : 34;
        limits.context = OperationContext::create(cap);
        reject(list,Code::resource_limit,true);
    }
    limits.context = OperationContext::create();
    limits.max_file_bytes = 34;
    Forward original(list);
    std::istream in(&original);
    check(import_standard_fields(dir/".."/"bad",in,34,limits)->code==Code::io_error &&
          in.get()=='D', "import path preflight");
    auto bad = list;
    bad.resize(30);
    reject(bad,Code::truncated_input);
    bad = list;
    bad[33] = std::byte{255};
    reject(bad,Code::invalid_utf8);
    limits.max_validation_nodes = 3;
    reject(list,Code::resource_limit);
    limits.max_validation_nodes = 4;
    auto ctx = OperationContext::create();
    limits.context = ctx;
    limits.trace_read = [&](auto,auto){ if (ctx->usage().temp_storage_bytes==34) ctx->cancel(); };
    reject(list,Code::cancelled);
    limits.trace_read = {};
    limits.context = OperationContext::create({.max_input_bytes=68,.max_output_bytes=34,.max_temp_storage_bytes=34});
    Forward fresh(list);
    std::istream retry(&fresh);
    check(!import_standard_fields(dst,retry,34,limits) && retry.get()=='!', "import exact limits");
    const auto usage = limits.context->usage();
    check(usage.peak_temp_storage_bytes==34 && usage.input_bytes==68 && usage.output_bytes==34 &&
          !usage.live_allocated_bytes && !usage.temp_storage_bytes, "import charges");
    Forward other(record);
    std::istream collision(&other);
    check(import_standard_fields(dst,collision,record.size())->code==Code::destination_exists,
          "import collision");
    std::ifstream file(dst,std::ios::binary);
    std::ostringstream saved;
    saved << file.rdbuf();
    file.close();
    check(saved.str()==std::string(reinterpret_cast<const char*>(list.data()),list.size()) &&
          fs::remove(dst) && fs::remove(dir), "unchanged independent bytes");
}

struct Pipe final : std::stringbuf {
    pos_type seekoff(off_type, std::ios_base::seekdir, std::ios_base::openmode) override { return pos_type(-1); }
    pos_type seekpos(pos_type, std::ios_base::openmode) override { return pos_type(-1); }
};

constexpr MetadataWidths narrow{1,1,1,1,1};
const std::array list_registry{FieldDefinition{1,"x",Type::list}};
auto list_nodes(std::istream& input) {
    return std::array{StreamedNode{1,Type::list,2},
                      StreamedNode{{},Type::unsigned_integer,0,&input,1},
                      StreamedNode{{},Type::tuple,1},
                      StreamedNode{{},Type::string,0,&input,1}};
}

const std::array map_registry{FieldDefinition{1,"m",Type::map},FieldDefinition{2,"s",Type::set}};
auto map_nodes(std::istream& input) {
    return std::array{StreamedNode{1,Type::map,2},
        StreamedNode{{},Type::unsigned_integer,0,&input,1}, StreamedNode{{},Type::string,0,&input,1},
        StreamedNode{2,Type::set,2}, StreamedNode{{},Type::unsigned_integer,0,&input,1},
        StreamedNode{{},Type::unsigned_integer,0,&input,2}};
}

void write_collections() {
    Forward source(literal({1,65,1,0,1}));
    std::istream input(&source);
    const auto nodes = map_nodes(input);
    Pipe sink;
    std::ostream output(&sink);
    ReadLimits limits;
    limits.max_value_bytes = 1;
    check(!write_standard_tree({map_registry,nodes,narrow},output,45,limits) && input.get()=='!' &&
          sink.str()==std::string(reinterpret_cast<const char*>(collections.data()),45),"exact streamed collections");
}

void collection_writes() {
    using Node = StreamedNode;
    // STD-VISIT-MAP-PAIR adds a second pair to the first field.
    auto expected = collections;
    expected[27] = std::byte{13};
    expected[28] = std::byte{2};
    const auto extra = literal({3,1,2,5,1,66});
    expected.insert(expected.begin()+35,extra.begin(),extra.end());
    for (bool duplicate : {false,true}) {
        std::istringstream input(std::string(duplicate ? "\1A\1B\1\0\1" : "\1A\2B\1\0\1",7));
        const auto base = map_nodes(input);
        std::vector<Node> nodes(base.begin(),base.end());
        nodes[0].children = 4;
        nodes.insert(nodes.begin()+3,{base[1],base[2]});
        std::ostringstream sink;
        const auto error = write_standard_tree({map_registry,nodes,narrow},sink,51);
        if (duplicate)
            check(error && error->code==Code::invalid_structure && error->offset==37 &&
                  error->field_id==1,"duplicate streamed MAP key");
        else check(!error && sink.str()==std::string(reinterpret_cast<const char*>(expected.data()),51),
                   "second streamed pair");
    }
    for (int scenario=0;scenario<7;++scenario) {
        std::istringstream input("abcd");
        auto nodes = map_nodes(input);
        ReadLimits limits;
        limits.context = OperationContext::create({.max_materialized_bytes=scenario==4 ? 3u : 128u});
        if (scenario==0) nodes[0].children = 1;
        if (scenario==1) nodes[1] = Node{{},Type::list};
        if (scenario==2) nodes[4] = Node{{},Type::timestamp};
        if (scenario==3) limits.max_reader_allocation_bytes = 3;
        if (scenario==5) limits.context->cancel();
        std::ostringstream output;
        auto error = write_standard_tree({map_registry,nodes,narrow},output,45,limits);
        const auto code = scenario==1 ? Code::unsupported_feature : scenario==5 ? Code::cancelled :
                          scenario==6 ? Code::truncated_input : scenario>=3 ? Code::resource_limit :
                          Code::invalid_structure;
        check(error && error->code==code && !limits.context->usage().live_allocated_bytes &&
              (scenario==6 || (input.tellg()==0 && output.str().empty())),"collection plan rejection");
    }
    const std::array registry{FieldDefinition{1,"c",Type::set}};
    auto members = [&](Type first, Type second, std::string a, std::string b, std::optional<Code> code) {
        std::istringstream input(a+b);
        std::ostringstream output;
        const std::array nodes{Node{1,Type::set,2},Node{{},first,0,&input,a.size()},
                               Node{{},second,0,&input,b.size()}};
        ReadLimits limits;
        limits.max_value_bytes = 1;
        auto error = write_standard_tree({registry,nodes,narrow},output,256,limits);
        check(code ? error && error->code==*code && error->field_id==1 : !error,"typed SET writer");
    };
    for (auto type : {Type::timestamp,Type::duration,Type::integer})
        members(type,type,"\xff",std::string(12,'\xff'),Code::invalid_structure);
    members(Type::unsigned_integer,Type::unsigned_integer,"\1",std::string("\1\0",2),Code::invalid_structure);
    members(Type::null,Type::null,"","",Code::invalid_structure);
    members(Type::integer,Type::unsigned_integer,"\1","\1",{});
    members(Type::boolean,Type::bytes,"\2","",Code::invalid_structure);
    members(Type::string,Type::string,"\xc3\xa9","\xff",Code::invalid_utf8);
    members(Type::string,Type::bytes,"\xc3\xa9","\xc3\xa9",{});

    std::ostringstream out;
    const std::array nested{Node{1,Type::map,4},Node{{},Type::null},Node{{},Type::set,1},
        Node{{},Type::null},Node{{},Type::bytes},Node{{},Type::map}};
    check(!write_standard_tree({map_registry,nested,narrow},out,128),"nested identity scopes");
    const auto bytes = out.str();
    whole(Bytes(reinterpret_cast<const std::byte*>(bytes.data()),
                reinterpret_cast<const std::byte*>(bytes.data()+bytes.size())));
}

void write_numbers(const fs::path& dir) {
    check(fs::create_directory(dir),"numeric scratch");
    const auto dst = dir/"numbers.ddm";
    const auto expected = raw_bytes(numbers);
    const std::array defs{FieldDefinition{1,"f",Type::floating},FieldDefinition{2,"d",Type::decimal},
                          FieldDefinition{3,"t",Type::timestamp},FieldDefinition{4,"n",Type::duration}};
    for (int mode : {0,1,2}) {
        auto publish = [&](bool malformed) {
            auto raw = expected;
            if (malformed) raw[45] = 0;
            std::istringstream f(raw.substr(36,4)), d(raw.substr(42,5)), t(raw.substr(49,1)),
                               n(raw.substr(52,1)), document(raw);
            std::array nodes{StreamedNode{1,Type::floating,0,&f,4},StreamedNode{2,Type::decimal,0,&d,5},
                             StreamedNode{3,Type::timestamp,0,&t,1},StreamedNode{4,Type::duration,0,&n,1}};
            if (mode==1) for (auto& node : nodes) node.length = 0;
            ReadLimits limits;
            limits.max_value_bytes = 1;
            limits.context = OperationContext::create();
            const StreamedTree tree{defs,nodes,narrow};
            auto error = mode==0 ? publish_standard_tree(dst,tree,53,limits) :
                         mode==1 ? publish_standard_eof_tree(dst,tree,53,limits) :
                                   import_standard_fields(dst,document,53,limits);
            const auto usage = limits.context->usage();
            check(!usage.live_allocated_bytes && !usage.temp_storage_bytes,"numeric lease release");
            return error;
        };
        auto failure = publish(true);
        check(failure && failure->code==Code::invalid_structure && failure->offset==46 &&
              failure->field_id==2 && fs::is_empty(dir),"invalid staged decimal");
        check(!publish(false),"numeric retry");
        check(publish(false)->code==Code::destination_exists,"numeric collision");
        std::ifstream in(dst,std::ios::binary);
        std::ostringstream bytes;
        bytes << in.rdbuf();
        in.close();
        check(bytes.str()==expected && fs::remove(dst) && fs::is_empty(dir),"exact numeric publication");
    }
    for (bool eof : {false,true}) {
        std::istringstream f(expected.substr(36,4)), t("\xff"), n("\1");
        const std::array fields{StreamedScalarField{1,"f",Type::floating,f,4},
            StreamedScalarField{3,"t",Type::timestamp,t,1},StreamedScalarField{4,"n",Type::duration,n,1}};
        const std::array streams{EofScalarField{1,"f",Type::floating,f},EofScalarField{3,"t",Type::timestamp,t},
                                 EofScalarField{4,"n",Type::duration,n}};
        std::ostringstream out;
        auto error = eof ? write_standard_eof_fields(dir,streams,out) : write_standard_scalar_fields(fields,out);
        auto subset = expected;
        subset.erase(40,7);
        subset.erase(21,4);
        subset[14] = 29;
        subset[16] = subset[29] = 3;
        check(!error && out.str()==subset,"direct numeric writing");
        std::istringstream d(expected.substr(42,5));
        const std::array direct{StreamedScalarField{2,"d",Type::decimal,d,5}};
        const std::array unknown{EofScalarField{2,"d",Type::decimal,d}};
        error = eof ? write_standard_eof_fields(dir,unknown,out) : write_standard_scalar_fields(direct,out);
        check(error && error->code==Code::unsupported_feature && out.str()==subset && d.tellg()==0,
              "decimal needs explicit widths");
    }
    check(fs::remove(dir),"numeric cleanup");
}

void write_opaque(const fs::path& dir) {
    check(fs::create_directory(dir),"opaque scratch");
    const auto dst = dir/"opaque.ddm";
    const auto expected = raw_bytes(tagged);
    const std::array defs{FieldDefinition{1,"d",Type::dynamic},FieldDefinition{2,"x",Type::opaque}};
    for (int mode : {0,1,2}) {
        auto publish = [&](bool bad, bool occupied) {
            std::istringstream number(occupied ? "+" : "*"), raw(expected.substr(32));
            std::array nodes{StreamedNode{1,Type::unsigned_integer,0,&number,1},
                             StreamedNode{2,Type::opaque,0,&raw,2}};
            ReadLimits limits;
            limits.context = OperationContext::create();
            limits.max_value_bytes = 1;
            if (mode==1) for (auto& node : nodes) node.length = 0;
            if (bad) nodes[0].type = Type::dynamic;
            auto bytes = expected;
            if (bad) bytes[28] = 27;
            if (occupied) bytes[29] = '+';
            std::istringstream in(bytes);
            const StreamedTree tree{defs,nodes,narrow};
            auto error = mode==0 ? publish_standard_tree(dst,tree,34,limits) :
                         mode==1 ? publish_standard_eof_tree(dst,tree,34,limits) :
                                   import_standard_fields(dst,in,34,limits);
            const auto usage = limits.context->usage();
            check(!usage.live_allocated_bytes && !usage.temp_storage_bytes,"opaque publication release");
            return error;
        };
        auto error = publish(true,false);
        check(error && error->code==Code::unsupported_feature && error->field_id==1 && fs::is_empty(dir),
              "invalid dynamic publication");
        check(!publish(false,false),"opaque publication retry");
        check(publish(false,true)->code==Code::destination_exists,"opaque collision");
        std::ifstream in(dst,std::ios::binary);
        std::ostringstream data;
        data << in.rdbuf();
        in.close();
        check(data.str()==expected && fs::remove(dst) && fs::is_empty(dir),"independent opaque bytes");
    }
    const auto payload = literal({0,255,128});
    for (bool eof : {false,true}) {
        std::istringstream in(raw_bytes(payload));
        const std::array known{StreamedScalarField{1,"c",Type::opaque,in,3}};
        const std::array unknown{EofScalarField{1,"c",Type::opaque,in}};
        std::ostringstream out;
        auto error = eof ? write_standard_eof_fields(dir,unknown,out) : write_standard_scalar_fields(known,out);
        check(!error && out.str()==raw_bytes(collection(26,payload)),"direct opaque bytes");
    }
    using Node = StreamedNode;
    const std::array registry{FieldDefinition{1,"c",Type::dynamic}};
    std::istringstream input(raw_bytes(payload));
    const std::array nodes{Node{1,Type::list,2},Node{{},Type::opaque},Node{{},Type::opaque,0,&input,3}};
    std::ostringstream out;
    check(!write_standard_tree({registry,nodes,narrow},out,64) &&
          out.str()==raw_bytes(collection(27,literal({17,2,26,0,26,3,0,255,128}))),"nested opaque framing");
    for (auto type : {Type::map,Type::set}) {
        std::istringstream key("x");
        const std::array bad{Node{1,type,2},Node{{},Type::opaque,0,&key,1},Node{{},Type::null}};
        std::ostringstream sink;
        auto error = write_standard_tree({registry,bad,narrow},sink,64);
        check(error && error->code==Code::unsupported_feature && key.tellg()==0 && sink.str().empty(),
              "opaque identity preflight");
    }
    check(fs::remove(dir),"opaque cleanup");
}

// DDM-21, 6.1.8.2.11. Build the descriptor independently of fixture bytes.
FeatureEnvelope catalog_for(Type base, std::uint16_t id=300, std::string_view ns="org.test") {
    TypeRegistryIdentity registry{{},7};
    TypeDefinition def{id,{},3,base,ns,id==300 ? "Count" : "Total"};
    for (unsigned i=0;i<16;++i) {
        registry.id[i] = static_cast<std::byte>(16+i);
        def.stable_id[i] = static_cast<std::byte>(i);
    }
    return std::get<FeatureEnvelope>(encode_type_registry(registry,{&def,1}));
}

constexpr MetadataWidths registered_widths{1,2,1,1,1};
constexpr auto count_type = static_cast<Type>(300);

void registered_construction() {
    for (const auto* doc : {&count300,&total400,&other300}) {
        const auto id = static_cast<std::uint16_t>(doc==&total400 ? 400 : 300);
        const auto type = static_cast<Type>(id);
        const auto catalog = catalog_for(Type::unsigned_integer,id,doc==&other300 ? "org.other" : "org.test");
        const std::array defs{FieldDefinition{1,"c",type}};
        const auto length = doc==&count300 ? 2u : 1u;
        Forward source(literal({42,0}));
        std::istream data(&source);
        const std::array values{StreamedNode{1,type,0,&data,length}};
        std::ostringstream output;
        ReadLimits limits;
        limits.max_value_bytes = 1;
        auto error = write_standard_tree({defs,values,registered_widths,&catalog},output,doc->size(),limits);
        check(!error && output.str()==raw_bytes(*doc) && data.get()==(length==2 ? '!' : 0),
              "registered construction");
    }
}

// DDM-22, 6.1.8.2.12. Independent header-negotiation.md block 2.
const auto optional_document = literal({
    68,68,77,0,1,1,1,0,1,1,1,1,1,0,37,0,1,1,3,1,97,
    1,128,0,1,0,0,0,85,2,128,0,1,0,0,0,102,1,1,1,42});
const std::array optional_fields{FieldDefinition{1,"a",Type::unsigned_integer}};

void ordered_headers() {
    const std::array options{FeatureEnvelope{0x8001,false,literal({85})},
                             FeatureEnvelope{0x8002,false,literal({102})}};
    std::istringstream input("*");
    const std::array nodes{StreamedNode{1,Type::unsigned_integer,0,&input,1}};
    std::ostringstream output;
    check(!write_standard_tree({optional_fields,nodes,narrow,nullptr,options},output,41) &&
          output.str()==raw_bytes(optional_document),"optional header bytes");

    // feature-envelopes.md block 1.
    const auto empty = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,26,0,0,1,2,0,2,0,0,0,170,187,0});
    const std::array one{FeatureEnvelope{513,false,literal({170,187})}};
    std::ostringstream out;
    check(!write_standard_tree({{},{},narrow,nullptr,one},out,27) &&
          out.str()==raw_bytes(empty),"empty optional tree");
}

void feature_bounds() {
    for (int i=0;i<12;++i) {
        std::vector<FeatureEnvelope> options{{0x8001,false,literal({85})},{0x8002,false,literal({102})}};
        auto catalog=catalog_for(Type::unsigned_integer);
        auto fields=optional_fields;
        ReadLimits limits;
        limits.context=OperationContext::create();
        switch (i) {
            case 0: options[0].id=0; break;
            case 1: options[1].id=options[0].id; break;
            case 2: options[1].required=true; break;
            case 3: options[0]={2,true,{}}; break;
            case 4: break; // competing inputs
            case 5: limits.max_header_bytes=36; break;
            case 6: limits.context->cancel(); break;
            case 7: limits.context=OperationContext::create({.max_live_allocated_bytes=128}); break;
            case 8: break; // output one byte short
            case 9: options={catalog}; options[0].required=false; fields[0].type=count_type; break;
            case 10: options={catalog,catalog}; break;
            case 11: options.resize(9400); break;
        }
        std::istringstream in("*");
        const std::array nodes{StreamedNode{1,fields[0].type,0,&in,1}};
        std::ostringstream out;
        const StreamedTree tree{fields,nodes,i>=9 ? registered_widths : narrow,i==4 ? &catalog : nullptr,options};
        const auto error=write_standard_tree(tree,out,i==8 ? 40 : 70000,limits);
        check(error && in.tellg()==0 && out.str().empty() && !limits.context->usage().live_allocated_bytes,
              "feature preflight");
        if (i==2 || i==9) check(error->code==Code::unsupported_feature,"required authority");
        if (i==6) check(error->code==Code::cancelled,"feature cancellation");
        if (i==11) check(error->code==Code::resource_limit,"feature count");
    }
    std::array boundary{FeatureEnvelope{2,false,Bytes(65535-17-7,std::byte{0xaa})}};
    ReadLimits limits;
    limits.max_header_bytes=65535;
    std::ostringstream exact;
    check(!write_standard_tree({{},{},narrow,nullptr,boundary},exact,65536,limits) &&
          exact.str().size()==65536 && exact.str().back()==0,"maximum optional header");
    boundary[0].payload.push_back(std::byte{0});
    std::ostringstream over;
    auto error=write_standard_tree({{},{},narrow,nullptr,boundary},over,65537,limits);
    check(error && error->code==Code::resource_limit && over.str().empty(),"oversized optional header");
}

void registered_shapes() {
    using N = StreamedNode;
    constexpr auto u = Type::unsigned_integer;
    std::istringstream data;
    const N leaf{{},count_type,0,&data,1}, number{{},u,0,&data,1}, key{{},Type::null};
    auto compare = [&](Type declaration, Type base, std::vector<N> nodes, const Bytes& expected) {
        const auto catalog = catalog_for(base);
        std::vector<FieldDefinition> fields{{1,"c",declaration}};
        if (base==Type::record) fields.push_back({2,"u",u});
        data.clear();
        data.str("*");
        Pipe pipe;
        std::ostream out(&pipe);
        check(!write_standard_tree({fields,nodes,registered_widths,&catalog},out,expected.size()) &&
              pipe.str()==raw_bytes(expected),"registered shape");
        whole(expected);
    };
    compare(Type::dynamic,Type::string,{{1,count_type,0,&data,1}},registered(5,literal({44,1,42}),27));
    compare(Type::list,Type::string,{{1,Type::list,1},leaf},registered(5,literal({1,44,1,1,42}),17));
    compare(Type::map,u,{{1,Type::map,2},key,leaf},registered(3,literal({1,0,0,0,44,1,1,42}),18));
    compare(count_type,Type::list,{{1,count_type,1},number},registered(17,literal({1,3,0,1,42})));
    compare(count_type,Type::union_value,{{1,count_type,1},number},registered(25,literal({3,0,1,42})));
    compare(count_type,Type::map,{{1,count_type,2},key,number},registered(18,literal({1,0,0,0,3,0,1,42})));
    auto object = registered(16,literal({1,2,1,42}));
    object[14] = std::byte{103};
    object[16] = std::byte{2};
    const auto field = literal({2,3,0,1,'u'});
    object.insert(object.begin()+22,field.begin(),field.end());
    compare(count_type,Type::record,{{1,count_type,1},{2,u,0,&data,1}},object);

    for (int i=0;i<18;++i) {
        data.clear();
        data.str("**");
        auto catalog = catalog_for(i==8 || i==9 ? Type::list : u);
        std::array fields{FieldDefinition{1,"c",count_type}};
        std::vector<N> nodes{{1,count_type,0,&data,2}};
        auto widths = registered_widths;
        ReadLimits limits;
        limits.context = OperationContext::create();
        switch (i) {
            case 0: break; // no registry
            case 1: catalog.required=false; break;
            case 2: catalog.id=3; break;
            case 3: catalog.payload.pop_back(); break;
            case 4: widths.type=1; break;
            case 5: nodes[0].type=u; break;
            case 6: fields[0].type=Type::map; nodes={{1,Type::map,2},leaf,key}; break;
            case 7: fields[0].type=Type::set; nodes={{1,Type::set,1},leaf}; break;
            case 8: nodes={{1,count_type,1}}; break;
            case 9: nodes={{1,count_type,1},number}; limits.max_value_depth=0; break;
            case 10: limits.max_fields=0; break;
            case 11: limits.max_header_bytes=97; break;
            case 12: limits.max_validation_nodes=0; break;
            case 13: limits.context->cancel(); break;
            case 14: limits.context=OperationContext::create({.max_live_allocated_bytes=1}); break;
            case 15: limits.context=OperationContext::create({.max_input_bytes=1}); break;
            case 16: fields[0].type=Type::dynamic; nodes[0].type=static_cast<Type>(301); break;
            case 17: break; // short output
        }
        std::ostringstream out;
        auto error = write_standard_tree({fields,nodes,widths,i ? &catalog : nullptr},out,i==17 ? 102 : 256,limits);
        check(error && out.str().empty() && data.tellg()==0 && !limits.context->usage().live_allocated_bytes,
              "registered preflight");
    }
}

void construction() {
    Forward source(literal({42,65}));
    std::istream input(&source);
    const auto nodes = list_nodes(input);
    Pipe sink;
    std::ostream out(&sink);
    check(!write_standard_tree({list_registry,nodes,narrow},out,34) && input.get()=='!' &&
          sink.str()==std::string(reinterpret_cast<const char*>(list.data()),list.size()), "exact streamed list");
    const std::array registry{FieldDefinition{1,"r",Type::record},FieldDefinition{2,"u",Type::unsigned_integer},
                              FieldDefinition{3,"v",Type::union_value}};
    std::istringstream data("\t\1");
    const std::array values{StreamedNode{1,Type::record,1},StreamedNode{2,Type::unsigned_integer,0,&data,1},
                            StreamedNode{3,Type::union_value,1},StreamedNode{{},Type::boolean,0,&data,1}};
    std::ostringstream other;
    check(!write_standard_tree({registry,values,narrow},other) &&
          other.str()==std::string(reinterpret_cast<const char*>(record.data()),record.size()), "exact streamed record");
}
void planning() {
    std::istringstream source("unused");
    auto nodes = list_nodes(source);
    auto registry = list_registry;
    StreamedTree tree{registry,nodes,narrow};
    const auto reject = [&](Code reason, ReadLimits limits = {}, std::uint64_t cap = 1000) {
        std::ostringstream sink;
        auto error = write_standard_tree(tree,sink,cap,limits);
        check(error && error->code==reason && source.tellg()==0 && sink.str().empty(),"tree preflight");
        if (limits.context) check(!limits.context->usage().live_allocated_bytes,"plan release");
    };
    reject(Code::resource_limit,{},33);
    ReadLimits limits;
    limits.max_value_depth = 1;
    reject(Code::resource_limit,limits);
    limits.max_value_depth = 2;
    limits.max_validation_nodes = 3;
    reject(Code::resource_limit,limits);
    limits.max_validation_nodes = 4;
    limits.context = OperationContext::create({.max_live_allocated_bytes=100});
    reject(Code::resource_limit,limits);
    nodes[1].length = 250; // Leaf fits, enclosing list does not.
    reject(Code::invalid_width);
    nodes[1].length = UINT64_MAX;
    tree.widths.length = 8;
    reject(Code::resource_limit,{},UINT64_MAX);
    tree.widths = narrow;
    nodes[1].length = 1;
    nodes[2].type = Type::union_value;
    nodes[2].children = 0;
    reject(Code::invalid_structure);
    nodes[2].children = 2;
    reject(Code::invalid_structure);
    nodes[2].children = 1;
    nodes[3].type = Type::map;
    reject(Code::invalid_structure);
    nodes[3].type = Type::boolean;
    nodes[3].length = 2;
    reject(Code::invalid_structure);
    nodes[3].length = 1;
    nodes[1].id = 1;
    reject(Code::invalid_structure);
    nodes[1].id.reset();
    nodes[0].id = 3;
    reject(Code::invalid_structure);
    nodes[0].id = 1;
    registry[0].type = Type::record;
    reject(Code::invalid_structure);
    registry[0].type = Type::list;
    registry[0].name = "\xff";
    reject(Code::invalid_utf8);
    const std::array defs{FieldDefinition{1,"r",Type::record},FieldDefinition{2,"s",Type::string}};
    const std::array repeated{StreamedNode{1,Type::record,2},StreamedNode{2,Type::string,0,&source,1},
                              StreamedNode{2,Type::string,0,&source,1}};
    tree = {defs,repeated,narrow};
    reject(Code::invalid_structure);
    const std::array duplicates{defs[0],defs[0]};
    tree.registry = duplicates;
    reject(Code::invalid_structure);
}

void dynamic_tree() {
    const std::array defs{FieldDefinition{1,"d",Type::dynamic}};
    std::istringstream in("\xe2\x82\xac");
    const std::array nodes{StreamedNode{1,Type::list,1},StreamedNode{{},Type::string,0,&in,3}};
    const auto expected = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,21,0,
                                 1,1,27,1,'d',1,1,7,17,1,5,3,226,130,172});
    ReadLimits limits;
    limits.max_value_bytes = 1;
    std::ostringstream out;
    check(!write_standard_tree({defs,nodes,narrow},out,31,limits) &&
          out.str()==std::string(reinterpret_cast<const char*>(expected.data()),expected.size()),
          "exact nested dynamic");
    whole(expected);
    expect_path(expected,1,{0},Type::string,"\xe2\x82\xac");
}
void publish_tree(const fs::path& dir) {
    check(fs::create_directory(dir),"tree scratch");
    const auto dst = dir/"tree.ddm";
    ReadLimits limits;
    const auto deny = [&](std::string text,Code reason,bool preflight=false) {
        std::istringstream source(text);
        const auto nodes = list_nodes(source);
        auto error = publish_standard_tree(dst,{list_registry,nodes,narrow},34,limits);
        check(error && error->code==reason && fs::is_empty(dir) && (!preflight || source.tellg()==0),
              "tree publication rejection");
        auto usage = limits.context->usage();
        check(!usage.temp_storage_bytes && !usage.live_allocated_bytes, "tree release");
    };
    limits.context = OperationContext::create({.max_temp_storage_bytes=33});
    deny("*A",Code::resource_limit,true);
    limits.context = OperationContext::create({.max_output_bytes=33});
    deny("*A",Code::resource_limit,true);
    limits.context = OperationContext::create();
    deny("*",Code::truncated_input);
    deny("*\xe2",Code::invalid_utf8);
    limits.max_validation_bytes = 9;
    deny("*A",Code::resource_limit);
    limits.max_validation_bytes = 10;
    const auto ctx = OperationContext::create();
    limits.context = ctx;
    limits.trace_read = [&](auto offset,auto){ if (offset==27) ctx->cancel(); };
    deny("*A",Code::cancelled);
    limits.trace_read = {};
    limits.context = OperationContext::create({.max_output_bytes=34,.max_temp_storage_bytes=34});
    std::istringstream retry("*A!");
    const auto nodes = list_nodes(retry);
    check(!publish_standard_tree(dst,{list_registry,nodes,narrow},34,limits) && retry.get()=='!',
          "tree retry");
    const auto usage = limits.context->usage();
    check(usage.output_bytes==34 && usage.peak_temp_storage_bytes==34 && !usage.temp_storage_bytes &&
          !usage.live_allocated_bytes,"tree exact budgets");
    std::istringstream other("ab");
    auto changed = list_nodes(other);
    check(publish_standard_tree(dst,{list_registry,changed,narrow})->code==Code::destination_exists,
          "tree collision");
    std::ifstream file(dst,std::ios::binary);
    std::ostringstream bytes;
    bytes << file.rdbuf();
    file.close();
    check(bytes.str()==std::string(reinterpret_cast<const char*>(list.data()),list.size()) &&
          fs::remove(dst) && fs::remove(dir),"tree destination preserved");
    other.clear();
    other.str("a\2");
    changed[3].type = Type::boolean;
    std::ostringstream output;
    auto error = write_standard_tree({list_registry,changed,narrow},output);
    check(error && error->code==Code::invalid_structure && error->offset==33 && error->field_id==1,
          "nested BOOL diagnostic");
    output.setstate(std::ios::badbit);
    check(write_standard_tree({list_registry,changed,narrow},output)->code==Code::io_error,"bad tree sink");
}

struct GeneratedTreeLeaf final : std::streambuf {
    std::streamsize largest{};
    std::uint64_t count{}, limit = UINT64_MAX;
    std::streamsize xsgetn(char* data,std::streamsize n) override {
        largest = std::max(largest,n);
        n = static_cast<std::streamsize>(std::min(limit-count,static_cast<std::uint64_t>(n)));
        std::fill_n(data,n,'x');
        count += static_cast<std::uint64_t>(n);
        return n;
    }
};

void publish_collections(const fs::path& dir) {
    check(fs::create_directory(dir),"collection writer directory");
    const auto dst = dir/"new.ddm";
    const auto expected = std::string(reinterpret_cast<const char*>(collections.data()),collections.size());
    for (bool eof : {false,true}) {
        auto attempt = [&](bool duplicate, bool occupied) {
            std::istringstream key("\1"), value(occupied ? "B" : "A"), first("\1"),
                last(std::string(duplicate ? "\1\0" : "\0\1",2));
            auto nodes = map_nodes(key);
            nodes[2].input = &value;
            nodes[4].input = &first;
            nodes[5].input = &last;
            if (eof) for (auto& node : nodes) node.length = 0;
            ReadLimits limits;
            limits.context = OperationContext::create();
            const StreamedTree tree{map_registry,nodes,narrow};
            auto error = eof ? publish_standard_eof_tree(dst,tree,45,limits)
                             : publish_standard_tree(dst,tree,45,limits);
            auto usage = limits.context->usage();
            check(!usage.live_allocated_bytes && !usage.temp_storage_bytes,"collection publish release");
            return error;
        };
        const auto error = attempt(true,false);
        check(error && error->code==Code::invalid_structure && error->field_id==2 &&
              error->offset==43 && fs::is_empty(dir),"duplicate publication");
        check(!attempt(false,false),"fresh collection retry");
        check(attempt(false,true)->code==Code::destination_exists,"occupied collection");
        std::ifstream input(dst,std::ios::binary);
        std::ostringstream data;
        data << input.rdbuf();
        input.close();
        check(data.str()==expected && fs::remove(dst) && fs::is_empty(dir),"verified collection bytes");
    }
    std::istringstream timestamp("\xff"), duration("\xff");
    const std::array registry{FieldDefinition{1,"c",Type::set}};
    const std::array nodes{StreamedNode{1,Type::set,2},StreamedNode{{},Type::timestamp,0,&timestamp},
                           StreamedNode{{},Type::duration,0,&duration}};
    Pipe pipe;
    std::ostream sink(&pipe);
    const auto temporal = collection(19,literal({2,8,1,255,9,1,255}));
    check(!write_standard_eof_tree(dir,{registry,nodes,narrow},sink,temporal.size()) &&
          pipe.str()==std::string(reinterpret_cast<const char*>(temporal.data()),temporal.size()) &&
          fs::remove(dir),"EOF temporal SET");
}

struct DecimalSink final : std::streambuf {
    std::ifstream expected;
    std::uint64_t count{};
    std::streamsize largest{};
    explicit DecimalSink(const fs::path& path) : expected(path,std::ios::binary) {}
    std::streamsize xsputn(const char* data,std::streamsize n) override {
        std::array<char,4096> bytes;
        if (n<0 || n>4096 || !expected.read(bytes.data(),n) ||
            !std::equal(bytes.begin(),bytes.begin()+n,data)) return 0;
        count += static_cast<std::uint64_t>(n);
        largest = std::max(largest,n);
        return n;
    }
};

void registered_publication(const fs::path& dir) {
    check(fs::create_directory(dir),"registered publication scratch");
    const auto dst = dir/"registered.ddm";
    const std::array fields{FieldDefinition{1,"c",count_type}};
    for (bool eof : {false,true}) {
        auto attempt = [&](Type base,std::string bytes,std::uint64_t scratch=512) {
            auto catalog = catalog_for(base);
            std::istringstream input(bytes);
            const std::array nodes{StreamedNode{1,count_type,0,&input,eof ? 0 : bytes.size()}};
            const StreamedTree tree{fields,nodes,registered_widths,&catalog};
            ReadLimits limits;
            limits.max_value_bytes=1;
            limits.context=OperationContext::create({.max_temp_storage_bytes=scratch});
            auto error = eof ? publish_standard_eof_tree(dst,tree,103,limits)
                             : publish_standard_tree(dst,tree,103,limits);
            const auto usage=limits.context->usage();
            check(!usage.temp_storage_bytes && !usage.live_allocated_bytes,"registered release");
            return error;
        };
        auto error=attempt(Type::string,"\xff");
        check(error && error->code==Code::invalid_utf8 && fs::is_empty(dir),"registered invalid text");
        error=attempt(Type::boolean,"\2");
        check(error && error->code==Code::invalid_structure && fs::is_empty(dir),"registered invalid BOOL");
        const std::string bytes("*\0",2);
        error=attempt(Type::unsigned_integer,bytes,eof ? 104 : 102);
        check(error && error->code==Code::resource_limit && fs::is_empty(dir),"registered scratch cap");
        check(!attempt(Type::unsigned_integer,bytes),"registered retry");
        error=attempt(Type::unsigned_integer,"!");
        check(error && error->code==Code::destination_exists,"registered occupied");
        std::ifstream file(dst,std::ios::binary);
        std::ostringstream out;
        out << file.rdbuf();
        file.close();
        check(out.str()==raw_bytes(count300) && fs::remove(dst) && fs::is_empty(dir),"registered publication");
    }
    auto catalog=catalog_for(Type::unsigned_integer);
    const std::array missing{StreamedNode{1,count_type}};
    auto error=publish_standard_eof_tree(dst,{fields,missing,registered_widths,&catalog},103);
    check(error && error->code==Code::invalid_structure && fs::remove(dir),"registered minimum length");
}

// DDM-22, 6.1.8.3.12. Preserve order even across the required descriptor.
auto surrounded(Type base) {
    return std::array{FeatureEnvelope{65534,false,literal({0,255})},catalog_for(base),
                      FeatureEnvelope{1,false,{}}};
}

void ordered_publication(const fs::path& dir) {
    check(fs::create_directory(dir),"optional scratch");
    const auto dst=dir/"ordered.ddm";
    auto expected=count300;
    expected[14]=std::byte{114};
    const auto before=literal({254,255,0,2,0,0,0,0,255}), after=literal({1,0,0,0,0,0,0});
    expected.insert(expected.begin()+98,after.begin(),after.end());
    expected.insert(expected.begin()+22,before.begin(),before.end());
    const auto reader=std::get<DocumentReader>(DocumentReader::open_memory(expected));
    const auto features=reader.features();
    check(features.size()==3 && features[0].id==65534 && features[1].required &&
          features[2].payload.empty(),"ordered borrowed header");
    const std::array fields{FieldDefinition{1,"c",count_type}};
    for (bool eof : {false,true}) {
        auto attempt=[&](std::span<const FeatureEnvelope> sequence,std::string bytes,
                         std::ostream* sink=nullptr,std::uint64_t scratch=512) {
            std::istringstream input(bytes);
            const std::array nodes{StreamedNode{1,count_type,0,&input,eof ? 0 : bytes.size()}};
            const StreamedTree tree{fields,nodes,registered_widths,nullptr,sequence};
            ReadLimits limits;
            limits.max_header_bytes=114;
            limits.max_value_bytes=1;
            limits.context=OperationContext::create({.max_temp_storage_bytes=scratch});
            const auto error=sink ?
                (eof ? write_standard_eof_tree(dir,tree,*sink,119,limits) :
                       write_standard_tree(tree,*sink,119,limits)) :
                (eof ? publish_standard_eof_tree(dst,tree,119,limits) :
                       publish_standard_tree(dst,tree,119,limits));
            const auto usage=limits.context->usage();
            check(!usage.live_allocated_bytes && !usage.temp_storage_bytes,"ordered release");
            if (error && error->code==Code::unsupported_feature)
                check(input.tellg()==0,"ordered leaf untouched");
            return error;
        };
        const std::string payload("*\0",2);
        auto invalid=surrounded(Type::unsigned_integer);
        invalid.back().required=true;
        invalid.back().id=3000;
        Pipe pipe;
        std::ostream output(&pipe);
        for (auto sink : {&output,static_cast<std::ostream*>(nullptr)}) {
            auto error=attempt(invalid,payload,sink);
            check(error && error->code==Code::unsupported_feature && pipe.str().empty() &&
                  fs::is_empty(dir),"ordered required rejection");
        }
        auto error=attempt(surrounded(Type::string),"a\xff");
        check(error && error->code==Code::invalid_utf8 && fs::is_empty(dir),"ordered late failure");
        error=attempt(features,payload,nullptr,eof ? 120 : 118);
        check(error && error->code==Code::resource_limit && fs::is_empty(dir),"ordered scratch cap");
        check(!attempt(features,payload,&output) && pipe.str()==raw_bytes(expected) &&
              fs::is_empty(dir),"ordered pipe");
        check(!attempt(features,payload,nullptr,eof ? 121 : 119),"ordered fresh retry");
        error=attempt(features,"!");
        check(error && error->code==Code::destination_exists,"ordered occupied");
        {
            auto saved=std::get<DocumentReader>(DocumentReader::open_file(dst));
            const auto value=std::get<std::optional<FieldValue>>(saved.field(1));
            check(value && value->type==count_type && raw_bytes(value->bytes)==payload,"ordered identity");
        }
        std::ifstream file(dst,std::ios::binary);
        std::ostringstream out;
        out << file.rdbuf();
        file.close();
        check(out.str()==raw_bytes(expected) && fs::remove(dst) && fs::is_empty(dir),"ordered bytes");
    }
    check(fs::remove(dir),"ordered cleanup");
}

void large_leaf(const fs::path& dir,std::uint64_t size,bool custom,bool ordered=false) {
    const auto sequence=surrounded(Type::string);
    check(fs::create_directory(dir),"large opaque scratch");
    const auto dst = dir/"opaque.ddm";
    const auto catalog = catalog_for(Type::string);
    const auto type = custom ? count_type : Type::opaque;
    const std::array registry{FieldDefinition{1,custom ? "c" : "d",custom ? type : Type::dynamic}};
    // 104 or 27 header bytes, 9 count and frame bytes, dynamic adds one tag.
    const auto encoded = size+(ordered ? 129 : custom ? 113 : 37);
    for (bool eof : {false,true}) {
        GeneratedTreeLeaf source;
        source.limit = size;
        std::istream input(&source);
        const std::array nodes{StreamedNode{1,type,0,&input,eof ? 0 : size}};
        StreamedTree tree{registry,nodes,custom ? MetadataWidths{1,2,4,1,4} : MetadataWidths{1,1,4,1,4},
                                custom ? &catalog : nullptr};
        if (ordered) {
            tree.type_registry=nullptr;
            tree.features=sequence;
        }
        ReadLimits limits;
        limits.max_value_bytes = 4096;
        limits.context = OperationContext::create({.max_live_allocated_bytes=128*1024,.max_materialized_bytes=custom ? 512u : 128u});
        auto error = eof ? publish_standard_eof_tree(dst,tree,encoded,limits)
                         : publish_standard_tree(dst,tree,encoded,limits);
        check(!error && fs::file_size(dst)==encoded && source.count==size && source.largest==4096,
              "large leaf size");
        for (bool forward : {false,true}) {
            Sink sink;
            std::ostream out(&sink);
            Info info;
            if (forward) {
                MeteredFile file;
                check(file.open(dst,std::ios::in|std::ios::binary)!=nullptr,"leaf input");
                std::istream in(&file);
                info = std::get<Info>(DocumentReader::read_streamed_scalar_field(in,encoded,1,out,limits));
                check(in.peek()==std::istream::traits_type::eof() && file.largest==4096,"leaf consumption");
            } else {
                auto reader = std::get<DocumentReader>(DocumentReader::open_file(dst,limits));
                check(!reader.validate_scalar_fields(),"large direct validation");
                info = std::get<Info>(reader.stream_scalar_path(1,{},out));
            }
            check(info && info->type==type && info->length==size && sink.count==size &&
                  sink.largest==4096,"leaf projection");
        }
        const auto usage = limits.context->usage();
        check(!usage.live_allocated_bytes && !usage.temp_storage_bytes &&
              usage.peak_temp_storage_bytes==encoded+(eof ? size : 0),"leaf scale release");
        std::cout << (ordered ? "ordered=" : custom ? "custom=" : "opaque=") << size << " eof=" << eof << " encoded=" << encoded
                  << " peak=" << usage.peak_allocated_bytes << " temp=" << usage.peak_temp_storage_bytes << '\n';
        check(fs::remove(dst),"leaf file cleanup");
    }
    check(fs::remove(dir),"leaf scale cleanup");
}

void large_decimal(const fs::path& dir,std::uint64_t size) {
    check(size>4096 && size<=UINT32_MAX-9 && fs::create_directory(dir),"decimal directory");
    const auto payload = dir/"decimal.raw", dst = dir/"decimal.ddm";
    const auto length = size+9, encoded = length+36;
    {
        std::ofstream out(payload,std::ios::binary);
        for (unsigned i=0;i<4;++i) out.put(static_cast<char>((size>>(8*i))&255));
        const std::string block(4096,'x');
        for (std::uint64_t i=0;i<size;i+=4096)
            out.write(block.data(),static_cast<std::streamsize>(std::min<std::uint64_t>(size-i,4096)));
        out.write("\1\0\0\0\xfd",5);
        out.close();
        check(out.good() && fs::file_size(payload)==length,"generated decimal");
    }
    const std::array registry{FieldDefinition{1,"d",Type::decimal}};
    for (bool eof : {false,true}) {
        MeteredFile source;
        check(source.open(payload,std::ios::in|std::ios::binary)!=nullptr,"decimal source");
        std::istream input(&source);
        const std::array nodes{StreamedNode{1,Type::decimal,0,&input,eof ? 0 : length}};
        const StreamedTree tree{registry,nodes,{1,1,4,1,4}};
        ReadLimits limits;
        limits.max_value_bytes = 4096;
        limits.context = OperationContext::create({.max_live_allocated_bytes=128*1024,.max_materialized_bytes=128});
        auto error = eof ? publish_standard_eof_tree(dst,tree,encoded,limits)
                         : publish_standard_tree(dst,tree,encoded,limits);
        check(!error && fs::file_size(dst)==encoded && source.largest==4096,"decimal publication");
        DecimalSink sink(payload);
        std::ostream output(&sink);
        {
            auto reader = std::get<DocumentReader>(DocumentReader::open_file(dst,limits));
            check(!reader.validate_scalar_fields(),"large decimal validation");
            const auto info = std::get<Info>(reader.stream_scalar_field(1,output));
            check(info && info->type==Type::decimal && info->length==length && sink.count==length &&
                  sink.largest==4096 && sink.expected.peek()==std::istream::traits_type::eof(),"decimal bytes");
        }
        const auto usage = limits.context->usage();
        check(!usage.live_allocated_bytes && !usage.temp_storage_bytes &&
              usage.peak_temp_storage_bytes==encoded+(eof ? length : 0),"decimal release");
        std::cout << "decimal=" << size << " eof=" << eof << " encoded=" << encoded
                  << " peak=" << usage.peak_allocated_bytes << " temp=" << usage.peak_temp_storage_bytes << '\n';
        check(fs::remove(dst),"decimal file cleanup");
    }
    ReadLimits limits;
    limits.context = OperationContext::create({.max_output_bytes=4});
    auto reader = std::get<DocumentReader>(DocumentReader::open_memory(numbers,limits));
    std::ostringstream out;
    check(std::get<DocumentError>(reader.stream_scalar_field(2,out)).code==Code::resource_limit &&
          out.str().empty(),"decimal output limit");
    check(fs::remove(payload) && fs::remove(dir),"decimal scratch cleanup");
}

void large_tree(const fs::path& dir, std::uint64_t size, bool eof, bool map = false) {
    check(fs::create_directory(dir),"large tree scratch");
    const auto dst = dir/"large.ddm";
    GeneratedTreeLeaf source;
    if (eof) source.limit = size;
    std::istream input(&source);
    const std::array nodes{StreamedNode{1,Type::list,5},StreamedNode{{},Type::null},
        StreamedNode{{},Type::list},StreamedNode{{},Type::bytes},StreamedNode{{},Type::string},
        StreamedNode{{},Type::tuple,1},StreamedNode{{},Type::string,0,&input,eof ? 0 : size}};
    ReadLimits limits;
    limits.max_value_bytes = 4096;
    limits.context = OperationContext::create({.max_live_allocated_bytes=128*1024,.max_materialized_bytes=128});
    // Header 27, root count and frame 9, two counts 8, six frames 30, empty list count 4.
    // A MAP uses a count, two typed frames and a one-byte key after the root frame.
    std::istringstream key("k");
    const std::array registry{FieldDefinition{1,"m",Type::map}};
    const std::array pair{StreamedNode{1,Type::map,2},StreamedNode{{},Type::bytes,0,&key,eof ? 0u : 1u},
                          nodes.back()};
    const auto encoded = size+(map ? 51 : 78);
    const auto tree = map ? StreamedTree{registry,pair,{1,1,4,1,4}}
                          : StreamedTree{list_registry,nodes,{1,1,4,1,4}};
    auto error = eof ? publish_standard_eof_tree(dst,tree,encoded,limits)
                     : publish_standard_tree(dst,tree,encoded,limits);
    check(!error && fs::file_size(dst)==encoded,"planned tree size");
    Sink sink;
    std::ostream output(&sink);
    {
        auto reader = std::get<DocumentReader>(DocumentReader::open_file(dst,limits));
        const std::array<std::uint64_t,2> positions{map ? 1u : 4u,0};
        const auto path = std::span{positions}.first(map ? 1 : 2);
        auto info = std::get<Info>(reader.stream_scalar_path(1,path,output));
        check(info && info->type==Type::string && info->length==size,"large tree extent");
    }
    const auto usage = limits.context->usage();
    check(!usage.live_allocated_bytes && !usage.temp_storage_bytes && usage.peak_temp_storage_bytes==encoded+(eof ? size+(map ? 1 : 0) : 0) &&
          source.count==size && sink.count==size && source.largest<=4096 && sink.largest<=4096,"tree scale");
    std::cout << "MAP=" << map << " EOF=" << eof << " tree=" << size << " encoded=" << encoded << " scratch=" << usage.peak_temp_storage_bytes
              << " peak=" << usage.peak_allocated_bytes << " in=" << source.largest << " out=" << sink.largest
              << " work=" << usage.work << '\n';
    check(fs::remove(dst) && fs::remove(dir),"large tree cleanup");
}

auto eof_nodes(std::istream& first, std::istream& last) {
    return std::array{StreamedNode{1,Type::list,2}, StreamedNode{{},Type::unsigned_integer,0,&first},
                      StreamedNode{{},Type::tuple,1}, StreamedNode{{},Type::string,0,&last}};
}

void eof_tree(const fs::path& dir) {
    check(fs::create_directory(dir),"EOF tree scratch");
    Forward a({}), b({});
    std::istream first(&a), last(&b);
    a.str("*");
    b.str("A");
    first.exceptions(std::ios::badbit|std::ios::failbit|std::ios::eofbit);
    const auto nodes = eof_nodes(first,last);
    Pipe pipe;
    std::ostream sink(&pipe);
    check(!write_standard_eof_tree(dir,{list_registry,nodes,narrow},sink,34) &&
          pipe.str()==std::string(reinterpret_cast<const char*>(list.data()),list.size()), "EOF tree list");
    const std::array defs{FieldDefinition{1,"r",Type::record},FieldDefinition{2,"u",Type::unsigned_integer},
                          FieldDefinition{3,"v",Type::union_value}};
    std::istringstream u("\t"), flag("\1");
    const std::array values{StreamedNode{1,Type::record,1},StreamedNode{2,Type::unsigned_integer,0,&u},
                            StreamedNode{3,Type::union_value,1},StreamedNode{{},Type::boolean,0,&flag}};
    std::ostringstream other;
    check(!write_standard_eof_tree(dir,{defs,values,narrow},other) &&
          other.str()==std::string(reinterpret_cast<const char*>(record.data()),record.size()), "EOF tree record");
    std::istringstream number("*"), text("A");
    auto bad = eof_nodes(number,text);
    const auto reject = [&](Code code,ReadLimits limits={},std::uint64_t cap=1000) {
        std::ostringstream out;
        auto error = write_standard_eof_tree(dir,{list_registry,bad,narrow},out,cap,limits);
        check(error && error->code==code && number.tellg()==0 && text.tellg()==0 &&
              out.str().empty() && fs::is_empty(dir),"EOF metadata rejection");
    };
    bad[3].length = 1;
    reject(Code::invalid_structure);
    bad[3].length = 0;
    bad[3].input = &number;
    reject(Code::invalid_structure);
    bad[3].input = &text;
    bad[2].children = 2;
    reject(Code::invalid_structure);
    bad[2].children = 1;
    reject(Code::resource_limit,{},32);
    ReadLimits limits;
    limits.max_value_depth = 1;
    reject(Code::resource_limit,limits);
    limits.max_value_depth = 2;
    limits.max_validation_nodes = 3;
    reject(Code::resource_limit,limits);
    check(write_standard_eof_tree(dir/"missing",{list_registry,bad,narrow},sink)->code==Code::io_error &&
          number.tellg()==0,"missing scratch");
    std::ostringstream rejected;
    text.str(std::string(250,'x'));
    check(write_standard_eof_tree(dir,{list_registry,bad,narrow},rejected)->code==Code::invalid_width &&
          rejected.str().empty(),"EOF enclosing width");
    const std::array dynamic{FieldDefinition{1,"d",Type::dynamic}};
    std::istringstream euro("\xe2\x82\xac");
    const std::array nested{StreamedNode{1,Type::list,1},StreamedNode{{},Type::string,0,&euro}};
    const auto expected = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,21,0,
                                 1,1,27,1,'d',1,1,7,17,1,5,3,226,130,172});
    limits.max_value_bytes = 1;
    std::ostringstream actual;
    check(!write_standard_eof_tree(dir,{dynamic,nested,narrow},actual,31,limits) &&
          actual.str()==std::string(reinterpret_cast<const char*>(expected.data()),expected.size()),
          "EOF dynamic tree");
    std::istringstream binary(std::string("x\0",2));
    const std::array leaf{StreamedNode{1,Type::list,1},StreamedNode{{},Type::string,0,&binary}};
    std::ostringstream result;
    check(!write_standard_eof_tree(dir,{list_registry,leaf,narrow},result) &&
          result.str().ends_with(std::string("x\0",2)), "EOF embedded zero");
    binary.clear();
    result.setstate(std::ios::badbit);
    check(write_standard_eof_tree(dir,{list_registry,leaf,narrow},result)->code==Code::io_error,"EOF sink");
    for (auto type : {Type::integer,Type::boolean,Type::null}) {
        std::istringstream invalid(type==Type::integer ? "" : "z");
        const std::array fields{StreamedNode{1,Type::list,1},StreamedNode{{},type,0,&invalid}};
        std::ostringstream out;
        auto failure = write_standard_eof_tree(dir,{list_registry,fields,narrow},out);
        check(failure && failure->code==Code::invalid_structure,"invalid EOF scalar");
    }
    check(fs::remove(dir),"EOF tree cleanup");
}
struct FailedLeaf final : std::streambuf {
    std::streamsize xsgetn(char*,std::streamsize) override { throw std::ios_base::failure("leaf"); }
};

void eof_publish(const fs::path& dir) {
    check(fs::create_directory(dir),"tree spool directory");
    const auto dst = dir/"fresh.ddm";
    ReadLimits limits;
    const auto deny = [&](std::string tail,Code code) {
        std::istringstream number("*"), text(tail);
        const auto nodes = eof_nodes(number,text);
        const auto error = publish_standard_eof_tree(dst,{list_registry,nodes,narrow},34,limits);
        auto usage = limits.context->usage();
        check(error && error->code==code && !usage.live_allocated_bytes &&
              !usage.temp_storage_bytes && fs::is_empty(dir),"EOF tree denial");
    };
    limits.context = OperationContext::create({.max_output_bytes=33});
    deny("A",Code::resource_limit);
    limits.context = OperationContext::create({.max_temp_storage_bytes=35});
    deny("A",Code::resource_limit);
    limits.context = OperationContext::create();
    deny("\xe2",Code::invalid_utf8);
    FailedLeaf failed;
    std::istream broken(&failed);
    std::istringstream good("*");
    auto bad = eof_nodes(good,broken);
    auto error = publish_standard_eof_tree(dst,{list_registry,bad,narrow},34,limits);
    check(error && error->code==Code::io_error && fs::is_empty(dir) &&
          !limits.context->usage().temp_storage_bytes,"EOF failed leaf");
    const auto ctx = OperationContext::create();
    limits.context = ctx;
    limits.trace_read = [&](auto offset,auto){ if (offset==27 && ctx->usage().temp_storage_bytes==36) ctx->cancel(); };
    deny("A",Code::cancelled);
    limits.trace_read = {};
    limits.context = OperationContext::create({.max_output_bytes=34,.max_temp_storage_bytes=36});
    std::istringstream first("*"), second("A");
    const auto nodes = eof_nodes(first,second);
    check(!publish_standard_eof_tree(dst,{list_registry,nodes,narrow},34,limits),"EOF tree retry");
    auto usage = limits.context->usage();
    check(usage.peak_temp_storage_bytes==36 && usage.output_bytes==34 &&
          !usage.live_allocated_bytes && !usage.temp_storage_bytes,"EOF tree accounting");
    std::istringstream x("x"), y("y");
    const auto changed = eof_nodes(x,y);
    check(publish_standard_eof_tree(dst,{list_registry,changed,narrow})->code==Code::destination_exists,
          "EOF tree collision");
    std::ifstream file(dst,std::ios::binary);
    std::ostringstream bytes;
    bytes << file.rdbuf();
    file.close();
    check(bytes.str()==std::string(reinterpret_cast<const char*>(list.data()),list.size()) &&
          fs::remove(dst) && fs::remove(dir),"EOF preserved tree");
}

void malformed() {
    const auto reject = [](const Bytes& bytes, Path path, Code code, std::uint64_t offset) {
        auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
        std::ostringstream out;
        auto error = std::get<DocumentError>(reader.stream_scalar_path(1,path,out));
        check(error.code==code && error.offset==offset && error.field_id==1, "nested diagnostic");
        Forward source(bytes);
        std::istream input(&source);
        const auto forward = std::get<DocumentError>(DocumentReader::read_streamed_scalar_path(
            input,bytes.size(),1,path,out));
        check(forward.code==code && forward.offset==offset && forward.field_id==1, "forward diagnostic");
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
    expect_path(bad,1,{0},Type::unsigned_integer,"*"); // Skip invalid sibling payload.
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

int main(int argc, char** argv) {
    write_collections();
    collection_writes();
    ordered_headers();
    feature_bounds();
    registered_shapes();
    registered_construction();
    construction();
    planning();
    dynamic_tree();
    malformed();
    registry_fields();
    registry_cases();
    opaque_fields();
    numeric_fields();
    whole_cases();
    collection_cases();
    identities();
    collection_limits();
    verified_paths();
    list_paths();
    list_limits();
    verified_limits();
    check(argc>=2,"collection scratch");
    registered_imports(argv[1]);
    large_registered(argv[1],argc>2 ? std::stoull(argv[2]) : 131075);
    write_opaque(argv[1]);
    registered_publication(argv[1]);
    ordered_publication(argv[1]);
    large_leaf(argv[1],argc>2 ? std::stoull(argv[2]) : 131075,true,true);
    for (bool custom : {false,true}) large_leaf(argv[1],argc>2 ? std::stoull(argv[2]) : 131075,custom);
    write_numbers(argv[1]);
    large_decimal(argv[1],argc>2 ? std::stoull(argv[2]) : 131075);
    collection_import(argv[1]);
    publish_collections(argv[1]);
    map_scale(argv[1],argc>2 ? std::stoull(argv[2]) : 131075);
    whole_limits();
    budgets(list);
    collection_projection();
    eof_tree(argv[1]);
    eof_publish(argv[1]);
    publish_tree(argv[1]);
    imports(argv[1]);
    for (bool eof : {false,true}) large_tree(argv[1],argc>2 ? std::stoull(argv[2]) : 131075,eof);
    for (bool eof : {false,true}) large_tree(argv[1],argc>2 ? std::stoull(argv[2]) : 131075,eof,true);
    large_tree(argv[1],65536,true);
    list_scale(argc>2 ? std::stoull(argv[2]) : 131075);
    scale(argv[1],argc>2 ? std::stoull(argv[2]) : 131075);
    auto late = record;
    late[36] = std::byte{1};
    Forward source(late);
    std::istream input(&source);
    std::ostringstream partial;
    const std::array<std::uint64_t,1> path{2};
    auto error = std::get<DocumentError>(DocumentReader::read_streamed_scalar_path(
        input,late.size(),1,path,partial));
    check(error.code==Code::invalid_structure && error.offset==36 && partial.str()=="\t", "late root ID");
    const auto values = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,21,0,
        1,1,17,1,'x',1,1,10,4,0,0,6,0,1,1,0,5,0});
    whole(values);
    expect_path(values,1,{0},Type::null,"");
    expect_path(values,1,{1},Type::bytes,"");
    expect_path(values,1,{2},Type::boolean,std::string(1,'\0'));
    expect_path(values,1,{3},Type::string,"");
    const auto dynamic_list = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,21,0,
        1,1,27,1,'x',1,1,7,17,1,5,3,226,130,172});
    whole(dynamic_list);
    expect_path(dynamic_list,1,{0},Type::string,"\xe2\x82\xac");
    const auto wide = literal({68,68,77,0,1,1,1,0,1,1,1,1,1,0,21,0,
        1,1,17,1,'x',1,1,12,1,2,9,49,50,51,52,53,54,55,56,57});
    expect_path(wide,1,{0},Type::integer,"123456789");
    expect_path(list,1,{1,0},Type::string,"A");
    expect_path(list,1,{0},Type::unsigned_integer,"*");
    expect_path(record,1,{2},Type::unsigned_integer,"\t");
    expect_path(record,3,{0},Type::boolean,"\1");
    expect_path(tagged,1,{},Type::unsigned_integer,"*");
    expect_path(record,1,{3},std::nullopt,"");
    expect_path(list,9,{0},std::nullopt,"");
}
