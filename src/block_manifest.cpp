// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/blocks.hpp"
#include "ddm/binary.hpp"
#include "error_boundary.hpp"

#include <algorithm>
#include <array>
#include <limits>

namespace ddm {
namespace {

using B = std::byte;
using Code = DocumentErrorCode;
using Bytes = std::vector<B>;

constexpr std::array signature{B{'D'}, B{'D'}, B{'M'}, B{'B'}};
constexpr std::array version{B{1}, B{0}, B{0}, B{0}};
constexpr std::size_t header_bytes = 64;
constexpr std::size_t digest_bytes = Sha256Digest{}.size();

DocumentError error(Code code, std::uint64_t offset) {
    return {code, offset, std::nullopt};
}

bool valid_extent(std::uint64_t block_bytes, std::uint64_t logical_bytes, std::uint64_t count) {
    return block_bytes != 0 && logical_bytes != 0 &&
           count == logical_bytes / block_bytes + (logical_bytes % block_bytes != 0);
}

}  // namespace

DocumentResult<Bytes> encode_block_manifest(const BlockSnapshot& snapshot, std::size_t max_blocks) {
    return detail::translate_document_result([&]() -> DocumentResult<Bytes> {
        const auto count = snapshot.blocks.size();
        if (!valid_extent(snapshot.block_bytes, snapshot.logical_bytes, count)) {
            return error(Code::invalid_structure, 8);
        }
        Bytes output;
        if (count > max_blocks || count > (output.max_size() - header_bytes) / digest_bytes) {
            return error(Code::resource_limit, 24);
        }
        output.resize(header_bytes + count * digest_bytes);
        BinaryWriter writer(output);
        if (writer.write_bytes(signature) != BinaryError::none ||
            writer.write_bytes(version) != BinaryError::none ||
            writer.write_uint_le(8, snapshot.block_bytes) != BinaryError::none ||
            writer.write_uint_le(8, snapshot.logical_bytes) != BinaryError::none ||
            writer.write_uint_le(8, count) != BinaryError::none ||
            writer.write_bytes(snapshot.merkle) != BinaryError::none) {
            return error(Code::invalid_structure, writer.position());
        }
        for (const auto& digest : snapshot.blocks) {
            if (writer.write_bytes(digest) != BinaryError::none) {
                return error(Code::invalid_structure, writer.position());
            }
        }
        return output;
    });
}

DocumentResult<BlockSnapshot> decode_block_manifest(std::span<const B> input, std::size_t max_blocks) {
    return detail::translate_document_result([&]() -> DocumentResult<BlockSnapshot> {
        if (input.size() < header_bytes) {
            return error(Code::truncated_input, input.size());
        }
        if (!std::ranges::equal(input.first(signature.size()), signature)) {
            return error(Code::invalid_magic, 0);
        }
        if (!std::ranges::equal(input.subspan(signature.size(), version.size()), version)) {
            return error(Code::unsupported_feature, signature.size());
        }
        BinaryReader reader(input.subspan(signature.size() + version.size()));
        std::uint64_t block_bytes = 0;
        std::uint64_t logical_bytes = 0;
        std::uint64_t count = 0;
        if (reader.read_uint_le(8, block_bytes) != BinaryError::none ||
            reader.read_uint_le(8, logical_bytes) != BinaryError::none ||
            reader.read_uint_le(8, count) != BinaryError::none) {
            return error(Code::truncated_input, 8 + reader.position());
        }
        if (!valid_extent(block_bytes, logical_bytes, count)) {
            return error(Code::invalid_structure, 8);
        }
        if (block_bytes > std::numeric_limits<std::size_t>::max() || count > max_blocks) {
            return error(Code::resource_limit, 8);
        }
        if (count > (input.size() - header_bytes) / digest_bytes) {
            return error(Code::truncated_input, input.size());
        }
        const auto entries = static_cast<std::size_t>(count);
        if (entries * digest_bytes != input.size() - header_bytes) {
            return error(Code::invalid_structure, header_bytes + entries * digest_bytes);
        }
        BlockSnapshot snapshot{logical_bytes, static_cast<std::size_t>(block_bytes), {}, {}};
        if (entries > snapshot.blocks.max_size()) {
            return error(Code::resource_limit, 24);
        }
        std::ranges::copy(input.subspan(32, digest_bytes), snapshot.merkle.begin());
        snapshot.blocks.resize(entries);
        auto hashes = input.subspan(header_bytes);
        for (auto& digest : snapshot.blocks) {
            std::ranges::copy(hashes.first(digest_bytes), digest.begin());
            hashes = hashes.subspan(digest_bytes);
        }
        return snapshot;
    });
}

}  // namespace ddm
