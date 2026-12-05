// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "ddm/compression.hpp"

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

}  // namespace ddm::detail
