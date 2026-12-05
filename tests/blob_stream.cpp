// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/blob_stream.hpp"

#include "ddm/binary.hpp"
#include "ddm/writer.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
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

int main() {
    raw_round_trip();
    compressed_round_trip();
    extra_codec_round_trips();
    invalid_streams();
    large_blob_framing();
}
