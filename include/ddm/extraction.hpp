// SPDX-License-Identifier: LGPL-3.0-only
#pragma once

#include "ddm/document.hpp"

namespace ddm {

struct ExtractionOptions {
    ReadLimits limits{};
    std::size_t max_references = 1'000'000;
    std::size_t max_output_bytes = 64 * 1024 * 1024;
    bool require_complete = false;
    SectionRelocationPolicy relocation = SectionRelocationPolicy::plaintext_only;
};

struct SectionRelocation {
    SectionInfo original;
    std::uint64_t offset;
    bool requested;
};

// Move-only. Reports own their directory and retained dependency pairs.
struct ExtractionPlan {
    std::uint64_t source_bytes, output_bytes;
    SectionGraph dependencies;
    OperationContext::AllocationLease allocation;
    std::vector<SectionRelocation> sections;
};

struct ContainerExtraction {
    ExtractionPlan plan;
    OperationContext::AllocationLease allocation;
    std::vector<std::byte> bytes;
};

// Both calls validate the whole source and build a verified candidate.
// IDs must be unique and nonempty. By default include transitive targets.
// Unknown optional sections are opaque. Authenticated moves require opt-in.
[[nodiscard]] DocumentResult<ContainerExtraction> extract_container(
    std::span<const std::byte> source, std::span<const std::uint64_t> ids,
    ExtractionOptions options = {});

[[nodiscard]] DocumentResult<ExtractionPlan> plan_container_extraction(
    std::span<const std::byte> source, std::span<const std::uint64_t> ids,
    ExtractionOptions options = {});

// Recompute and publish at a fresh path. No prior plan is trusted.
[[nodiscard]] DocumentResult<ExtractionPlan> publish_container_extraction(
    const std::filesystem::path& path, std::span<const std::byte> source,
    std::span<const std::uint64_t> ids, ExtractionOptions options = {});

} // namespace ddm
