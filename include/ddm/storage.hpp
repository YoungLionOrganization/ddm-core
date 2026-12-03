// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "ddm/document.hpp"

namespace ddm {

// Validate and atomically replace target using a temporary file in its
// directory. A failed operation leaves an existing target intact.
// Callers must control the directory and serialize concurrent updates.
[[nodiscard]] std::optional<DocumentError> publish_document(
    const std::filesystem::path& target, std::span<const std::byte> bytes,
    ReadLimits limits = {});

// Preserve the existing profile, payloads and section-relative offsets.
// Validate both the source and the staged 1.1 destination.
[[nodiscard]] std::optional<DocumentError> upgrade_document_file(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::size_t max_file_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

}  // namespace ddm
