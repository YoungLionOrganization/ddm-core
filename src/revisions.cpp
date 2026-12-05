// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/revisions.hpp"

#include "ddm/storage.hpp"

#include <algorithm>
#include <fstream>
#include <limits>

namespace ddm {
namespace {

using Bytes = std::vector<std::byte>;
using Code = DocumentErrorCode;

DocumentResult<Bytes> read_bytes(const std::filesystem::path& path, std::size_t max_file_bytes) {
    std::error_code status_error;
    if (!std::filesystem::is_regular_file(path, status_error)) {
        return DocumentError{Code::io_error, 0, std::nullopt};
    }
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto end = input.tellg();
    if (end < 0) {
        return DocumentError{Code::io_error, 0, std::nullopt};
    }
    const auto size = static_cast<std::uintmax_t>(end);
    Bytes bytes;
    if (size > max_file_bytes || size > bytes.max_size() ||
        size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
        return DocumentError{Code::resource_limit, 0, std::nullopt};
    }
    bytes.resize(static_cast<std::size_t>(size));
    if (!input.seekg(0) ||
        (!bytes.empty() && !input.read(reinterpret_cast<char*>(bytes.data()),
                                      static_cast<std::streamsize>(bytes.size())))) {
        return DocumentError{Code::io_error, 0, std::nullopt};
    }
    return bytes;
}

DocumentResult<Bytes> read_validated_bytes(const std::filesystem::path& path,
                                           std::size_t max_file_bytes, const ReadLimits& limits) {
    auto bytes = read_bytes(path, max_file_bytes);
    if (const auto* error = std::get_if<DocumentError>(&bytes)) {
        return *error;
    }
    const auto opened = DocumentReader::open_memory(std::get<Bytes>(bytes), limits);
    if (const auto* error = std::get_if<DocumentError>(&opened)) {
        return *error;
    }
    if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
        return *error;
    }
    return bytes;
}

DocumentResult<Sha256Digest> document_digest(std::span<const std::byte> bytes) {
    const auto digest = sha256(bytes);
    if (const auto* error = std::get_if<TransformError>(&digest)) {
        return DocumentError{*error == TransformError::provider_unavailable
            ? Code::provider_unavailable : Code::io_error, 0, std::nullopt};
    }
    return std::get<Sha256Digest>(digest);
}

}  // namespace

std::optional<DocumentError> copy_snapshot_file(const std::filesystem::path& source,
                                                const std::filesystem::path& target,
                                                std::size_t max_file_bytes, ReadLimits limits) {
    const auto input = read_bytes(source, max_file_bytes);
    if (const auto* error = std::get_if<DocumentError>(&input)) {
        return *error;
    }
    return publish_snapshot(target, std::get<Bytes>(input), limits);
}

std::optional<DocumentError> create_delta_file(const std::filesystem::path& base,
                                               const std::filesystem::path& revised,
                                               const std::filesystem::path& target,
                                               std::size_t max_file_bytes, ReadLimits limits) {
    const auto base_file = read_validated_bytes(base, max_file_bytes, limits);
    if (const auto* error = std::get_if<DocumentError>(&base_file)) {
        return *error;
    }
    const auto revised_file = read_validated_bytes(revised, max_file_bytes, limits);
    if (const auto* error = std::get_if<DocumentError>(&revised_file)) {
        return *error;
    }
    const std::span<const std::byte> base_bytes = std::get<Bytes>(base_file);
    const std::span<const std::byte> revised_bytes = std::get<Bytes>(revised_file);
    const auto base_digest = document_digest(base_bytes);
    if (const auto* error = std::get_if<DocumentError>(&base_digest)) {
        return *error;
    }
    const auto revised_digest = document_digest(revised_bytes);
    if (const auto* error = std::get_if<DocumentError>(&revised_digest)) {
        return *error;
    }

    const auto prefix_end = std::ranges::mismatch(base_bytes, revised_bytes).in1;
    const auto prefix_size = static_cast<std::size_t>(prefix_end - base_bytes.begin());
    const auto base_tail = base_bytes.subspan(prefix_size);
    const auto revised_tail = revised_bytes.subspan(prefix_size);
    const auto suffix_end = std::mismatch(
        base_tail.rbegin(), base_tail.rend(), revised_tail.rbegin(), revised_tail.rend()).first;
    const auto suffix_size = static_cast<std::size_t>(suffix_end - base_tail.rbegin());
    const DeltaEdit edit{prefix_size, base_tail.size() - suffix_size,
                         revised_tail.first(revised_tail.size() - suffix_size)};
    const auto edits = edit.remove_bytes == 0 && edit.inserted.empty()
        ? std::span<const DeltaEdit>{} : std::span<const DeltaEdit>{&edit, 1};
    if (edits.size() > limits.max_fields || edit.inserted.size() > limits.max_value_bytes) {
        return DocumentError{Code::resource_limit, edit.offset, std::nullopt};
    }

    const DeltaInfo info{base_bytes.size(), revised_bytes.size(),
                         std::get<Sha256Digest>(base_digest), std::get<Sha256Digest>(revised_digest)};
    const auto encoded = encode_delta_document(info, edits, max_file_bytes);
    if (const auto* error = std::get_if<DocumentError>(&encoded)) {
        return *error;
    }
    return publish_snapshot(target, std::get<Bytes>(encoded), limits);
}

std::optional<DocumentError> apply_delta_file(const std::filesystem::path& base,
                                              const std::filesystem::path& delta,
                                              const std::filesystem::path& target,
                                              std::size_t max_file_bytes, ReadLimits limits) {
    const auto base_file = read_bytes(base, max_file_bytes);
    if (const auto* error = std::get_if<DocumentError>(&base_file)) {
        return *error;
    }
    const auto delta_file = read_bytes(delta, max_file_bytes);
    if (const auto* error = std::get_if<DocumentError>(&delta_file)) {
        return *error;
    }
    const auto opened = DocumentReader::open_memory(std::get<Bytes>(delta_file), limits);
    if (const auto* error = std::get_if<DocumentError>(&opened)) {
        return *error;
    }
    return apply_delta_document(std::get<Bytes>(base_file), std::get<DocumentReader>(opened),
                                target, max_file_bytes, limits);
}

std::optional<DocumentError> compact_delta_chain(
    const std::filesystem::path& base, std::span<const std::filesystem::path> deltas,
    const std::filesystem::path& target, std::size_t max_chain_length,
    std::size_t max_file_bytes, ReadLimits limits) {
    if (deltas.size() > max_chain_length) {
        return DocumentError{Code::resource_limit, 0, std::nullopt};
    }
    auto current = read_bytes(base, max_file_bytes);
    if (const auto* error = std::get_if<DocumentError>(&current)) {
        return *error;
    }
    for (const auto& path : deltas) {
        const auto patch = read_bytes(path, max_file_bytes);
        if (const auto* error = std::get_if<DocumentError>(&patch)) {
            return *error;
        }
        const auto opened = DocumentReader::open_memory(std::get<Bytes>(patch), limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        auto next = reconstruct_delta_document(std::get<Bytes>(current), std::get<DocumentReader>(opened),
                                               max_file_bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&next)) {
            return *error;
        }
        current = std::move(next);
    }
    return publish_snapshot(target, std::get<Bytes>(current), limits);
}

}  // namespace ddm
