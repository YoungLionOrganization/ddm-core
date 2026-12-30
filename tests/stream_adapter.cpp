// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/storage.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <type_traits>

namespace {
using namespace ddm;
using B = std::byte;

void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "stream adapter check failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)

static_assert(!std::is_copy_constructible_v<StreamSource>);
static_assert(!std::is_move_constructible_v<StreamSink>);

struct Fragments : std::streambuf {
    std::string input, output;
    std::size_t consumed = 0, capacity = 100, calls = 0, seeks = 0;

    std::streamsize xsgetn(char* dest, std::streamsize count) override {
        ++calls;
        const auto n = std::min<std::size_t>({2, static_cast<std::size_t>(count), input.size() - consumed});
        input.copy(dest, n, consumed);
        consumed += n;
        return static_cast<std::streamsize>(n);
    }
    std::streamsize xsputn(const char* src, std::streamsize count) override {
        ++calls;
        const auto n = std::min<std::size_t>({3, static_cast<std::size_t>(count), capacity - output.size()});
        output.append(src, n);
        return static_cast<std::streamsize>(n);
    }
    pos_type seekpos(pos_type, std::ios::openmode) override { ++seeks; return pos_type(-1); }
    pos_type seekoff(off_type, std::ios::seekdir, std::ios::openmode) override { ++seeks; return pos_type(-1); }
};

void forward() {
    Fragments buffer;
    buffer.input = "abcde";
    StreamSource source(buffer);
    StreamSink sink(buffer);
    CHECK(!source.random_access() && !sink.random_access() && !source.extent() && !sink.extent());
    CHECK(source.seek(1)->code == DocumentErrorCode::unsupported_feature);
    CHECK(sink.seek(0)->code == DocumentErrorCode::unsupported_feature);
    std::array<B, 7> bytes{};
    bytes.fill(B{99});
    const auto read = source.read_exact(bytes);
    CHECK(read.error && read.error->code == DocumentErrorCode::truncated_input);
    CHECK(read.transferred == 5 && read.error->offset == 5 && source.position() == 5);
    CHECK(bytes[5] == B{99} && bytes[6] == B{99} && buffer.calls == 4);
    buffer.capacity = 4;
    const auto write = sink.write_exact(bytes);
    CHECK(write.error && write.error->code == DocumentErrorCode::io_error);
    CHECK(write.transferred == 4 && write.error->offset == 4 && sink.position() == 4);
    CHECK(buffer.output == "abcd" && buffer.calls == 7 && buffer.seeks == 0);
}

void seekable() {
    std::stringbuf buffer("abcdef");
    StreamSource source(buffer, {true, 6});
    CHECK(source.random_access() && source.extent() == 6 && !source.seek(4));
    std::array<B, 2> bytes{};
    CHECK(!source.read_exact(bytes).error && bytes[0] == B{'e'} && bytes[1] == B{'f'});
    CHECK(!source.read_exact({}).error && source.position() == 6);
    CHECK(source.read_exact(bytes).error->code == DocumentErrorCode::truncated_input);
    CHECK(source.seek(7)->offset == 6 && source.position() == 6);
    CHECK(!source.seek(1) && !source.read_exact(bytes).error && bytes[0] == B{'b'});
    std::stringbuf target("12345");
    StreamSink sink(target, {true, 5});
    CHECK(sink.random_access() && sink.extent() == 5 && !sink.seek(3));
    CHECK(!sink.write_exact(bytes).error && target.str() == "123bc");
    CHECK(sink.write_exact(bytes).error->code == DocumentErrorCode::resource_limit);
    CHECK(!sink.write_exact({}).error && !sink.seek(0));
    CHECK(!sink.write_exact(bytes).error && target.str() == "bc3bc");
}
}  // namespace

int main() {
    forward();
    seekable();
}
