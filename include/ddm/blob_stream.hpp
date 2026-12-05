// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "ddm/compression.hpp"
#include "ddm/document.hpp"

#include <iosfwd>

namespace ddm {

// Write a format 1.1 BlobDDM document from exactly logical_size bytes, followed
// by EOF. Both streams are caller-owned and used at their current positions.
// They may be nonseekable. Open file streams in binary mode. The writer does
// not flush or close either stream. It buffers one input chunk and, with
// compression enabled, one independent Zstd frame at a time.
//
// chunk_size must be positive and bounds the number of logical bytes read at
// once. The final chunk may be shorter. Use a chunk size and count compatible
// with the reader's configured limits.
//
// A returned error may leave partial output. Discard it rather than publish
// it. Input errors report logical input offsets, while output, transform and
// size errors report offsets relative to the start of the encoded document.
[[nodiscard]] std::optional<DocumentError> write_blob_stream(
    std::istream& input, std::ostream& output, std::uint64_t logical_size,
    std::size_t chunk_size, bool compress = false);

// Select any assigned BlobDDM provider, subject to build-time availability.
[[nodiscard]] std::optional<DocumentError> write_blob_stream_with_codec(
    std::istream& input, std::ostream& output, std::uint64_t logical_size,
    std::size_t chunk_size, CompressionCodec codec);

}  // namespace ddm
