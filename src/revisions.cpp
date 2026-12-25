// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/revisions.hpp"

#include "ddm/binary.hpp"
#include "ddm/storage.hpp"
#include "error_boundary.hpp"
#include "revision_buffer.hpp"

#include <algorithm>
#include <fstream>
#include <limits>

namespace ddm {
namespace {

using Bytes = std::vector<std::byte>;
using Code = DocumentErrorCode;

DocumentResult<detail::RevisionBuffer> read_bytes(
    const std::filesystem::path& path, std::size_t max_file_bytes,
    const ReadLimits& limits) {
    const auto& context = limits.context;
    detail::context_checkpoint(context);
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
    if (size > max_file_bytes || size > limits.max_file_bytes || size > bytes.max_size() ||
        size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
        return DocumentError{Code::resource_limit, 0, std::nullopt};
    }
    OperationContext::AllocationLease alloc_lease;
    if (context) {
        if (const auto status = context->charge_input(size); status != OperationStatus::ok) {
            return DocumentError{detail::from_operation_status(status), 0, std::nullopt};
        }
        auto [alloc_status, acquired] = OperationContext::AllocationLease::acquire(context, size);
        if (alloc_status != OperationStatus::ok) {
            return DocumentError{detail::from_operation_status(alloc_status), 0, std::nullopt};
        }
        alloc_lease = std::move(acquired);
    }
    bytes.resize(static_cast<std::size_t>(size));
    if (!input.seekg(0) ||
        (!bytes.empty() && !input.read(reinterpret_cast<char*>(bytes.data()),
                                      static_cast<std::streamsize>(bytes.size())))) {
        return DocumentError{Code::io_error, 0, std::nullopt};
    }
    return detail::RevisionBuffer{std::move(alloc_lease), std::move(bytes)};
}

DocumentResult<detail::RevisionBuffer> read_validated_bytes(const std::filesystem::path& path,
                                           std::size_t max_file_bytes, const ReadLimits& limits) {
    auto bytes = read_bytes(path, max_file_bytes, limits);
    if (const auto* error = std::get_if<DocumentError>(&bytes)) {
        return *error;
    }
    const auto opened = DocumentReader::open_memory(std::get<detail::RevisionBuffer>(bytes).bytes, limits);
    if (const auto* error = std::get_if<DocumentError>(&opened)) {
        return *error;
    }
    if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
        return *error;
    }
    return bytes;
}

DocumentResult<Sha256Digest> document_digest(
    std::span<const std::byte> bytes, const std::shared_ptr<OperationContext>& context) {
    detail::context_checkpoint(context);
    if (context) {
        detail::require_status(context->charge_work(bytes.size()));
    }
    const auto digest = sha256(bytes);
    if (const auto* error = std::get_if<TransformError>(&digest)) {
        return DocumentError{*error == TransformError::provider_unavailable
            ? Code::provider_unavailable : Code::io_error, 0, std::nullopt};
    }
    return std::get<Sha256Digest>(digest);
}

DocumentResult<std::vector<DeltaEdit>> plan_delta(
    std::span<const std::byte> base, std::span<const std::byte> revised,
    std::size_t file_budget, const ReadLimits& limits) {
    detail::context_checkpoint(limits.context);
    const auto prefix_end = std::ranges::mismatch(base, revised).in1;
    const auto prefix = static_cast<std::size_t>(prefix_end - base.begin());
    const auto base_tail = base.subspan(prefix);
    const auto revised_tail = revised.subspan(prefix);
    const auto suffix_end = std::mismatch(
        base_tail.rbegin(), base_tail.rend(), revised_tail.rbegin(), revised_tail.rend()).first;
    const auto suffix = static_cast<std::size_t>(suffix_end - base_tail.rbegin());
    const DeltaEdit replacement{prefix, base_tail.size() - suffix,
                                revised_tail.first(revised_tail.size() - suffix)};
    const auto over_limit = DocumentError{Code::resource_limit, prefix, std::nullopt};
    if (replacement.remove_bytes == 0 && replacement.inserted.empty()) {
        return std::vector<DeltaEdit>{};
    }
    if (limits.max_fields == 0) {
        return over_limit;
    }
    if (limits.context) {
        detail::require_status(limits.context->charge_work(base.size()), prefix);
    }
    if (base.size() != revised.size()) {
        if (replacement.inserted.size() > limits.max_value_bytes) {
            return over_limit;
        }
        return std::vector{replacement};
    }
    // A gap cheaper than another entry is kept in the insertion. Entry
    // widths mirror the existing persistent delta writer's framing.
    const auto overhead = min_uint_width(file_budget) + 2 * min_uint_width(base.size());
    std::vector<DeltaEdit> edits;
    const auto end = base.size() - suffix;
    for (auto cursor = prefix; cursor < end;) {
        detail::context_checkpoint(limits.context, cursor);
        const auto first = cursor;
        auto last = first;
        while (cursor < end && cursor - first < limits.max_value_bytes) {
            if (base[cursor] != revised[cursor]) {
                if (cursor - last > overhead) {
                    break;
                }
                last = cursor + 1;
            }
            ++cursor;
        }
        if (last == first) {
            return over_limit;
        }
        if (edits.size() == limits.max_fields) {
            if (replacement.inserted.size() <= limits.max_value_bytes) {
                return std::vector{replacement};
            }
            return over_limit;
        }
        edits.push_back({first, last - first, revised.subspan(first, last - first)});
        cursor = last;
        while (cursor < end && base[cursor] == revised[cursor]) {
            ++cursor;
        }
    }
    return edits;
}

}  // namespace

std::optional<DocumentError> copy_snapshot_file(const std::filesystem::path& source,
                                                const std::filesystem::path& target,
                                                std::size_t max_file_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        const auto input = read_bytes(source, max_file_bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&input)) {
            return *error;
        }
        return publish_snapshot(target, std::get<detail::RevisionBuffer>(input).bytes, limits);
    });
}

std::optional<DocumentError> reencode_standard_file(
    const std::filesystem::path& source, const std::filesystem::path& target, MetadataWidths widths,
    std::size_t max_file_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        const auto bound = static_cast<std::size_t>(std::min<std::uint64_t>(max_file_bytes, limits.max_file_bytes));
        const auto input = read_bytes(source, bound, limits);
        if (const auto* error = std::get_if<DocumentError>(&input)) {
            return *error;
        }
        const auto output = reencode_standard_fields(std::get<detail::RevisionBuffer>(input).bytes, widths, bound, limits);
        if (const auto* error = std::get_if<DocumentError>(&output)) {
            return *error;
        }
        return publish_snapshot(target, std::get<Bytes>(output), limits);
    });
}

std::optional<DocumentError> create_delta_file(const std::filesystem::path& base,
                                               const std::filesystem::path& revised,
                                               const std::filesystem::path& target,
                                               std::size_t max_file_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        const auto base_file = read_validated_bytes(base, max_file_bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&base_file)) {
            return *error;
        }
        const auto revised_file = read_validated_bytes(revised, max_file_bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&revised_file)) {
            return *error;
        }
        const std::span<const std::byte> base_bytes = std::get<detail::RevisionBuffer>(base_file).bytes;
        const std::span<const std::byte> revised_bytes = std::get<detail::RevisionBuffer>(revised_file).bytes;
        const auto base_digest = document_digest(base_bytes, limits.context);
        if (const auto* error = std::get_if<DocumentError>(&base_digest)) {
            return *error;
        }
        const auto revised_digest = document_digest(revised_bytes, limits.context);
        if (const auto* error = std::get_if<DocumentError>(&revised_digest)) {
            return *error;
        }

        const auto edits = plan_delta(base_bytes, revised_bytes, max_file_bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&edits)) {
            return *error;
        }
        const DeltaInfo info{base_bytes.size(), revised_bytes.size(),
                             std::get<Sha256Digest>(base_digest), std::get<Sha256Digest>(revised_digest)};
        const auto encoded = encode_delta_document(
            info, std::get<std::vector<DeltaEdit>>(edits), max_file_bytes, {}, limits.context);
        if (const auto* error = std::get_if<DocumentError>(&encoded)) {
            return *error;
        }
        return publish_snapshot(target, std::get<Bytes>(encoded), limits);
    });
}

std::optional<DocumentError> compact_delta_chain(
    const std::filesystem::path& base, std::span<const std::filesystem::path> deltas,
    const std::filesystem::path& target, std::size_t max_chain_length,
    std::size_t max_file_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(limits.context);
        if (deltas.size() > max_chain_length) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        auto current = read_bytes(base, max_file_bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&current)) {
            return *error;
        }
        for (const auto& path : deltas) {
            detail::context_checkpoint(limits.context);
            const auto patch = read_bytes(path, max_file_bytes, limits);
            if (const auto* error = std::get_if<DocumentError>(&patch)) {
                return *error;
            }
            const auto opened = DocumentReader::open_memory(std::get<detail::RevisionBuffer>(patch).bytes, limits);
            if (const auto* error = std::get_if<DocumentError>(&opened)) {
                return *error;
            }
            auto next = detail::reconstruct_revision(std::get<detail::RevisionBuffer>(current).bytes,
                                                     std::get<DocumentReader>(opened), max_file_bytes, limits);
            if (const auto* error = std::get_if<DocumentError>(&next)) {
                return *error;
            }
            current = std::move(next);
        }
        return publish_snapshot(target, std::get<detail::RevisionBuffer>(current).bytes, limits);
    });
}

}  // namespace ddm
