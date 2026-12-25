// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/document.hpp"

namespace ddm {

// An append-only store in a caller-controlled directory. File names are the
// lowercase SHA-256 digest followed by .ddm-block. Existing blocks are
// verified and reused. Callers keep the directory stable during operations.
[[nodiscard]] DocumentResult<Sha256Digest> store_block(
    const std::filesystem::path& directory, std::span<const std::byte> bytes,
    std::size_t max_block_bytes = 4 * 1024 * 1024);

[[nodiscard]] DocumentResult<std::vector<std::byte>> load_block(
    const std::filesystem::path& directory, const Sha256Digest& digest,
    std::size_t max_block_bytes = 4 * 1024 * 1024);

struct BlockSnapshot {
    std::uint64_t logical_bytes;
    std::size_t block_bytes;
    std::vector<Sha256Digest> blocks;
    Sha256Digest merkle;
};

// Auxiliary format version 1. These operations check framing and limits;
// restore_block_snapshot verifies the Merkle root and referenced content.
[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_block_manifest(
    const BlockSnapshot& snapshot, std::size_t max_blocks = 100'000);
[[nodiscard]] DocumentResult<BlockSnapshot> decode_block_manifest(
    std::span<const std::byte> bytes, std::size_t max_blocks = 100'000);

// Validate a complete DDM document and reuse any identical blocks already
// present. The returned manifest is a library value.
[[nodiscard]] DocumentResult<BlockSnapshot> store_block_snapshot(
    const std::filesystem::path& directory, std::span<const std::byte> document,
    std::size_t block_bytes = 4 * 1024 * 1024, ReadLimits limits = {});

// Validate a stable source file and hash it one block at a time. The ordered
// digest list is retained in memory; the full document is never buffered.
[[nodiscard]] DocumentResult<BlockSnapshot> store_block_snapshot_file(
    const std::filesystem::path& directory, const std::filesystem::path& source,
    std::size_t block_bytes = 4 * 1024 * 1024, ReadLimits limits = {});

// Check the root and write verified blocks to a staged file one at a time.
// Validate the staged document before publishing it at a fresh path.
[[nodiscard]] std::optional<DocumentError> restore_block_snapshot(
    const std::filesystem::path& directory, const BlockSnapshot& snapshot,
    const std::filesystem::path& target, std::size_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

}  // namespace ddm
