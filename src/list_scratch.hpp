// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/document.hpp"

namespace ddm::detail {

// Keep the decoded storage charged until the writer releases its views.
struct ListScratch {
    OperationContext::AllocationLease source_lease;
    OperationContext::AllocationLease writer_lease;
    DocumentResult<std::vector<FieldValue>> load(
        const DocumentReader& reader, std::size_t budget,
        const std::shared_ptr<OperationContext>& writer = {});
};

}  // namespace ddm::detail
