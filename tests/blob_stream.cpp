// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/blob_stream.hpp"

#include "ddm/binary.hpp"
#include "ddm/writer.hpp"

#include <algorithm>
#include <future>
#include <thread>
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using ddm::DocumentErrorCode;
using Bytes = std::vector<std::byte>;

void check(bool condition, std::string_view label) {
    if (!condition) {
        std::cerr << label << '\n';
        std::exit(EXIT_FAILURE);
    }
}

std::span<const std::byte> bytes(std::string_view value) {
    return std::as_bytes(std::span{value});
}

void expect_error(std::optional<ddm::DocumentError> error, DocumentErrorCode code,
                  std::uint64_t offset, std::string_view label) {
    check(error && error->code == code && error->offset == offset, label);
}

class NonseekableInput : public std::streambuf {
public:
    explicit NonseekableInput(std::span<char> input) {
        setg(input.data(), input.data(), input.data() + input.size());
    }
};

class NonseekableOutput : public std::streambuf {
public:
    std::string data;

private:
    std::streamsize xsputn(const char* value, std::streamsize count) override {
        data.append(value, static_cast<std::size_t>(count));
        return count;
    }
};

class RejectingOutput : public std::streambuf {
private:
    std::streamsize xsputn(const char*, std::streamsize) override { return 0; }
};

class BrokenInput : public std::streambuf {
private:
    std::streamsize xsgetn(char*, std::streamsize) override { throw std::runtime_error("read failure"); }
};

void raw_round_trip() {
    std::array input_bytes{'1', '2', '3', '4', '5', '6', '7', '8', '9', '0'};
    NonseekableInput source(input_bytes);
    NonseekableOutput target;
    std::istream input(&source);
    input.exceptions(std::ios::eofbit | std::ios::failbit | std::ios::badbit);
    std::ostream output(&target);
    check(!ddm::write_blob_stream(input, output, input_bytes.size(), 4), "write raw nonseekable streams");

    const auto decoded = ddm::DocumentReader::open_memory(bytes(target.data));
    const auto* reader = std::get_if<ddm::DocumentReader>(&decoded);
    check(reader && reader->blob_size() == 10 && !reader->validate_all(), "read streamed BlobDDM");
    // DDM-03: force the second verification to finish ahead of the first.
    ddm::ReadLimits limits;
    limits.blob_workers = 4;
    auto context = limits.context = ddm::OperationContext::create();
    std::promise<void> second;
    auto ready = second.get_future();
    limits.trace_read = [&](auto at, auto) {
        if (at == 26) check(ready.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                            "second verification precedes first payload read");
    };
    limits.blob_verified = [&](auto i) { if (i == 1) second.set_value(); };
    const auto run = [&](const ddm::ReadLimits& options, std::ostream& sink) {
        return std::get<ddm::DocumentReader>(ddm::DocumentReader::open_memory(bytes(target.data), options))
            .stream_blob_range(1, 9, sink);
    };
    std::ostringstream serial, parallel;
    check(!reader->stream_blob_range(1, 9, serial) && !run(limits, parallel) &&
          parallel.str() == serial.str() && parallel.str() == "234567890" &&
          context->usage().live_allocated_bytes == 0, "drain partial slices in order and join");
    limits.trace_read = {};
    limits.blob_parallel_bytes = 4;
    const auto caller = std::this_thread::get_id();
    limits.blob_verified = [&](auto) { check(caller == std::this_thread::get_id(), "serial fallback"); };
    std::ostringstream fallback;
    check(!run(limits, fallback) && fallback.str() == serial.str(), "one buffer budget");
    limits.blob_parallel_bytes = 10;
    limits.blob_verified = {};
    limits.context = ddm::OperationContext::create({.max_output_bytes = 3});
    std::ostringstream prefix;
    expect_error(run(limits, prefix), DocumentErrorCode::resource_limit, 4, "output budget");
    check(prefix.str() == "234" && limits.context->usage().live_allocated_bytes == 0,
          "only first slice accepted");
    limits.context = context;
    limits.blob_verified = [&](auto i) { if (!i) context->cancel(); };
    std::ostringstream stopped;
    expect_error(run(limits, stopped), DocumentErrorCode::cancelled, 1, "cancel before delivery");
    check(stopped.str().empty() && context->usage().live_allocated_bytes == 0, "release cancelled batch");
    auto wire = target.data;
    NonseekableInput pipe_source(wire);
    std::istream forward(&pipe_source);
    std::ostringstream tail;
    ddm::ReadLimits single;
    single.blob_workers = 4;
    single.blob_verified = [&](auto i) {
        check(i != 0 && std::this_thread::get_id() == caller, "forward skips prefix and runs serially");
    };
    check(!ddm::DocumentReader::read_streamed_blob_range(forward, wire.size(), 5, 4, tail, single)
          && tail.str() == "6789", "forward range across short final chunk");
    // Derive the exact metadata charge for this build, then deny the
    // last vector growth. A failed open must release earlier extents.
    ddm::ReadLimits bounded;
    bounded.context = ddm::OperationContext::create();
    {
        const auto indexed = ddm::DocumentReader::open_memory(bytes(target.data), bounded);
        check(std::holds_alternative<ddm::DocumentReader>(indexed), "measure directory charge");
    }
    const auto peak = bounded.context->usage().peak_allocated_bytes;
    bounded.context = ddm::OperationContext::create({.max_live_allocated_bytes = peak-1});
    const auto denied = ddm::DocumentReader::open_memory(bytes(target.data), bounded);
    expect_error(std::get<ddm::DocumentError>(denied), DocumentErrorCode::resource_limit, 41,
                 "deny last index growth");
    check(!bounded.context->usage().live_allocated_bytes, "release failed index");
    // Three chunks occupy [19,30), [30,41), [41,50).
    const auto plan = [&](std::uint64_t offset, std::uint64_t remove, std::uint64_t insert) {
        return std::get<ddm::BlobSplicePlan>(reader->plan_blob_splice(offset, remove, insert));
    };
    check(plan(3, 3, 2) == ddm::BlobSplicePlan{0, 2, 19, 41, 3, 2, 9}, "plan cross-chunk edit");
    check(plan(4, 4, 0) == ddm::BlobSplicePlan{1, 2, 30, 41, 0, 0, 6}, "erase one whole chunk");
    check(plan(4, 0, 5) == ddm::BlobSplicePlan{1, 1, 30, 30, 0, 0, 15}, "insert on boundary");
    check(plan(5, 0, 5) == ddm::BlobSplicePlan{1, 2, 30, 41, 1, 3, 15}, "insert inside chunk");
    check(plan(10, 0, 1) == ddm::BlobSplicePlan{3, 3, 50, 50, 0, 0, 11}, "append at EOF");
    check(plan(0, 10, 0) == ddm::BlobSplicePlan{0, 3, 19, 50, 0, 0, 0}, "erase entire blob");
    check(plan(9, 0, 0) == ddm::BlobSplicePlan{3, 3, 50, 50, 0, 0, 10}, "no-op touches no chunks");
    constexpr auto maximum = std::numeric_limits<std::uint64_t>::max();
    check(std::get<ddm::DocumentError>(reader->plan_blob_splice(1, maximum, 0)).code ==
              DocumentErrorCode::invalid_structure, "reject wrapping removal");
    check(std::get<ddm::DocumentError>(reader->plan_blob_splice(1, 0, maximum)).code ==
              DocumentErrorCode::resource_limit, "reject wrapping result");
    const auto middle = reader->blob_range(3, 5);
    const auto* payload = std::get_if<Bytes>(&middle);
    check(payload && std::ranges::equal(*payload, bytes("45678")), "read across streamed chunks");

    const std::array chunks{ddm::BlobChunkInput{bytes("1234")}, ddm::BlobChunkInput{bytes("5678")},
                            ddm::BlobChunkInput{bytes("90")}};
    const auto memory = ddm::encode_blob(chunks, 255);
    const auto* encoded = std::get_if<Bytes>(&memory);
    check(encoded && std::ranges::equal(bytes(target.data), *encoded), "match raw memory writer framing");
}

void compressed_round_trip() {
    std::istringstream input("12345678901234567890");
    std::ostringstream output;
    const auto error = ddm::write_blob_stream(input, output, 20, 9, true);
    if (!ddm::zstd_available()) {
        expect_error(error, DocumentErrorCode::provider_unavailable, 0, "reject absent Zstd provider");
        check(input.tellg() == 0 && output.str().empty(), "preserve streams when Zstd is unavailable");
        return;
    }

    check(!error, "write Zstd BlobDDM");
    const auto encoded = output.str();
    const auto decoded = ddm::DocumentReader::open_memory(bytes(encoded));
    const auto* reader = std::get_if<ddm::DocumentReader>(&decoded);
    check(reader && reader->blob_size() == 20 && !reader->validate_all(), "validate streamed Zstd frames");
    const auto range = reader->blob_range(7, 4);
    const auto* payload = std::get_if<Bytes>(&range);
    check(payload && std::ranges::equal(*payload, bytes("8901")), "read across Zstd chunk boundary");
}

void extra_codec_round_trips() {
    for (const auto codec : {ddm::CompressionCodec::lz4, ddm::CompressionCodec::deflate}) {
        std::istringstream input("12345678901234567890");
        std::ostringstream output;
        const auto error = ddm::write_blob_stream_with_codec(input, output, 20, 9, codec);
        const std::array chunks{ddm::BlobCodecChunk{bytes("123456789"), codec},
                                ddm::BlobCodecChunk{bytes("01234567890")}};
        const auto memory = ddm::encode_blob_with_codecs(chunks);
        if (!ddm::compression_available(codec)) {
            expect_error(error, DocumentErrorCode::provider_unavailable, 0, "reject a disabled codec");
            check(input.tellg() == 0 && output.str().empty(), "disabled codec preserves the streams");
            check(std::get<ddm::DocumentError>(memory).code == DocumentErrorCode::provider_unavailable,
                  "in-memory encoder rejects a disabled codec");
            continue;
        }
        check(!error, "stream alternate compressed BlobDDM");
        const auto verify = [](std::span<const std::byte> encoded) {
            const auto reader = std::get<ddm::DocumentReader>(ddm::DocumentReader::open_memory(encoded));
            check(reader.blob_size() == 20 && !reader.validate_all(), "validate alternate framed codecs");
            std::ostringstream range;
            check(!reader.stream_blob_range(7, 4, range) && range.str() == "8901",
                  "stream ranges across alternate codec chunks");
        };
        const auto encoded = output.str();
        verify(bytes(encoded));
        verify(std::get<Bytes>(memory));
    }
}

void authenticated_round_trips() {
    ddm::BlobIdentity identity{};
    identity[0] = std::byte{0x55};
    ddm::Aes256Key key{};
    key[1] = std::byte{0x37};
    constexpr std::uint64_t key_id = 91;
    ddm::ReadLimits limits;
    limits.blob_key = [&](std::uint64_t id) {
        return id == key_id ? std::optional{key} : std::nullopt;
    };
    for (const auto codec : {ddm::CompressionCodec::none, ddm::CompressionCodec::zstd,
                             ddm::CompressionCodec::lz4, ddm::CompressionCodec::deflate}) {
        std::string plain = "0123456789abcdefgh";
        NonseekableInput source(plain);
        NonseekableOutput target;
        std::istream input(&source);
        std::ostream output(&target);
        const auto error = ddm::write_authenticated_blob_stream(input, output, plain.size(), 8,
                                                                identity, key_id, key, codec);
        if (!ddm::aes_gcm_available() || !ddm::compression_available(codec)) {
            expect_error(error, DocumentErrorCode::provider_unavailable, 0, "report unavailable auth or codec");
            check(input.peek() == '0' && target.data.empty(), "provider failure preserves streams");
            continue;
        }
        check(!error, "write authenticated BlobDDM to a nonseekable stream");
        auto read = ddm::DocumentReader::open_memory(bytes(target.data), limits);
        auto& reader = std::get<ddm::DocumentReader>(read);
        check(reader.blob_identity() == identity && reader.blob_size() == plain.size() && !reader.validate_all(),
              "validate streamed mode 13 framing");
        std::ostringstream excerpt;
        check(!reader.stream_blob_range(6, 7, excerpt) && excerpt.str() == plain.substr(6, 7),
              "authenticate every touched chunk before streaming ranges");
        auto parallel_limits = limits;
        parallel_limits.blob_workers = 4;
        parallel_limits.context = ddm::OperationContext::create();
        NonseekableInput pipe_source(target.data);
        std::istream pipe(&pipe_source);
        std::ostringstream streamed;
        check(!ddm::DocumentReader::read_streamed_blob_range(
                  pipe, target.data.size(), 9, 9, streamed, parallel_limits) &&
              streamed.str() == plain.substr(9) &&
              parallel_limits.context->usage().live_allocated_bytes == 0,
              "skip first authenticated extent, then verify and decode forward");
        std::ostringstream ordered;
        check(!std::get<ddm::DocumentReader>(
                   ddm::DocumentReader::open_memory(bytes(target.data), parallel_limits))
                   .stream_blob_range(0, plain.size(), ordered) && ordered.str() == plain,
              "decode authenticated frames in parallel");

        // The current framing stores the 16-byte blob identity just after
        // the count. Modifying it leaves CRC intact and must fail GCM.
        const auto width = static_cast<unsigned char>(target.data[10]);
        target.data[17 + 2 * width] ^= 1;
        read = ddm::DocumentReader::open_memory(bytes(target.data), limits);
        std::ostringstream rejected;
        const auto failure = std::get<ddm::DocumentReader>(read).stream_blob_range(0, 1, rejected);
        check(failure && failure->code == DocumentErrorCode::integrity_failure && rejected.str().empty(),
              "tampered identity exposes no plaintext");
    }

    std::istringstream source("a");
    std::ostringstream rejected;
    expect_error(ddm::write_authenticated_blob_stream(source, rejected, 0, 1, identity, key_id, key),
                 DocumentErrorCode::invalid_structure, 0, "mode 13 requires at least one chunk");
    if (ddm::aes_gcm_available()) {
        expect_error(ddm::write_authenticated_blob_stream(source, rejected, 1, 1, identity, key_id, key,
                                                         ddm::CompressionCodec::none, 32),
                     DocumentErrorCode::resource_limit, 0, "bound encoded output before reading");
    }
    check(source.peek() == 'a' && rejected.str().empty(), "invalid output constraints preserve streams");
}

void invalid_streams() {
    std::istringstream empty;
    std::ostringstream zero_chunks;
    check(!ddm::write_blob_stream(empty, zero_chunks, 0, 1, true), "write empty BlobDDM");
    const auto encoded_empty = zero_chunks.str();
    const auto decoded = ddm::DocumentReader::open_memory(bytes(encoded_empty));
    const auto* reader = std::get_if<ddm::DocumentReader>(&decoded);
    check(reader && reader->blob_size() == 0 && !reader->validate_all(), "validate empty BlobDDM");

    std::ostringstream output;
    std::istringstream missing("abcde");
    missing.exceptions(std::ios::eofbit | std::ios::failbit | std::ios::badbit);
    expect_error(ddm::write_blob_stream(missing, output, 6, 3), DocumentErrorCode::truncated_input, 5,
                 "report first missing logical byte");
    const auto partial = output.str();
    check(std::holds_alternative<ddm::DocumentError>(ddm::DocumentReader::open_memory(bytes(partial))),
          "short input leaves an incomplete document");

    std::istringstream extra("abcdefg");
    expect_error(ddm::write_blob_stream(extra, output, 6, 3), DocumentErrorCode::invalid_structure, 6,
                 "reject surplus logical bytes");
    check(extra.get() == 'g', "surplus byte remains unread");

    std::istringstream invalid("a");
    const auto unchanged = output.str();
    expect_error(ddm::write_blob_stream(invalid, output, 1, 0), DocumentErrorCode::invalid_structure, 0,
                 "reject zero chunk size before writing");
    expect_error(ddm::write_blob_stream(invalid, output, std::numeric_limits<std::uint64_t>::max(), 1),
                 DocumentErrorCode::resource_limit, 0, "reject unrepresentable raw output size");
    check(output.str() == unchanged, "invalid framing leaves output unchanged");

    RejectingOutput rejected;
    std::ostream failed_output(&rejected);
    failed_output.exceptions(std::ios::failbit | std::ios::badbit);
    expect_error(ddm::write_blob_stream(invalid, failed_output, 1, 1), DocumentErrorCode::io_error, 0,
                 "report output failure with stream exceptions enabled");

    BrokenInput broken;
    std::istream failed_input(&broken);
    failed_input.exceptions(std::ios::failbit | std::ios::badbit);
    expect_error(ddm::write_blob_stream(failed_input, output, 1, 1), DocumentErrorCode::io_error, 0,
                 "report stream buffer exception as an input failure");
}

void large_blob_framing() {
    // Crossing four GiB in the declared extent requires no allocation of the
    // absent data. The first read still requests only the caller's one-byte chunk.
    constexpr std::uint64_t logical_size = (std::uint64_t{1} << 32) + 5;
    std::istringstream input("x");
    std::ostringstream output;
    expect_error(ddm::write_blob_stream(input, output, logical_size, 1),
                 DocumentErrorCode::truncated_input, 1, "write a bounded prefix for a declared size above four GiB");
    const auto prefix = output.str();
    check(prefix.size() == 43 && prefix[10] == 5, "select a length width that preserves the chunk count");
    ddm::BinaryReader fields(bytes(prefix).subspan(22));
    std::uint64_t count = 0;
    check(fields.read_uint_le(5, count) == ddm::BinaryError::none && count == logical_size,
          "encode the complete 64-bit chunk count");
}

}  // namespace

#include "../src/stream_io.hpp"

namespace {

void stream_cursor_contract() {
    std::istringstream input("ABC");
    ddm::detail::StreamReadCursor reader(input, 10);
    std::array<std::byte, 5> scratch{};
    scratch.fill(std::byte{0x7f});
    const auto truncated = reader.read_bytes(scratch);
    check(truncated && truncated->code == DocumentErrorCode::truncated_input &&
          truncated->offset == 13 && reader.position() == 10 && reader.last_transferred() == 3,
          "failed stream read preserves cursor position and reports partial external I/O count");

    std::istringstream seekable("ABCDEF");
    ddm::detail::StreamReadCursor cursor(seekable);
    std::uint64_t num = 99;
    check(cursor.read_uint_le(0, num) && num == 99 && cursor.position() == 0,
          "invalid stream uint width preserves value and position");
    check(cursor.seek(2) == std::nullopt && cursor.position() == 2 &&
          !cursor.read_uint_le(2, num) && num == 0x4443 && cursor.position() == 4,
          "stream read cursor tracks seek and little-endian reads");

    std::ostringstream out_buf;
    ddm::detail::StreamWriteCursor writer(out_buf, 100);
    const auto bad_width = writer.write_uint_le(9, 1);
    check(bad_width && bad_width->code == DocumentErrorCode::invalid_width &&
          writer.position() == 100 && out_buf.str().empty(),
          "failed write_uint_le preserves stream and cursor position");

    RejectingOutput rejecting;
    std::ostream bad_stream(&rejecting);
    ddm::detail::StreamWriteCursor failing_writer(bad_stream, 50);
    const auto io_err = failing_writer.write_bytes(bytes("hi"));
    check(io_err && io_err->code == DocumentErrorCode::io_error && io_err->offset == 50 &&
          failing_writer.position() == 50 && failing_writer.last_transferred() == 0,
          "failed stream write preserves cursor position and reports written byte count");
}

class AllocThrowingInput : public std::streambuf {
protected:
    int_type underflow() override { throw std::bad_alloc{}; }
};

void operation_context_and_boundaries() {
    const std::string payload = "streamed blob payload for shared operation context";
    std::istringstream input(payload);
    std::ostringstream output;
    auto ctx = ddm::OperationContext::create();
    const auto err = ddm::write_blob_stream(input, output, payload.size(), 8, false, ctx);
    check(!err, "stream blob under OperationContext");
    check(ctx->usage().input_bytes == payload.size() &&
              ctx->usage().output_bytes == output.str().size() &&
              ctx->usage().live_allocated_bytes == 0,
          "stream blob accounts input, output, and releases live allocations");

    ddm::CancellationToken token;
    token.cancel();
    auto cancelled_ctx = ddm::OperationContext::create({}, token);
    std::istringstream cancel_in(payload);
    std::ostringstream cancel_out;
    check(ddm::write_blob_stream(cancel_in, cancel_out, payload.size(), 8, false, cancelled_ctx)->code ==
              DocumentErrorCode::cancelled,
          "cancelled stream returns cancelled");

    ddm::OperationLimits tight_out;
    tight_out.max_output_bytes = 10;
    std::istringstream out_in(payload);
    std::ostringstream out_out;
    check(ddm::write_blob_stream(out_in, out_out, payload.size(), 8, false,
                                 ddm::OperationContext::create(tight_out))->code ==
              DocumentErrorCode::resource_limit,
          "tight max_output_bytes rejects blob stream");

    ddm::OperationLimits tight_in;
    tight_in.max_input_bytes = 2;
    std::istringstream in_in(payload);
    std::ostringstream in_out;
    check(ddm::write_blob_stream(in_in, in_out, payload.size(), 8, false,
                                 ddm::OperationContext::create(tight_in))->code ==
              DocumentErrorCode::resource_limit,
          "tight max_input_bytes rejects blob stream");

    AllocThrowingInput bad_alloc_buf;
    std::istream bad_alloc_stream(&bad_alloc_buf);
    bad_alloc_stream.exceptions(std::ios::badbit);
    std::ostringstream dummy_out;
    const auto translated = ddm::write_blob_stream(bad_alloc_stream, dummy_out, 8, 8);
    check(translated && translated->code == DocumentErrorCode::resource_limit,
          "translate std::bad_alloc from stream buffer to resource_limit");
}

}  // namespace

int main() {
    raw_round_trip();
    compressed_round_trip();
    extra_codec_round_trips();
    authenticated_round_trips();
    invalid_streams();
    large_blob_framing();
    stream_cursor_contract();
    operation_context_and_boundaries();
}
