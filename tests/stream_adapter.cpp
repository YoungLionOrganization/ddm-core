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

struct Faults : std::streambuf {
    int calls = 0;
    int seeks = 0;

    std::streamsize xsgetn(char* dest, std::streamsize) override {
        if (++calls == 2) throw 1;
        *dest = 'z';
        return 1;
    }
    std::streamsize xsputn(const char*, std::streamsize) override {
        ++calls;
        throw std::bad_alloc{};
    }
    pos_type seekpos(pos_type pos, std::ios::openmode mode) override {
        CHECK(mode == std::ios::in);
        ++seeks;
        if (seeks == 1) return pos_type(-1);
        if (seeks == 2) return pos_type(1);
        return pos;
    }
};

void failures() {
    using enum DocumentErrorCode;
    Faults buffer;
    StreamSource source(buffer, {true, 10, {}, 4});
    std::array<B, 2> bytes{};
    auto result = source.read_exact(bytes);
    CHECK(result.transferred == 1 && bytes[0] == B{'z'} && bytes[1] == B{});
    CHECK(result.error->code == io_error && result.error->offset == 5 && source.position() == 5);
    CHECK(source.read_exact(bytes).error && buffer.calls == 2);
    CHECK(source.seek(0)->code == io_error && source.position() == 5);
    CHECK(source.seek(0)->code == io_error && source.position() == 5);
    CHECK(source.read_exact(bytes).error && buffer.calls == 2);
    CHECK(!source.seek(0) && !source.read_exact(bytes).error && source.position() == 2);
    Faults output;
    StreamSink sink(output);
    CHECK(sink.write_exact(bytes).error->code == resource_limit);
    CHECK(sink.write_exact(bytes).error->code == io_error && output.calls == 1);
    const auto max = std::numeric_limits<std::uint64_t>::max();
    Fragments edge;
    StreamSink last(edge, {true, {}, {}, max - 1});
    CHECK(last.seek(max)->code == resource_limit && edge.seeks == 0);
    CHECK(last.write_exact(bytes).error->code == resource_limit && edge.calls == 0);
    CHECK(!last.write_exact(std::span{bytes}.first(1)).error && last.position() == max);
    CHECK(!last.write_exact({}).error && edge.calls == 1);
}

struct Cancelling : Fragments {
    CancellationToken token;
    std::streamsize xsputn(const char* src, std::streamsize n) override {
        token.cancel();
        return Fragments::xsputn(src, n);
    }
};

void accounting() {
    using enum DocumentErrorCode;
    OperationLimits budget;
    budget.max_input_bytes = 5;
    budget.max_output_bytes = 5;
    Cancelling output;
    const auto context = std::make_shared<OperationContext>(budget, output.token);
    StreamOptions options{false, {}, context};
    Fragments input;
    input.input = "12345";
    std::array<B, 5> bytes{};
    StreamSource source(input, options);
    CHECK(!source.read_exact(bytes).error && input.calls == 3);
    CHECK(source.read_exact(bytes).error->code == resource_limit && input.calls == 3);
    StreamSink sink(output, options);
    const auto result = sink.write_exact(bytes);
    CHECK(result.error->code == cancelled && result.error->offset == 3 && result.transferred == 3);
    CHECK(output.output == "123" && output.calls == 1 && sink.position() == 3);
    CHECK(context->usage().input_bytes == 5 && context->usage().output_bytes == 5);
    CHECK(source.read_exact({}).error->code == cancelled);
    Fragments limited;
    budget.max_output_bytes = 4;
    StreamSink small(limited, {false, {}, std::make_shared<OperationContext>(budget)});
    CHECK(small.write_exact(bytes).error->code == resource_limit && limited.calls == 0);
}

void independent_bytes() {
    // First stored vector from ddm-conformance fixtures/blob-chunks.md.
    constexpr unsigned char fixture[]{
        0x44, 0x44, 0x4D, 0x00, 0x01, 0x01, 0x10, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x00,
        0x00, 0x0A, 0x02,
        0x00, 0x09, 0x09, 0x83, 0x92, 0x06, 0xE3, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
        0x00, 0x09, 0x09, 0x83, 0x92, 0x06, 0xE3, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
    };
    Fragments in, out;
    in.input.assign(reinterpret_cast<const char*>(fixture), sizeof fixture);
    StreamSource source(in, {false, sizeof fixture});
    StreamSink sink(out, {false, sizeof fixture});
    std::array<B, sizeof fixture> bytes{};
    const auto read = source.read_exact(bytes);
    CHECK(!read.error && read.transferred == sizeof fixture && in.calls == 26);
    CHECK(std::ranges::equal(bytes, std::as_bytes(std::span{fixture})));
    const auto written = sink.write_exact(bytes);
    CHECK(!written.error && written.transferred == sizeof fixture && out.calls == 17);
    CHECK(out.output == in.input && !in.seeks && !out.seeks);
}

struct Counting : std::streambuf {
    std::size_t calls = 0;
    std::streamsize xsputn(const char*, std::streamsize n) override {
        CHECK(n > 0 && n <= 65536);
        ++calls;
        return n;
    }
};

void chunks() {
    Counting buffer;
    StreamSink sink(buffer);
    const std::vector<B> data(131073);
    const auto result = sink.write_exact(data);
    CHECK(!result.error && result.transferred == data.size() && buffer.calls == 3);
}
}  // namespace

int main() {
    forward();
    seekable();
    failures();
    accounting();
    independent_bytes();
    chunks();
}
