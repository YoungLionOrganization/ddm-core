// SPDX-License-Identifier: LGPL-3.0-only
#pragma once

#include "ddm/writer.hpp"
#include <algorithm>

namespace ddm::detail {
struct SectionRename {
    std::uint64_t before, after;
};

// Only collisions appear, sorted by original incoming ID.
using Renames = std::span<const SectionRename>;
inline std::uint64_t renamed(Renames changes, std::uint64_t id) {
    const auto it = std::ranges::lower_bound(changes, id, {}, &SectionRename::before);
    return it != changes.end() && it->before == id ? it->after : id;
}

DocumentResult<std::vector<std::byte>> remap_field_child(
    const DocumentReader& child, std::span<const std::byte> source, Renames changes,
    std::size_t reference_width, std::size_t limit, const ReadLimits& limits);
} // namespace ddm::detail
