// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "ddm/document.hpp"

namespace ddm {

// Owns a private writable copy of a stable file. Mapped pages are
// copy-on-write. Filesystems without mapping support use a bounded buffer.
class MappedEdit {
public:
    MappedEdit(MappedEdit&&) noexcept = default;
    MappedEdit& operator=(MappedEdit&&) noexcept = default;

    [[nodiscard]] static DocumentResult<MappedEdit> open(
        const std::filesystem::path& source, std::size_t max_bytes = 64 * 1024 * 1024);

    [[nodiscard]] bool is_mapped() const noexcept { return static_cast<bool>(mapping_); }
    // Views expire on resize, move assignment or destruction.
    [[nodiscard]] std::span<std::byte> bytes() noexcept;
    [[nodiscard]] std::span<const std::byte> bytes() const noexcept;
    [[nodiscard]] std::optional<DocumentError> resize(std::size_t size);
    // Validate and publish only at a fresh path. The source is never written.
    [[nodiscard]] std::optional<DocumentError> publish(
        const std::filesystem::path& target, ReadLimits limits = {}) const;

private:
    explicit MappedEdit(std::size_t limit) : limit_(limit) {}

    std::shared_ptr<void> mapping_;
    std::vector<std::byte> buffer_;
    std::size_t mapped_size_ = 0;
    std::size_t limit_;
};

}  // namespace ddm
