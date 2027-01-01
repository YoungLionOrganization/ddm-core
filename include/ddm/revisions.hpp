// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/writer.hpp"

namespace ddm {

// These operations bound each input and output by max_file_bytes. Source
// files must remain stable while being read. Publication requires a fresh path.
[[nodiscard]] std::optional<DocumentError> copy_snapshot_file(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::size_t max_file_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Replace a logical range in a stable mode 10 blob and publish a fresh
// snapshot. Preserve unchanged encoded chunks, metadata and widths. Rebuild
// affected fragments and insertion as raw chunks of at most chunk_bytes.
// Mode 13 requires a separate key policy and is rejected.
[[nodiscard]] std::optional<DocumentError> splice_blob_file(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::uint64_t offset, std::uint64_t remove_bytes, std::span<const std::byte> inserted,
    std::size_t chunk_bytes = 64 * 1024, std::uint64_t max_file_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

// Same publication contract, with zero-based chunk coordinates. Use
// first_chunk == entry_count and remove_chunks == 0 to append.
[[nodiscard]] std::optional<DocumentError> splice_blob_chunks_file(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::uint64_t first_chunk, std::uint64_t remove_chunks, std::span<const std::byte> inserted,
    std::size_t chunk_bytes = 64 * 1024, std::uint64_t max_file_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

// Reframe a StandardDDM field document, then validate and publish at a fresh path.
[[nodiscard]] std::optional<DocumentError> reencode_standard_file(
    const std::filesystem::path& source, const std::filesystem::path& target, MetadataWidths widths,
    std::size_t max_file_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Encode a SHA-256-identified DeltaDDM after validating both input documents.
// Equal-size revisions split distant replacements into separate edits.
// Resized revisions use a replacement between their common prefix and
// suffix. Each insertion is bounded by limits.max_value_bytes. Identical
// documents produce no edits. Creation and application require SHA-256.
[[nodiscard]] std::optional<DocumentError> create_delta_file(
    const std::filesystem::path& base, const std::filesystem::path& revised,
    const std::filesystem::path& target,
    std::size_t max_file_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Generate a bounded-memory DeltaDDM file. Compare blocks and retain
// distant edits when they cost less than replacing the entire changed
// interval. Inputs must stay stable. Output requires a fresh path.
[[nodiscard]] std::optional<DocumentError> create_delta_file_streaming(
    const std::filesystem::path& base, const std::filesystem::path& revised,
    const std::filesystem::path& delta, std::size_t max_file_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

// Verify the base and reconstructed target against the persisted delta.
// Stream unchanged ranges through a fixed-size buffer into a staged file.
[[nodiscard]] std::optional<DocumentError> apply_delta_file(
    const std::filesystem::path& base, const std::filesystem::path& delta,
    const std::filesystem::path& target,
    std::size_t max_file_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Apply each SHA-256-linked edit file in order, then publish only the final
// validated document. max_file_bytes bounds each input and intermediate.
[[nodiscard]] std::optional<DocumentError> compact_delta_chain(
    const std::filesystem::path& base, std::span<const std::filesystem::path> deltas,
    const std::filesystem::path& target, std::size_t max_chain_length = 64,
    std::size_t max_file_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

}  // namespace ddm
