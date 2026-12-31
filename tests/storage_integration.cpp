// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/blob_stream.hpp>
#include <ddm/lazy.hpp>
#include <ddm/storage.hpp>

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace {
using namespace ddm;
using Bytes = std::vector<std::byte>;

// ddm-conformance fixtures/blob-chunks.md, first vector
constexpr unsigned char fixture[]{
    0x44, 0x44, 0x4D, 0x00, 0x01, 0x01, 0x10, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x00,
    0x00, 0x0A, 0x02,
    0x00, 0x09, 0x09, 0x83, 0x92, 0x06, 0xE3, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
    0x00, 0x09, 0x09, 0x83, 0x92, 0x06, 0xE3, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
};

void check(bool ok) {
    if (!ok) std::abort();
}

template<class T>
T take(DocumentResult<T> value) { return std::get<T>(std::move(value)); }

void retained() {
    const auto raw = std::as_bytes(std::span{fixture});
    std::weak_ptr<const Bytes> weak;
    ReadLimits limits;
    limits.context = std::make_shared<OperationContext>();
    {
        auto view = [&] {
            Bytes data(2);
            data.insert(data.end(), raw.begin(), raw.end());
            data.push_back(std::byte{0});
            auto owner = std::make_shared<const Bytes>(std::move(data));
            weak = owner;
            auto root = take(MemorySource::from_shared(owner, 100));
            auto section = take(take(root.section(1, 53)).section(1, 51));
            check(std::holds_alternative<DocumentError>(
                DocumentReader::open_source(take(section.section(0, 50)))));
            OperationLimits low;
            low.max_retained_bytes = 50;
            ReadLimits denied;
            denied.context = std::make_shared<OperationContext>(low);
            check(std::get<DocumentError>(DocumentReader::open_source(section, denied)).code ==
                  DocumentErrorCode::resource_limit);
            auto reader = take(DocumentReader::open_source(section, limits));
            check(!reader.validate_all());
            LazyReader lazy(reader);
            check(take(lazy.blob_range(7, 4)) == Bytes{std::byte{'8'}, std::byte{'9'}, std::byte{'1'}, std::byte{'2'}});
            auto direct = take(reader.byte_view(0, raw.size()));
            check(direct.bytes().data() == owner->data() + 2);
            return direct;
        }();
        check(!weak.expired() && std::ranges::equal(view.bytes(), raw));
        check(limits.context->usage().retained_bytes == raw.size());
    }
    check(weak.expired() && !limits.context->usage().retained_bytes);
}


class PipeBuffer final : public std::stringbuf {
public:
    using std::stringbuf::stringbuf;
    std::streamsize step = 65536;
private:
    pos_type seekoff(off_type, std::ios_base::seekdir, std::ios_base::openmode) override {
        std::abort();
    }
    pos_type seekpos(pos_type, std::ios_base::openmode) override { std::abort(); }
    std::streamsize xsgetn(char* p, std::streamsize n) override {
        return std::stringbuf::xsgetn(p, std::min(step, n));
    }
    std::streamsize xsputn(const char* p, std::streamsize n) override {
        return std::stringbuf::xsputn(p, std::min(step, n));
    }
};

void forward_blob() {
    constexpr unsigned char digest[]{
        0xb5,0x86,0x7a,0x2a,0x76,0x36,0x6b,0x30,0x4f,0x83,0x34,0xd3,0x8e,0x94,0xa7,0x7d,
        0xde,0x29,0xb4,0xa9,0x35,0x09,0x8d,0x7a,0xd2,0x44,0x8a,0x4f,0xef,0xc8,0x41,0x74};
    const auto hash_probe = sha256({});
    const bool missing_hash = std::holds_alternative<TransformError>(hash_probe) &&
                              std::get<TransformError>(hash_probe) == TransformError::provider_unavailable;
    for (auto codec : {CompressionCodec::none, CompressionCodec::zstd,
                       CompressionCodec::lz4, CompressionCodec::deflate}) {
        for (bool hash : {false, true}) {
            PipeBuffer in("123456789123456789!"), out;
            in.step = 2;
            out.step = 3;
            auto context = std::make_shared<OperationContext>();
            StreamSource source(in, {false, 25, context, 7});
            StreamSink sink(out, {false, {}, context, 11});
            auto result = write_blob_stream_exact(source, sink, 18, 9, codec, hash);
            if (!compression_available(codec) || (hash && missing_hash)) {
                check(std::get<DocumentError>(result).code == DocumentErrorCode::provider_unavailable);
                check(source.position() == 7 && sink.position() == 11);
                continue;
            }
            const auto report = take(std::move(result));
            const auto wire = out.str();
            check(report.logical_bytes == 18 && report.encoded_bytes == wire.size());
            check(source.position() == 25 && sink.position() == 11 + wire.size() && in.sgetc() == '!');
            check(context->usage().input_bytes == 18 && context->usage().output_bytes == wire.size());
            check(report.logical_sha256.has_value() == hash);
            if (hash) check(std::ranges::equal(*report.logical_sha256, std::as_bytes(std::span{digest})));
            if (codec == CompressionCodec::none)
                check(std::ranges::equal(std::as_bytes(std::span{wire}), std::as_bytes(std::span{fixture})));
            PipeBuffer encoded(wire + "!"), decoded;
            std::istream input(&encoded);
            std::ostream output(&decoded);
            check(!DocumentReader::read_streamed_blob_range(input, wire.size(), 7, 4, output));
            check(decoded.str() == "8912" && input.peek() == '!');
        }
    }
}

void forward_boundaries() {
    using enum DocumentErrorCode;
    for (const auto& payload : {std::string{}, std::string{"abcde"}}) {
        PipeBuffer in(payload + "!"), out;
        StreamSource source(in);
        StreamSink sink(out);
        const auto expected = sha256(std::as_bytes(std::span{payload}));
        const auto* digest = std::get_if<Sha256Digest>(&expected);
        const auto report = take(write_blob_stream_exact(source, sink, payload.size(), 2,
                                                        CompressionCodec::none, digest != nullptr));
        check(report.logical_bytes == payload.size() && report.encoded_bytes == out.str().size());
        check(in.sgetc() == '!' && (!digest || report.logical_sha256 == *digest));
        PipeBuffer wire(out.str()), plain;
        std::istream input(&wire);
        std::ostream output(&plain);
        check(!DocumentReader::read_streamed_blob_range(input, report.encoded_bytes, 0,
                                                       payload.size(), output));
        check(plain.str() == payload);
    }

    PipeBuffer in("abc"), out;
    StreamSource source(in);
    StreamSink sink(out);
    check(std::get<DocumentError>(write_blob_stream_exact(source, sink, 3, 0)).code == invalid_structure);
    check(!source.position() && !sink.position());
    auto short_read = write_blob_stream_exact(source, sink, 4, 2);
    check(std::get<DocumentError>(short_read).code == truncated_input && source.position() == 3);
    check(sink.position() == 28 && out.str().size() == 28);

    PipeBuffer full("123456789123456789"), limited;
    StreamSource from(full);
    StreamSink to(limited, {false, sizeof fixture - 1});
    auto overflow = write_blob_stream_exact(from, to, 18, 9);
    check(std::get<DocumentError>(overflow).code == resource_limit);
    check(from.position() == 18 && to.position() == sizeof fixture - 9);

    std::string damaged(reinterpret_cast<const char*>(fixture), sizeof fixture);
    damaged.back() = 0;
    PipeBuffer wire(damaged), plain;
    std::istream input(&wire);
    std::ostream output(&plain);
    const auto error = DocumentReader::read_streamed_blob_range(input, damaged.size(), 0, 18, output);
    check(error && error->code == integrity_failure && plain.str() == "123456789");

    if (std::holds_alternative<Sha256Digest>(sha256({}))) {
        OperationLimits budget;
        budget.max_work = 2;
        auto context = std::make_shared<OperationContext>(budget);
        PipeBuffer data("abcd"), target;
        StreamSource src(data, {false, {}, context});
        StreamSink dst(target, {false, {}, context});
        auto denied = write_blob_stream_exact(src, dst, 4, 2, CompressionCodec::none, true);
        check(std::get<DocumentError>(denied).code == resource_limit);
        check(context->usage().work == 2 && !context->usage().live_allocated_bytes);
    }
}
void streamed() {
    using enum DocumentErrorCode;
    OperationLimits budget;
    budget.max_input_bytes = 18;
    budget.max_output_bytes = sizeof fixture;
    auto context = std::make_shared<OperationContext>(budget);
    std::stringbuf in("123456789123456789!");
    std::stringbuf out;
    StreamSource source(in, {false, 19, context});
    StreamSink sink(out, {false, sizeof fixture, context});
    check(!write_blob_stream(source, sink, 18, 9));
    const auto encoded = out.str();
    check(std::ranges::equal(std::as_bytes(std::span{encoded}), std::as_bytes(std::span{fixture})));
    check(source.position() == 18 && in.sgetc() == '!' && sink.position() == sizeof fixture);
    check(context->usage().input_bytes == 18 && context->usage().output_bytes == sizeof fixture);
    std::stringbuf short_input("abc");
    std::stringbuf partial;
    StreamSource bad(short_input);
    StreamSink target(partial);
    auto error = write_blob_stream(bad, target, 9, 9);
    check(error && error->code == truncated_input && error->offset == 3 && bad.position() == 3);
    StreamSink small(partial, {false, 1});
    check(write_blob_stream(bad, small, 9, 9)->code == resource_limit && small.position() == 0);
    check(write_blob_stream(bad, sink, 9, 9)->code == invalid_structure);
    CancellationToken cancel;
    cancel.cancel();
    auto stopped = std::make_shared<OperationContext>(budget, cancel);
    StreamSource cancelled_source(in, {false, {}, stopped});
    StreamSink cancelled_sink(out, {false, {}, stopped});
    check(write_blob_stream(cancelled_source, cancelled_sink, 9, 9)->code == cancelled);
}
}  // namespace

int main() {
    retained();
    streamed();
    forward_blob();
    forward_boundaries();
}
