// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/binary.hpp"
#include "ddm/transform.hpp"

namespace ddm {

enum class PipelineStage { opaque, frame, delta, bitpack, zstd, aes_gcm, dictionary, rle };

// Trusted, process-local contract. Only delta uses interval. Opaque
// bytes have zero width. Both numeric stages require bitpack next.
struct PipelineSpec {
    std::span<const PipelineStage> stages;
    std::size_t width = 0;
    std::size_t interval = 0;
    unsigned version = 1;
};

struct PipelineLimits {
    std::size_t elements;
    std::size_t logical_bytes;
    std::size_t intermediate_bytes;
    std::size_t stored_bytes;
    std::size_t replay_steps;
};

struct PipelineProtection {
    const Aes256Key* key = nullptr;
    std::span<const std::byte> aad{};
};

// Fixed-width byte slots. Entries count distinct values or maximal runs.
// The inner buffer holds entries first, then indices or repeat counts.
struct RepetitionShape {
    PipelineStage stage;
    std::size_t count;
    std::size_t width;
    std::size_t entries;
};

using PipelineShape = std::variant<std::size_t, FrameShape, IntegerDeltaPlan, RepetitionShape>;

struct PipelineBlock {
    PipelineShape shape;
    std::size_t stored_bytes;
    std::variant<std::vector<std::byte>, AesGcmBlock> data;
};

// Keep the spec, shape and stored length trusted alongside the data.
// AES-GCM covers the complete inner buffer and caller-supplied AAD.
// Keys are required exactly for protected pipelines and never retained.
[[nodiscard]] TransformResult<PipelineBlock> encode_pipeline(
    std::span<const std::byte> input, PipelineSpec spec, PipelineLimits limits,
    PipelineProtection protection = {});

[[nodiscard]] TransformResult<std::vector<std::byte>> decode_pipeline(
    const PipelineBlock& block, PipelineSpec spec, PipelineLimits limits,
    PipelineProtection protection = {});

}  // namespace ddm
