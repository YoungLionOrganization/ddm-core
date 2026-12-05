// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/blob_stream.hpp"
#include "blob_codec.hpp"

#include "ddm/binary.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <istream>
#include <limits>
#include <new>
#include <ostream>

namespace ddm {
namespace {

using Code = DocumentErrorCode;

constexpr auto max_offset = std::numeric_limits<std::uint64_t>::max();
constexpr auto max_stream_chunk = static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max());

[[noreturn]] void fail(Code code, std::uint64_t offset) {
    throw DocumentError{code, offset, std::nullopt};
}

void append(std::ostream& output, std::uint64_t& offset, std::span<const std::byte> bytes) {
    if (bytes.size() > max_offset - offset || bytes.size() > max_stream_chunk) {
        fail(Code::resource_limit, offset);
    }
    try {
        output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    } catch (...) {
        fail(Code::io_error, offset);
    }
    if (!output) {
        fail(Code::io_error, offset);
    }
    offset += bytes.size();
}

void read_chunk(std::istream& input, std::uint64_t offset, std::span<std::byte> bytes) {
    try {
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    } catch (...) {
        // EOF can throw when the caller enables stream exceptions.
        if (input.bad() || !input.eof()) {
            fail(Code::io_error, offset);
        }
    }
    if (!input) {
        const auto code = input.eof() && !input.bad() ? Code::truncated_input : Code::io_error;
        fail(code, offset + static_cast<std::uint64_t>(input.gcount()));
    }
}

void require_eof(std::istream& input, std::uint64_t offset) {
    auto next = std::istream::traits_type::eof();
    try {
        next = input.peek();
    } catch (...) {
        if (input.bad() || !input.eof()) {
            fail(Code::io_error, offset);
        }
    }
    if (next != std::istream::traits_type::eof()) {
        fail(Code::invalid_structure, offset);
    }
    if (input.bad() || !input.eof()) {
        fail(Code::io_error, offset);
    }
}

void write_number(BinaryWriter& writer, std::size_t width, std::uint64_t value, std::uint64_t offset) {
    if (writer.write_uint_le(width, value) != BinaryError::none) {
        fail(Code::invalid_width, offset);
    }
}

}  // namespace

std::optional<DocumentError> write_blob_stream_with_codec(
    std::istream& input, std::ostream& output, std::uint64_t logical_size,
    std::size_t chunk_size, CompressionCodec codec) {
    std::uint64_t output_offset = 0;
    try {
        if (chunk_size == 0) {
            fail(Code::invalid_structure, 0);
        }
        if (!input || !output) {
            fail(Code::io_error, 0);
        }
        const auto wire_id = detail::blob_codec_id(codec);
        if (!wire_id) {
            fail(Code::unsupported_feature, 0);
        }
        const bool compressed = codec != CompressionCodec::none;
        if (logical_size != 0 && !compression_available(codec)) {
            fail(Code::provider_unavailable, 0);
        }

        const auto max_chunk = std::min<std::uint64_t>(chunk_size, logical_size);
        const auto chunk_count = logical_size / chunk_size + (logical_size % chunk_size != 0);
        const auto length_bits = static_cast<std::size_t>(std::bit_width(std::max(max_chunk, chunk_count)));
        // A compressed frame may be larger than its logical chunk.
        const auto length_width = compressed && chunk_count != 0 ? std::size_t{8}
            : std::max<std::size_t>(1, (length_bits + 7) / 8);
        const auto prefix_size = 17 + 2 * length_width;
        const auto chunk_header_size = 5 + 2 * length_width;
        const auto minimum_payload = compressed ? chunk_count : logical_size;
        if (minimum_payload > max_offset - prefix_size ||
            chunk_count > (max_offset - prefix_size - minimum_payload) / chunk_header_size) {
            fail(Code::resource_limit, 0);
        }

        std::vector<std::byte> chunk;
        if (max_chunk > max_stream_chunk || max_chunk > chunk.max_size()) {
            fail(Code::resource_limit, 0);
        }
        chunk.resize(static_cast<std::size_t>(max_chunk));
        if (chunk.empty()) {
            require_eof(input, 0);
        }

        std::array<std::byte, 33> prefix{
            std::byte{'D'}, std::byte{'D'}, std::byte{'M'}, std::byte{0},
            std::byte{1}, std::byte{1}, static_cast<std::byte>(Profile::blob), std::byte{0},
            std::byte{1}, std::byte{1}, static_cast<std::byte>(length_width),
            std::byte{1}, std::byte{1}, std::byte{1},
        };
        BinaryWriter prefix_writer(std::span{prefix}.subspan(14));
        write_number(prefix_writer, 2, 16 + length_width, 0);
        write_number(prefix_writer, length_width, 0, 0);
        write_number(prefix_writer, 1, 10, 0);
        write_number(prefix_writer, length_width, chunk_count, 0);
        append(output, output_offset, std::span{prefix}.first(prefix_size));

        for (std::uint64_t logical_offset = 0; logical_offset < logical_size;) {
            const auto size = std::min(max_chunk, logical_size - logical_offset);
            const auto bytes = std::span{chunk}.first(static_cast<std::size_t>(size));
            read_chunk(input, logical_offset, bytes);
            logical_offset += size;
            if (logical_offset == logical_size) {
                require_eof(input, logical_offset);
            }

            if (max_offset - output_offset < chunk_header_size) {
                fail(Code::resource_limit, output_offset);
            }
            const auto remaining = max_offset - output_offset - chunk_header_size;
            std::vector<std::byte> frame;
            std::span<const std::byte> stored = bytes;
            if (compressed) {
                const auto budget = std::min<std::uintmax_t>({remaining, max_stream_chunk, frame.max_size()});
                auto transformed = compress(codec, bytes, static_cast<std::size_t>(budget));
                if (const auto* error = std::get_if<TransformError>(&transformed)) {
                    fail(*error == TransformError::provider_unavailable ? Code::provider_unavailable
                        : *error == TransformError::resource_limit ? Code::resource_limit : Code::integrity_failure,
                        output_offset);
                }
                frame = std::get<std::vector<std::byte>>(std::move(transformed));
                stored = frame;
            }

            std::array<std::byte, 21> header{};
            BinaryWriter writer(header);
            write_number(writer, 1, *wire_id, output_offset);
            write_number(writer, length_width, stored.size(), output_offset);
            write_number(writer, length_width, size, output_offset);
            write_number(writer, 4, crc32c(stored), output_offset);
            append(output, output_offset, std::span{header}.first(chunk_header_size));
            append(output, output_offset, stored);
        }
        return std::nullopt;
    } catch (const DocumentError& error) {
        return error;
    } catch (const std::bad_alloc&) {
        return DocumentError{Code::resource_limit, output_offset, std::nullopt};
    }
}

std::optional<DocumentError> write_blob_stream(std::istream& input, std::ostream& output,
                                              std::uint64_t logical_size, std::size_t chunk_size,
                                              bool compress) {
    return write_blob_stream_with_codec(input, output, logical_size, chunk_size,
                                        compress ? CompressionCodec::zstd : CompressionCodec::none);
}

}  // namespace ddm
