// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/compression.hpp"

#include <cstdlib>

namespace {

using Bytes = std::vector<std::byte>;
using Result = ddm::TransformResult<Bytes>;
using Error = ddm::TransformError;
using Compress = Result (*)(std::span<const std::byte>, std::size_t);
using Decompress = Result (*)(std::span<const std::byte>, std::size_t, std::size_t);

template<std::size_t N>
auto wire_bytes(const char (&bytes)[N]) {
    return std::as_bytes(std::span{bytes, N - 1});
}

bool check_codec(bool available, Compress compress, Decompress decompress,
                 std::span<const std::byte> fixture) {
    const auto text = wire_bytes("123456789");
    if (!available) {
        return compress(text, 1024) == Result{Error::provider_unavailable} &&
               decompress(fixture, text.size(), 1024) == Result{Error::provider_unavailable};
    }
    if (decompress(fixture, text.size(), text.size()) != Result{Bytes(text.begin(), text.end())} ||
        decompress(fixture, text.size(), text.size() - 1) != Result{Error::resource_limit} ||
        decompress(fixture, text.size() - 1, 1024) != Result{Error::invalid_input} ||
        decompress(fixture, text.size() + 1, 1024) != Result{Error::invalid_input} ||
        compress(text, 0) != Result{Error::resource_limit}) {
        return false;
    }
    for (std::size_t size = 0; size < fixture.size(); ++size) {
        if (decompress(fixture.first(size), text.size(), 1024) != Result{Error::invalid_input}) {
            return false;
        }
    }
    Bytes concatenated(fixture.begin(), fixture.end());
    concatenated.insert(concatenated.end(), fixture.begin(), fixture.end());
    if (decompress(concatenated, text.size(), 1024) != Result{Error::invalid_input}) {
        return false;
    }

    const auto empty = std::get<Bytes>(compress({}, 1024));
    if (decompress(empty, 0, 0) != Result{Bytes{}} || compress({}, empty.size()) != Result{empty}) {
        return false;
    }

    Bytes large(150000);
    std::uint32_t seed = 1;
    for (auto& byte : large) {
        seed = seed * 1664525u + 1013904223u;
        byte = static_cast<std::byte>(seed >> 24);
    }
    auto frame = std::get<Bytes>(compress(large, large.size() * 2));
    if (compress(large, frame.size()) != Result{frame} ||
        compress(large, frame.size() - 1) != Result{Error::resource_limit} ||
        decompress(frame, large.size(), large.size()) != Result{large}) {
        return false;
    }
    frame.push_back(std::byte{0});
    if (decompress(frame, large.size(), large.size()) != Result{Error::invalid_input}) {
        return false;
    }
    frame.pop_back();
    frame.back() ^= std::byte{1};
    return decompress(frame, large.size(), large.size()) == Result{Error::invalid_input};
}

}  // namespace

int main() {
    using ddm::CompressionCodec;
    const auto input = wire_bytes("plain");
    const auto none = ddm::compress(CompressionCodec::none, input, input.size());
    const auto unknown = static_cast<CompressionCodec>(999);
    if (none != Result{Bytes(input.begin(), input.end())} ||
        ddm::decompress(CompressionCodec::none, input, input.size(), input.size()) != none ||
        ddm::decompress(CompressionCodec::none, input, input.size() - 1, input.size()) !=
            Result{Error::invalid_input} ||
        ddm::compress(CompressionCodec::none, input, input.size() - 1) != Result{Error::resource_limit} ||
        ddm::compression_available(unknown) ||
        ddm::compress(unknown, input, input.size()) != Result{Error::invalid_input}) {
        return EXIT_FAILURE;
    }
    for (const auto codec : {CompressionCodec::zstd, CompressionCodec::lz4, CompressionCodec::deflate}) {
        const auto encoded = ddm::compress(codec, input, 1024);
        if (!ddm::compression_available(codec)) {
            if (encoded != Result{Error::provider_unavailable}) {
                return EXIT_FAILURE;
            }
        } else if (ddm::decompress(codec, std::get<Bytes>(encoded), input.size(), input.size()) != none) {
            return EXIT_FAILURE;
        }
    }

    const auto lz4 = wire_bytes("\x04\x22\x4d\x18\x60\x40\x82\x09\x00\x00\x80"
                                "123456789\x00\x00\x00\x00");
    const auto zlib = wire_bytes("\x78\x9c\x33\x34\x32\x36\x31\x35\x33\xb7\xb0\x04\x00\x09\x1e\x01\xde");
    if (!check_codec(ddm::lz4_available(), ddm::compress_lz4, ddm::decompress_lz4, lz4) ||
        !check_codec(ddm::deflate_available(), ddm::compress_deflate, ddm::decompress_deflate, zlib)) {
        return EXIT_FAILURE;
    }
    const auto skippable = wire_bytes("\x50\x2a\x4d\x18\x00\x00\x00\x00");
    const auto raw_deflate = wire_bytes("\x33\x34\x32\x36\x31\x35\x33\xb7\xb0\x04\x00");
    if ((ddm::lz4_available() && ddm::decompress_lz4(skippable, 0, 0) != Result{Error::invalid_input}) ||
        (ddm::deflate_available() && ddm::decompress_deflate(raw_deflate, 9, 1024) != Result{Error::invalid_input})) {
        return EXIT_FAILURE;
    }
}
