// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/writer.hpp"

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

}  // namespace ddm
