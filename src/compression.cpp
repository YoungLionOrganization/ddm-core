// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/compression.hpp"

#include <algorithm>
#include <memory>

#ifdef DDM_WITH_LZ4
#include <lz4frame.h>
#endif

#ifdef DDM_WITH_DEFLATE
#include <zlib.h>
#endif

namespace ddm {

#if defined(DDM_WITH_LZ4) || defined(DDM_WITH_DEFLATE)
namespace {

bool append_output(std::vector<std::byte>& output, std::span<const std::byte> bytes,
                   std::size_t limit) {
    if (bytes.size() > limit - output.size()) {
        return false;
    }
    const auto size = output.size() + bytes.size();
    if (size > output.capacity()) {
        output.reserve(size + std::min(output.capacity(), limit - size));
    }
    output.insert(output.end(), bytes.begin(), bytes.end());
    return true;
}

}  // namespace
#endif

bool lz4_available() noexcept {
#ifdef DDM_WITH_LZ4
    return true;
#else
    return false;
#endif
}

bool deflate_available() noexcept {
#ifdef DDM_WITH_DEFLATE
    return true;
#else
    return false;
#endif
}

TransformResult<std::vector<std::byte>> compress_lz4(
    [[maybe_unused]] std::span<const std::byte> input, [[maybe_unused]] std::size_t max_output_bytes) {
#ifdef DDM_WITH_LZ4
    if (max_output_bytes == 0) {
        return TransformError::resource_limit;
    }
    LZ4F_cctx* raw_context = nullptr;
    if (LZ4F_isError(LZ4F_createCompressionContext(&raw_context, LZ4F_VERSION))) {
        return TransformError::provider_failure;
    }
    const std::unique_ptr<LZ4F_cctx, decltype(&LZ4F_freeCompressionContext)> context(
        raw_context, LZ4F_freeCompressionContext);
    LZ4F_preferences_t preferences{};
    preferences.frameInfo.blockSizeID = LZ4F_max64KB;
    preferences.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
    preferences.frameInfo.contentSize = input.size();
    preferences.autoFlush = 1;

    constexpr std::size_t block_size = 64 * 1024;
    const auto scratch_size = std::max({
        static_cast<std::size_t>(LZ4F_HEADER_SIZE_MAX), LZ4F_compressBound(0, &preferences),
        LZ4F_compressBound(std::min(block_size, input.size()), &preferences)});
    std::vector<std::byte> scratch(scratch_size);
    std::vector<std::byte> output;
    const auto limit = std::min(max_output_bytes, output.max_size());
    auto written = LZ4F_compressBegin(context.get(), scratch.data(), scratch.size(), &preferences);
    if (LZ4F_isError(written)) {
        return TransformError::provider_failure;
    }
    if (!append_output(output, std::span{scratch}.first(written), limit)) {
        return TransformError::resource_limit;
    }
    while (!input.empty()) {
        const auto count = std::min(input.size(), block_size);
        written = LZ4F_compressUpdate(context.get(), scratch.data(), scratch.size(),
                                      input.data(), count, nullptr);
        if (LZ4F_isError(written)) {
            return TransformError::provider_failure;
        }
        if (!append_output(output, std::span{scratch}.first(written), limit)) {
            return TransformError::resource_limit;
        }
        input = input.subspan(count);
    }
    written = LZ4F_compressEnd(context.get(), scratch.data(), scratch.size(), nullptr);
    if (LZ4F_isError(written)) {
        return TransformError::provider_failure;
    }
    if (!append_output(output, std::span{scratch}.first(written), limit)) {
        return TransformError::resource_limit;
    }
    return output;
#else
    return TransformError::provider_unavailable;
#endif
}

TransformResult<std::vector<std::byte>> decompress_lz4(
    [[maybe_unused]] std::span<const std::byte> input, [[maybe_unused]] std::size_t expected_bytes,
    [[maybe_unused]] std::size_t max_output_bytes) {
#ifdef DDM_WITH_LZ4
    std::vector<std::byte> output;
    if (expected_bytes > std::min(max_output_bytes, output.max_size())) {
        return TransformError::resource_limit;
    }
    if (input.size() < LZ4F_HEADER_SIZE_MIN) {
        return TransformError::invalid_input;
    }
    LZ4F_dctx* raw_context = nullptr;
    if (LZ4F_isError(LZ4F_createDecompressionContext(&raw_context, LZ4F_VERSION))) {
        return TransformError::provider_failure;
    }
    const std::unique_ptr<LZ4F_dctx, decltype(&LZ4F_freeDecompressionContext)> context(
        raw_context, LZ4F_freeDecompressionContext);
    LZ4F_frameInfo_t frame{};
    auto header_size = input.size();
    const auto header_result = LZ4F_getFrameInfo(context.get(), &frame, input.data(), &header_size);
    if (LZ4F_isError(header_result) || frame.frameType != LZ4F_frame || frame.dictID != 0 ||
        (frame.contentSize != 0 && frame.contentSize != expected_bytes)) {
        return TransformError::invalid_input;
    }
    input = input.subspan(header_size);
    output.resize(expected_bytes);
    auto remaining = std::span{output};
    std::byte overflow{};
    for (;;) {
        auto consumed = input.size();
        auto produced = remaining.empty() ? 1 : remaining.size();
        const auto result = LZ4F_decompress(context.get(), remaining.empty() ? &overflow : remaining.data(),
                                            &produced, input.data(), &consumed, nullptr);
        if (LZ4F_isError(result) || produced > remaining.size()) {
            return TransformError::invalid_input;
        }
        input = input.subspan(consumed);
        remaining = remaining.subspan(produced);
        if (result == 0) {
            if (!input.empty() || !remaining.empty()) {
                return TransformError::invalid_input;
            }
            return output;
        }
        if (consumed == 0 && produced == 0) {
            return TransformError::invalid_input;
        }
    }
#else
    return TransformError::provider_unavailable;
#endif
}

#ifdef DDM_WITH_DEFLATE
namespace {

constexpr std::size_t zlib_chunk_size = 32 * 1024;

void supply_zlib_input(z_stream& stream, std::span<const std::byte>& input) {
    if (stream.avail_in == 0 && !input.empty()) {
        const auto count = std::min(input.size(), zlib_chunk_size);
        // zlib uses a mutable next_in pointer unless built with ZLIB_CONST.
        stream.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(input.data()));
        stream.avail_in = static_cast<uInt>(count);
        input = input.subspan(count);
    }
}

}  // namespace
#endif

TransformResult<std::vector<std::byte>> compress_deflate(
    [[maybe_unused]] std::span<const std::byte> input, [[maybe_unused]] std::size_t max_output_bytes) {
#ifdef DDM_WITH_DEFLATE
    if (max_output_bytes == 0) {
        return TransformError::resource_limit;
    }
    z_stream stream{};
    if (deflateInit(&stream, Z_DEFAULT_COMPRESSION) != Z_OK) {
        return TransformError::provider_failure;
    }
    const std::unique_ptr<z_stream, decltype(&deflateEnd)> context(&stream, deflateEnd);
    std::array<std::byte, zlib_chunk_size> scratch;
    std::vector<std::byte> output;
    const auto limit = std::min(max_output_bytes, output.max_size());
    for (;;) {
        supply_zlib_input(stream, input);
        stream.next_out = reinterpret_cast<Bytef*>(scratch.data());
        stream.avail_out = static_cast<uInt>(scratch.size());
        const auto result = deflate(&stream, input.empty() ? Z_FINISH : Z_NO_FLUSH);
        if (result != Z_OK && result != Z_STREAM_END) {
            return TransformError::provider_failure;
        }
        if (!append_output(output, std::span{scratch}.first(scratch.size() - stream.avail_out), limit)) {
            return TransformError::resource_limit;
        }
        if (result == Z_STREAM_END) {
            return output;
        }
    }
#else
    return TransformError::provider_unavailable;
#endif
}

TransformResult<std::vector<std::byte>> decompress_deflate(
    [[maybe_unused]] std::span<const std::byte> input, [[maybe_unused]] std::size_t expected_bytes,
    [[maybe_unused]] std::size_t max_output_bytes) {
#ifdef DDM_WITH_DEFLATE
    std::vector<std::byte> output;
    if (expected_bytes > std::min(max_output_bytes, output.max_size())) {
        return TransformError::resource_limit;
    }
    if (input.empty()) {
        return TransformError::invalid_input;
    }
    z_stream stream{};
    if (inflateInit(&stream) != Z_OK) {
        return TransformError::provider_failure;
    }
    const std::unique_ptr<z_stream, decltype(&inflateEnd)> context(&stream, inflateEnd);
    output.resize(expected_bytes);
    auto remaining = std::span{output};
    std::byte overflow{};
    for (;;) {
        supply_zlib_input(stream, input);
        const auto space = remaining.empty() ? 1 : std::min(remaining.size(), zlib_chunk_size);
        stream.next_out = reinterpret_cast<Bytef*>(remaining.empty() ? &overflow : remaining.data());
        stream.avail_out = static_cast<uInt>(space);
        const auto consumed_before = stream.avail_in;
        const auto result = inflate(&stream, Z_NO_FLUSH);
        const auto produced = space - stream.avail_out;
        if (result == Z_MEM_ERROR || result == Z_STREAM_ERROR) {
            return TransformError::provider_failure;
        }
        if ((result != Z_OK && result != Z_STREAM_END) || produced > remaining.size()) {
            return TransformError::invalid_input;
        }
        remaining = remaining.subspan(produced);
        if (result == Z_STREAM_END) {
            if (!input.empty() || stream.avail_in != 0 || !remaining.empty()) {
                return TransformError::invalid_input;
            }
            return output;
        }
        if (consumed_before == stream.avail_in && produced == 0) {
            return TransformError::invalid_input;
        }
    }
#else
    return TransformError::provider_unavailable;
#endif
}

namespace {

using BytesResult = TransformResult<std::vector<std::byte>>;
struct CompressionProvider {
    CompressionCodec codec;
    bool (*available)() noexcept;
    BytesResult (*encode)(std::span<const std::byte>, std::size_t);
    BytesResult (*decode)(std::span<const std::byte>, std::size_t, std::size_t);
};

BytesResult copy_uncompressed(std::span<const std::byte> input, std::size_t limit) {
    auto bytes = std::vector<std::byte>{};
    if (input.size() > limit || input.size() > bytes.max_size()) {
        return TransformError::resource_limit;
    }
    bytes.assign(input.begin(), input.end());
    return bytes;
}

BytesResult read_uncompressed(std::span<const std::byte> input, std::size_t size, std::size_t limit) {
    if (size > limit) {
        return TransformError::resource_limit;
    }
    if (input.size() != size) {
        return TransformError::invalid_input;
    }
    return copy_uncompressed(input, limit);
}

constexpr std::array providers{
    CompressionProvider{CompressionCodec::none, []() noexcept { return true; },
                        copy_uncompressed, read_uncompressed},
    CompressionProvider{CompressionCodec::zstd, zstd_available, compress_zstd, decompress_zstd},
    CompressionProvider{CompressionCodec::lz4, lz4_available, compress_lz4, decompress_lz4},
    CompressionProvider{CompressionCodec::deflate, deflate_available, compress_deflate, decompress_deflate},
};

const CompressionProvider* find_provider(CompressionCodec codec) noexcept {
    const auto found = std::ranges::find(providers, codec, &CompressionProvider::codec);
    return found == providers.end() ? nullptr : &*found;
}

}  // namespace

bool compression_available(CompressionCodec codec) noexcept {
    const auto* provider = find_provider(codec);
    return provider && provider->available();
}

BytesResult compress(CompressionCodec codec, std::span<const std::byte> input, std::size_t limit) {
    const auto* provider = find_provider(codec);
    if (!provider) {
        return TransformError::invalid_input;
    }
    return provider->encode(input, limit);
}

BytesResult decompress(CompressionCodec codec, std::span<const std::byte> input,
                       std::size_t size, std::size_t limit) {
    const auto* provider = find_provider(codec);
    if (!provider) {
        return TransformError::invalid_input;
    }
    return provider->decode(input, size, limit);
}

}  // namespace ddm
