// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/writer.hpp"

#include <filesystem>
#include <variant>

namespace ddm {

enum class FieldDeltaKind { set, remove, add, subtract };
enum class FieldExpectation { any, missing, equal };

struct FieldDelta {
    std::uint64_t id;
    FieldDeltaKind operation;
    std::span<const std::byte> payload{};
    FieldExpectation expectation = FieldExpectation::any;
    std::span<const std::byte> expected_payload{};
};

// Apply an atomic batch to registered StandardDDM root fields. Each field
// may appear once. SET infers the type from its declaration. ADD and
// SUBTRACT support INT, UINT and DECIMAL. Equality uses canonical values.
// Missing and explicitly empty values remain distinct.
[[nodiscard]] DocumentResult<std::vector<std::byte>> apply_field_delta(
    std::span<const std::byte> source, std::span<const FieldDelta> changes,
    std::optional<Sha256Digest> expected_base = std::nullopt,
    std::size_t max_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

struct OrderedFieldDeltaOptions {
    std::size_t max_operations = 1024;
    std::size_t max_staged_bytes = 64 * 1024 * 1024;
    std::optional<Sha256Digest> expected_base{};
    std::optional<Sha256Digest> expected_target{};
};

// Apply in span order, including repeated IDs. Each guard reads the last
// validated private result. Return only the final document or an error.
// Step failures carry a zero-based path.logical_index. max_staged_bytes
// bounds the sum of encoded results (one validated copy for no changes).
// The operation context counts intermediate outputs as well as the final one.
[[nodiscard]] DocumentResult<std::vector<std::byte>> apply_ordered_field_delta(
    std::span<const std::byte> source, std::span<const FieldDelta> changes,
    OrderedFieldDeltaOptions options = {}, ReadLimits limits = {});

struct RecordFieldReplacement {
    std::span<const std::uint64_t> path;
    std::span<const std::byte> replacement;
};

using FieldTransactionStep = std::variant<FieldDelta, RecordFieldReplacement>;

// Apply ordered root edits and existing RECORD leaf replacements (root ID
// through leaf ID) privately. Publish once to a new path in a trusted
// directory with publish_snapshot semantics. All spans must remain stable.
// The context charges the final snapshot again for publication.
[[nodiscard]] std::optional<DocumentError> publish_field_transaction(
    std::span<const std::byte> source, std::span<const FieldTransactionStep> changes,
    const std::filesystem::path& target, OrderedFieldDeltaOptions options = {},
    ReadLimits limits = {});

}  // namespace ddm
