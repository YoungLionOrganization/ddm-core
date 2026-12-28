// SPDX-License-Identifier: LGPL-3.0-only
#pragma once

#include "ddm/document.hpp"

namespace ddm {
struct MergeOptions {
    ReadLimits limits{};
    std::size_t max_references = 1'000'000; // per graph before deduplication
    std::size_t max_output_bytes = 64 * 1024 * 1024;
    std::size_t max_staging_bytes = 64 * 1024 * 1024;
    bool reject_collisions = false;
    SectionRelocationPolicy relocation = SectionRelocationPolicy::plaintext_only;
};

struct MergedSection {
    bool incoming;
    SectionInfo original, result;
};

// Owns the ordered old/new directory and the expected output graph.
struct MergePlan {
    std::uint64_t base_bytes, incoming_bytes, output_bytes;
    std::size_t collisions;
    SectionGraph dependencies;
    OperationContext::AllocationLease allocation;
    std::vector<MergedSection> sections;
};

struct ContainerMerge {
    MergePlan plan;
    OperationContext::AllocationLease allocation;
    std::vector<std::byte> bytes;
};

// Keep all base IDs. Assign free positive IDs in ascending order to
// colliding incoming IDs. Preview performs the same verified rewrite.
// With an encrypted direct section, opt-in requires disjoint directories.
[[nodiscard]] DocumentResult<ContainerMerge> merge_containers(
    std::span<const std::byte> base, std::span<const std::byte> incoming, MergeOptions options = {});

[[nodiscard]] DocumentResult<MergePlan> plan_container_merge(
    std::span<const std::byte> base, std::span<const std::byte> incoming, MergeOptions options = {});

// Regenerate and verify both inputs on every call. Never replace a file.
[[nodiscard]] DocumentResult<MergePlan> publish_container_merge(
    const std::filesystem::path& path, std::span<const std::byte> base,
    std::span<const std::byte> incoming, MergeOptions options = {});

} // namespace ddm
