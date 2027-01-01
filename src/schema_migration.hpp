// SPDX-License-Identifier: LGPL-3.0-only
#pragma once

#include "ddm/schema.hpp"

namespace ddm::detail {
// Field spans borrow the reader and the owned discriminator buffers.
struct MigrationFields {
    OperationContext::AllocationLease storage;
    std::vector<SchemaFieldInput> fields;
    std::vector<std::vector<std::byte>> dynamic_defaults;
    std::size_t remaining;
};

MigrationFields migration_fields(const DocumentReader& target, std::size_t max_bytes,
                                 const std::shared_ptr<OperationContext>& context);

// Called synchronously before the conversion scratch and borrowed rows expire.
using VerifyMigration = std::function<void(const std::vector<std::byte>&, std::span<const RecordInput>)>;

DocumentResult<std::vector<std::byte>> run_migration(
    const DocumentReader& source, SchemaInfo target, std::span<const SchemaFieldInput> fields,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_bytes,
    std::shared_ptr<OperationContext> context, SchemaMigrationReport& report,
    const VerifyMigration& verify = {});
} // namespace ddm::detail
