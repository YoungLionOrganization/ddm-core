// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/document.hpp"

namespace ddm::detail {

// Keep the charge alive through validation, publication and the next
// compaction step. Public APIs still return ordinary caller-owned bytes.
struct RevisionBuffer {
    OperationContext::AllocationLease lease;
    std::vector<std::byte> bytes;
};

DocumentResult<RevisionBuffer> reconstruct_revision(
    std::span<const std::byte> base, const DocumentReader& delta,
    std::size_t max_output_bytes, ReadLimits limits);

}  // namespace ddm::detail
