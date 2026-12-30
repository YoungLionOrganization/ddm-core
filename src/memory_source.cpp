// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/storage.hpp"

#include <cstring>

namespace ddm {

DocumentResult<MemorySource> MemorySource::from_shared(
    std::shared_ptr<const std::vector<std::byte>> bytes, std::uint64_t origin) noexcept {
    if (!bytes || bytes.use_count() == 0) {
        return DocumentError{DocumentErrorCode::invalid_structure, origin, {}};
    }
    const std::span<const std::byte> data{*bytes};
    return from_view(ByteView(std::move(bytes), data), origin);
}

DocumentResult<MemorySource> MemorySource::from_view(ByteView view, std::uint64_t origin) noexcept {
    if (view.size() > std::numeric_limits<std::uint64_t>::max() - origin) {
        return DocumentError{DocumentErrorCode::invalid_structure, origin, {}};
    }
    return MemorySource(std::move(view), origin);
}

DocumentResult<ByteView> MemorySource::view_at(std::uint64_t offset, std::uint64_t length) const noexcept {
    if (offset > size() || length > size() - offset) {
        return DocumentError{DocumentErrorCode::truncated_input, origin_ + size(), {}};
    }
    return *view_.subview(static_cast<std::size_t>(offset), static_cast<std::size_t>(length));
}

DocumentResult<MemorySource> MemorySource::section(std::uint64_t offset, std::uint64_t length) const noexcept {
    auto slice = view_at(offset, length);
    if (auto* error = std::get_if<DocumentError>(&slice)) return std::move(*error);
    return MemorySource(std::get<ByteView>(std::move(slice)), origin_ + offset);
}

std::optional<DocumentError> MemorySource::read_at(
    std::uint64_t offset, std::span<std::byte> destination) const noexcept {
    auto slice = view_at(offset, destination.size());
    if (auto* error = std::get_if<DocumentError>(&slice)) return std::move(*error);
    if (!destination.empty()) {
        std::memcpy(destination.data(), std::get<ByteView>(slice).bytes().data(), destination.size());
    }
    return std::nullopt;
}

}  // namespace ddm
