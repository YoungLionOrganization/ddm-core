// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/writer.hpp"

#include "ddm/binary.hpp"
#include "ddm/transform.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>

namespace ddm {
namespace {

std::size_t width_for(std::uint64_t value) {
    return std::max<std::size_t>(1, (static_cast<std::size_t>(std::bit_width(value)) + 7) / 8);
}

class ProfileOutput {
public:
    explicit ProfileOutput(std::size_t limit) : limit_(std::min(limit, bytes_.max_size())) {}

    [[nodiscard]] std::size_t position() const noexcept { return bytes_.size(); }
    [[nodiscard]] std::size_t remaining() const noexcept { return limit_ - position(); }

    [[noreturn]] void fail(DocumentErrorCode code) const {
        throw DocumentError{code, position(), std::nullopt};
    }

    void append(std::span<const std::byte> data) {
        if (data.size() > remaining()) {
            fail(DocumentErrorCode::resource_limit);
        }
        bytes_.insert(bytes_.end(), data.begin(), data.end());
    }

    void number(std::size_t width, std::uint64_t value) {
        std::array<std::byte, 8> data{};
        BinaryWriter writer(data);
        if (writer.write_uint_le(width, value) != BinaryError::none) {
            fail(DocumentErrorCode::invalid_width);
        }
        append(std::span{data}.first(width));
    }

    void bootstrap(Profile profile, RootKind root, MetadataWidths widths) {
        const std::array prefix{
            std::byte{0x44}, std::byte{0x44}, std::byte{0x4d}, std::byte{0},
            std::byte{1}, std::byte{1}, static_cast<std::byte>(profile), std::byte{0},
        };
        append(prefix);
        number(1, widths.id);
        number(1, widths.type);
        number(1, widths.length);
        number(1, widths.reference);
        number(1, widths.offset);
        number(1, root == RootKind::list ? 1 : 0);
        number(2, 16 + widths.length);
        number(widths.length, 0);
    }

    std::vector<std::byte> finish() {
        ReadLimits limits;
        limits.max_value_bytes = limit_;
        const auto reader = DocumentReader::open_memory(bytes_, limits);
        if (const auto* error = std::get_if<DocumentError>(&reader)) {
            throw *error;
        }
        if (const auto error = std::get<DocumentReader>(reader).validate_all()) {
            throw *error;
        }
        return std::move(bytes_);
    }

private:
    std::vector<std::byte> bytes_;
    std::size_t limit_;
};

}  // namespace

DocumentResult<std::vector<std::byte>> encode_container(std::span<const ContainerSection> sections,
                                                       std::size_t max_output_bytes) {
    try {
        ProfileOutput output(max_output_bytes);
        std::uint64_t max_id = 0;
        for (const auto& section : sections) {
            max_id = std::max(max_id, section.id);
        }
        const auto bound_width = width_for(max_output_bytes);
        const MetadataWidths widths{width_for(max_id), 1, bound_width, 1, bound_width};
        output.bootstrap(Profile::container, RootKind::sections, widths);
        output.number(widths.length, sections.size());
        const auto entry_width = widths.id + 2 + widths.offset + widths.length;
        if (sections.size() > output.remaining() / entry_width) {
            output.fail(DocumentErrorCode::resource_limit);
        }
        auto start = output.position() + sections.size() * entry_width;
        for (const auto& section : sections) {
            if (section.document.empty()) {
                output.fail(DocumentErrorCode::invalid_structure);
            }
            if (section.document.size() > max_output_bytes - start) {
                output.fail(DocumentErrorCode::resource_limit);
            }
            output.number(widths.id, section.id);
            output.number(1, section.profile);
            output.number(1, section.required);
            output.number(widths.offset, start);
            output.number(widths.length, section.document.size());
            start += section.document.size();
        }
        for (const auto& section : sections) {
            output.append(section.document);
        }
        return output.finish();
    } catch (const DocumentError& error) {
        return error;
    }
}

DocumentResult<std::vector<std::byte>> encode_blob(std::span<const BlobChunkInput> chunks,
                                                  std::size_t max_output_bytes) {
    try {
        ProfileOutput output(max_output_bytes);
        const auto length = width_for(max_output_bytes);
        output.bootstrap(Profile::blob, RootKind::list, MetadataWidths{1, 1, length, 1, 1});
        output.number(1, 10);
        output.number(length, chunks.size());
        for (const auto& chunk : chunks) {
            if (chunk.bytes.empty()) {
                output.fail(DocumentErrorCode::invalid_structure);
            }
            if (chunk.bytes.size() > max_output_bytes) {
                output.fail(DocumentErrorCode::resource_limit);
            }
            std::vector<std::byte> compressed;
            auto stored = chunk.bytes;
            if (chunk.compress) {
                auto transformed = compress_zstd(chunk.bytes, output.remaining());
                if (const auto* error = std::get_if<TransformError>(&transformed)) {
                    output.fail(*error == TransformError::provider_unavailable
                                    ? DocumentErrorCode::provider_unavailable
                                    : DocumentErrorCode::resource_limit);
                }
                compressed = std::get<std::vector<std::byte>>(std::move(transformed));
                stored = compressed;
            }
            output.number(1, chunk.compress);
            output.number(length, stored.size());
            output.number(length, chunk.bytes.size());
            output.number(4, crc32c(stored));
            output.append(stored);
        }
        return output.finish();
    } catch (const DocumentError& error) {
        return error;
    }
}

}  // namespace ddm
