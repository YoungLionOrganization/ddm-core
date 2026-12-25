// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/transform.hpp"

namespace ddm {

enum class CompressionCodec { none, zstd, lz4, deflate };

// These identifiers select library providers. Wire formats define their own
// accepted codec IDs and framing.
[[nodiscard]] bool compression_available(CompressionCodec codec) noexcept;
[[nodiscard]] TransformResult<std::vector<std::byte>> compress(
    CompressionCodec codec, std::span<const std::byte> input, std::size_t max_output_bytes);
[[nodiscard]] TransformResult<std::vector<std::byte>> decompress(
    CompressionCodec codec, std::span<const std::byte> input,
    std::size_t expected_bytes, std::size_t max_output_bytes);


[[nodiscard]] bool lz4_available() noexcept;
[[nodiscard]] bool deflate_available() noexcept;

// Each call encodes or decodes one LZ4 frame without an external dictionary.
[[nodiscard]] TransformResult<std::vector<std::byte>> compress_lz4(
    std::span<const std::byte> input, std::size_t max_output_bytes);

[[nodiscard]] TransformResult<std::vector<std::byte>> decompress_lz4(
    std::span<const std::byte> input, std::size_t expected_bytes, std::size_t max_output_bytes);

// DEFLATE uses a zlib wrapper (RFC 1950) without a preset dictionary.
[[nodiscard]] TransformResult<std::vector<std::byte>> compress_deflate(
    std::span<const std::byte> input, std::size_t max_output_bytes);

[[nodiscard]] TransformResult<std::vector<std::byte>> decompress_deflate(
    std::span<const std::byte> input, std::size_t expected_bytes, std::size_t max_output_bytes);

}  // namespace ddm
