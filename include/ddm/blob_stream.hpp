// SPDX-License-Identifier: LGPL-3.0-only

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
    std::size_t chunk_size, bool compress = false,
    std::shared_ptr<OperationContext> context = {});

class StreamSource;
class StreamSink;

// Consume exactly logical_size bytes without checking for EOF. Use the
// same context on both cursors or neither. Discard partial output on error.
// Cursor IO diagnostics use their absolute positions.
[[nodiscard]] std::optional<DocumentError> write_blob_stream(
    StreamSource& input, StreamSink& output, std::uint64_t logical_size,
    std::size_t chunk_size, bool compress = false);

struct BlobStreamReport {
    std::uint64_t logical_bytes;
    std::uint64_t encoded_bytes;
    std::optional<Sha256Digest> logical_sha256;
};

// Same cursor contract. Counts exclude preceding records. Optional SHA-256
// covers the logical bytes before compression and requires OpenSSL. On
// failure only the cursor positions describe confirmed progress.
[[nodiscard]] DocumentResult<BlobStreamReport> write_blob_stream_exact(
    StreamSource& input, StreamSink& output, std::uint64_t logical_size,
    std::size_t chunk_size, CompressionCodec codec = CompressionCodec::none,
    bool hash_logical = false);

// Select any assigned BlobDDM provider, subject to build-time availability.
[[nodiscard]] std::optional<DocumentError> write_blob_stream_with_codec(
    std::istream& input, std::ostream& output, std::uint64_t logical_size,
    std::size_t chunk_size, CompressionCodec codec,
    std::shared_ptr<OperationContext> context = {});

// Write mode 13 using an independent random nonce per chunk. Input must
// contain at least one byte. The caller supplies a unique blob identity
// under the given key. The same stream and partial-output rules apply.
[[nodiscard]] std::optional<DocumentError> write_authenticated_blob_stream(
    std::istream& input, std::ostream& output, std::uint64_t logical_size,
    std::size_t chunk_size, const BlobIdentity& identity, std::uint64_t key_id,
    const Aes256Key& key, CompressionCodec codec = CompressionCodec::none,
    std::uint64_t max_output_bytes = std::numeric_limits<std::uint64_t>::max(),
    std::shared_ptr<OperationContext> context = {});

}  // namespace ddm
