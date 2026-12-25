// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/compression.hpp"
#include "ddm/document.hpp"

#include <algorithm>
#include <optional>

namespace ddm::detail {

// Array positions are assigned BlobDDM wire IDs.
inline constexpr std::array blob_codecs{
    CompressionCodec::none, CompressionCodec::zstd, CompressionCodec::lz4, CompressionCodec::deflate,
};

inline std::optional<std::uint8_t> blob_codec_id(CompressionCodec codec) {
    const auto it = std::ranges::find(blob_codecs, codec);
    return it == blob_codecs.end() ? std::nullopt
                                  : std::optional{static_cast<std::uint8_t>(it - blob_codecs.begin())};
}

struct BlobSeal {
    const BlobIdentity& identity;
    const Aes256Key& key;
    std::uint64_t key_id;
};

inline constexpr std::size_t blob_auth_overhead = 28;

inline std::array<std::byte, 61> blob_aad(
    const BlobIdentity& identity, std::uint8_t codec, std::uint64_t key, std::uint64_t count,
    std::uint64_t offset, std::uint64_t stored, std::uint64_t logical) {
    std::array<std::byte, 61> bytes{std::byte{'D'}, std::byte{'D'}, std::byte{'B'}, std::byte{'1'}};
    std::ranges::copy(identity, bytes.begin() + 4);
    bytes[20] = static_cast<std::byte>(codec);
    std::size_t position = 21;
    for (auto value : {key, count, offset, stored, logical}) {
        for (unsigned i = 0; i < 8; ++i) {
            bytes[position++] = static_cast<std::byte>(value & 0xff);
            value >>= 8;
        }
    }
    return bytes;
}

}  // namespace ddm::detail
