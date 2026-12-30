// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/pipeline.hpp"

#include <algorithm>
#include <map>
#include <new>
#include <utility>

namespace ddm {
namespace {

using Bytes = std::vector<std::byte>;
using Input = std::span<const std::byte>;
using enum PipelineStage;
using enum TransformError;

struct Order {
    bool compress;
    bool protect;
};

TransformResult<Order> parse(PipelineSpec spec, PipelineProtection protection) {
    auto stages = spec.stages;
    if (spec.version != 1 || stages.empty() || stages.size() > 4) return invalid_input;
    const auto first = stages.front();
    stages = stages.subspan(1);
    const auto take = [&](PipelineStage stage) {
        if (stages.empty() || stages.front() != stage) return false;
        stages = stages.subspan(1);
        return true;
    };
    if (first == opaque) {
        if (spec.width || spec.interval) return invalid_input;
    } else if (first == dictionary || first == rle) {
        if (!spec.width || spec.interval) return invalid_input;
    } else if ((first != frame && first != delta) || !spec.width ||
               (first == delta) != (spec.interval != 0) || !take(bitpack)) {
        return invalid_input;
    }
    const bool compress = take(zstd);
    const bool protect = take(aes_gcm);
    if (!stages.empty() || protect != (protection.key != nullptr) ||
        (!protect && !protection.aad.empty())) return invalid_input;
    return Order{compress, protect};
}

// Replaying each ordinal independently costs 0 + ... + (k-1) per
// complete block and the same sum for the final partial block.
bool replay_fits(std::size_t count, std::size_t k, std::size_t budget) {
    const auto charge = [&](std::size_t n, std::size_t blocks) {
        if (n < 2 || !blocks) return true;
        const auto a = n % 2 ? n : n / 2;
        const auto b = n % 2 ? (n - 1) / 2 : n - 1;
        if (a > budget / b / blocks) return false;
        budget -= a * b * blocks;
        return true;
    };
    return charge(k, count / k) && charge(count % k, 1);
}

struct Extents {
    std::size_t logical;
    std::size_t inner;
};

struct SlotLess {
    bool operator()(Input a, Input b) const noexcept {
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end());
    }
};

using Index = std::map<Input, std::size_t, SlotLess>;

std::size_t code_width(RepetitionShape p) noexcept {
    return min_uint_width(p.stage == dictionary ? p.entries - 1 : p.count);
}

// The planning and writing passes use the same first-use and run rules.
// Keys borrow input slots, so the index holds no copies of their bytes.
template<class Emit>
std::size_t enumerate(Input input, PipelineStage stage, std::size_t width, Emit emit) {
    if (stage == dictionary) {
        Index index;
        while (!input.empty()) {
            const auto slot = input.first(width);
            const auto [it, fresh] = index.try_emplace(slot, index.size());
            emit(slot, fresh, it->second);
            input = input.subspan(width);
        }
        return index.size();
    }
    std::size_t runs = 0;
    while (!input.empty()) {
        const auto slot = input.first(width);
        std::size_t repeat = 0;
        do {
            ++repeat;
            input = input.subspan(width);
        } while (!input.empty() && std::equal(slot.begin(), slot.end(), input.begin()));
        emit(slot, true, repeat);
        ++runs;
    }
    return runs;
}

bool pack_repetition(Input input, RepetitionShape p, std::span<std::byte> dest) {
    const auto split = p.entries * p.width;
    BinaryWriter values(dest.first(split));
    BinaryWriter codes(dest.subspan(split));
    bool ok = true;
    const auto entries = enumerate(input, p.stage, p.width, [&](Input slot, bool fresh, std::size_t code) {
        if (fresh && values.write_bytes(slot) != BinaryError::none) ok = false;
        if (codes.write_uint_le(code_width(p), code) != BinaryError::none) ok = false;
    });
    return ok && entries == p.entries;
}

bool unpack_repetition(Input input, RepetitionShape p, std::span<std::byte> dest) {
    const auto split = p.entries * p.width;
    const auto values = input.first(split);
    auto codes = input.subspan(split);
    const auto width = code_width(p);
    Index seen;
    std::size_t run = 0;
    while (!codes.empty()) {
        std::size_t code = 0;
        if (narrow_uint_le_size(codes.first(width), code) != BinaryError::none) return false;
        codes = codes.subspan(width);
        if (p.stage == dictionary) {
            if (code >= p.entries || code > seen.size()) return false;
            const auto slot = values.subspan(code * p.width, p.width);
            if (code == seen.size() && !seen.try_emplace(slot, code).second) return false;
            std::copy(slot.begin(), slot.end(), dest.begin());
            dest = dest.subspan(p.width);
        } else {
            if (!code || code > dest.size() / p.width) return false;
            const auto slot = values.subspan(run * p.width, p.width);
            if (run && std::equal(slot.begin(), slot.end(), values.subspan((run - 1) * p.width).begin())) {
                return false;
            }
            ++run;
            for (std::size_t i = 0; i < code; ++i) {
                std::copy(slot.begin(), slot.end(), dest.begin());
                dest = dest.subspan(p.width);
            }
        }
    }
    return dest.empty() && (p.stage == rle || seen.size() == p.entries);
}

TransformResult<Extents> inspect(const PipelineShape& shape, PipelineSpec spec, PipelineLimits limits) {
    std::size_t count = 0;
    Extents sizes{};
    if (const auto* bytes = std::get_if<std::size_t>(&shape)) {
        if (spec.stages.front() != opaque) return invalid_input;
        count = *bytes;
        sizes = {*bytes, *bytes};
    } else if (const auto* p = std::get_if<RepetitionShape>(&shape)) {
        if ((p->stage != dictionary && p->stage != rle) || spec.stages.front() != p->stage ||
            p->width != spec.width || !p->entries || p->entries > p->count) return invalid_input;
        count = p->count;
        std::size_t values = 0, codes = 0;
        const auto n = p->stage == dictionary ? count : p->entries;
        if (checked_mul(count, p->width, sizes.logical) != BinaryError::none ||
            checked_mul(p->entries, p->width, values) != BinaryError::none ||
            checked_mul(n, code_width(*p), codes) != BinaryError::none ||
            checked_add(values, codes, sizes.inner) != BinaryError::none) return invalid_input;
    } else {
        EncodingParameters parameters;
        if (const auto* f = std::get_if<FrameShape>(&shape)) {
            if (spec.stages.front() != frame || f->width != spec.width ||
                f->order != FrameOrder::unsigned_magnitude) return invalid_input;
            parameters = *f;
        } else {
            const auto& d = std::get<IntegerDeltaPlan>(shape);
            if (spec.stages.front() != delta || d.width != spec.width || d.interval != spec.interval ||
                d.order != FrameOrder::unsigned_magnitude) return invalid_input;
            parameters = d;
        }
        const auto descriptor = describe_encoding(parameters);
        const auto* d = std::get_if<EncodingDescriptor>(&descriptor);
        if (!d) return invalid_input;
        count = d->layout.count;
        sizes = {d->layout.logical_bytes, d->layout.stored_bytes};
    }
    if (count > limits.elements || sizes.logical > limits.logical_bytes ||
        sizes.inner > limits.intermediate_bytes || sizes.logical > Bytes{}.max_size() ||
        sizes.inner > Bytes{}.max_size() ||
        (spec.interval && !replay_fits(count, spec.interval, limits.replay_steps))) return resource_limit;
    return sizes;
}

TransformResult<PipelineShape> plan(Input input, PipelineSpec spec, PipelineLimits limits) {
    if (input.size() > limits.logical_bytes) return resource_limit;
    if (!spec.width) return PipelineShape{input.size()};
    if (input.size() % spec.width || input.empty()) return invalid_input;
    if (input.size() / spec.width > limits.elements) return resource_limit;
    const auto stage = spec.stages.front();
    if (stage == dictionary || stage == rle) {
        const auto count = input.size() / spec.width;
        if (stage == dictionary && count > limits.intermediate_bytes) return resource_limit;
        const auto entries = enumerate(input, stage, spec.width, [](Input, bool, std::size_t) {});
        return PipelineShape{RepetitionShape{stage, count, spec.width, entries}};
    }
    constexpr auto order = FrameOrder::unsigned_magnitude;
    if (spec.interval) {
        const auto result = plan_integer_deltas(input, spec.width, order, spec.interval);
        if (const auto* d = std::get_if<IntegerDeltaPlan>(&result)) return PipelineShape{*d};
    } else {
        const auto result = plan_integer_frame(input, spec.width, order);
        if (const auto* f = std::get_if<IntegerFramePlan>(&result)) return PipelineShape{FrameShape{*f, spec.width, order}};
    }
    return invalid_input;
}

bool pack(Input input, const PipelineShape& shape, std::span<std::byte> dest) {
    if (const auto* f = std::get_if<FrameShape>(&shape)) {
        const auto result = pack_integer_frame(input, f->width, f->order, dest.first(f->width), dest.subspan(f->width));
        return result == IntegerFrameResult{f->plan};
    }
    if (const auto* d = std::get_if<IntegerDeltaPlan>(&shape)) {
        const auto result = pack_integer_deltas(input, d->width, d->order, d->interval,
            dest.first(d->checkpoint_bytes), dest.subspan(d->checkpoint_bytes, d->sign_bytes),
            dest.subspan(d->checkpoint_bytes + d->sign_bytes));
        return result == IntegerDeltaResult{*d};
    }
    if (const auto* p = std::get_if<RepetitionShape>(&shape)) return pack_repetition(input, *p, dest);
    std::copy(input.begin(), input.end(), dest.begin());
    return true;
}

TransformResult<Bytes> unpack(Input input, const PipelineShape& shape, std::size_t logical) {
    if (std::holds_alternative<std::size_t>(shape)) return Bytes(input.begin(), input.end());
    Bytes output(logical);
    auto dest = std::span(output);
    if (const auto* p = std::get_if<RepetitionShape>(&shape)) {
        if (!unpack_repetition(input, *p, dest)) return invalid_input;
    } else if (const auto* f = std::get_if<FrameShape>(&shape)) {
        for (std::size_t i = 0; i < f->plan.count; ++i) {
            if (read_integer_frame_at(input.first(f->width), input.subspan(f->width), f->plan, f->order,
                                      i, dest.subspan(i * f->width, f->width)) != BinaryError::none) return invalid_input;
        }
    } else {
        const auto& d = std::get<IntegerDeltaPlan>(shape);
        Bytes scratch(d.width);
        for (std::size_t i = 0; i < d.count; ++i) {
            if (read_integer_delta_at(input.first(d.checkpoint_bytes), input.subspan(d.checkpoint_bytes, d.sign_bytes),
                    input.subspan(d.checkpoint_bytes + d.sign_bytes), d, i, i % d.interval, scratch,
                    dest.subspan(i * d.width, d.width)) != BinaryError::none) return invalid_input;
        }
    }
    return output;
}

}  // namespace

TransformResult<PipelineBlock> encode_pipeline(Input input, PipelineSpec spec, PipelineLimits limits,
                                               PipelineProtection protection) try {
    const auto parsed = parse(spec, protection);
    const auto* order = std::get_if<Order>(&parsed);
    if (!order) return invalid_input;
    const auto planned = plan(input, spec, limits);
    const auto* shape = std::get_if<PipelineShape>(&planned);
    if (!shape) return std::get<TransformError>(planned);
    const auto checked = inspect(*shape, spec, limits);
    const auto* sizes = std::get_if<Extents>(&checked);
    if (!sizes) return std::get<TransformError>(checked);
    const auto cap = std::min(limits.stored_bytes, limits.intermediate_bytes);
    if (!order->compress && sizes->inner > cap) return resource_limit;
    Bytes bytes(sizes->inner);
    if (!pack(input, *shape, bytes)) return invalid_input;
    if (order->compress) {
        auto compressed = compress_zstd(bytes, cap);
        if (auto* error = std::get_if<TransformError>(&compressed)) return *error;
        bytes = std::move(std::get<Bytes>(compressed));
    }
    if (order->protect) {
        auto sealed = encrypt_aes256_gcm(bytes, *protection.key, protection.aad, cap);
        if (auto* error = std::get_if<TransformError>(&sealed)) return *error;
        return PipelineBlock{*shape, bytes.size(), std::move(std::get<AesGcmBlock>(sealed))};
    }
    return PipelineBlock{*shape, bytes.size(), std::move(bytes)};
} catch (const std::bad_alloc&) {
    return resource_limit;
}

TransformResult<Bytes> decode_pipeline(const PipelineBlock& block, PipelineSpec spec, PipelineLimits limits,
                                       PipelineProtection protection) try {
    const auto parsed = parse(spec, protection);
    const auto* order = std::get_if<Order>(&parsed);
    if (!order) return invalid_input;
    const auto checked = inspect(block.shape, spec, limits);
    const auto* sizes = std::get_if<Extents>(&checked);
    if (!sizes) return std::get<TransformError>(checked);
    if (block.stored_bytes > std::min(limits.stored_bytes, limits.intermediate_bytes)) return resource_limit;
    const auto* sealed = std::get_if<AesGcmBlock>(&block.data);
    if (order->protect != (sealed != nullptr) ||
        (!order->compress && sizes->inner != block.stored_bytes)) return invalid_input;
    Bytes buffer;
    Input bytes;
    if (sealed) {
        if (sealed->ciphertext.size() != block.stored_bytes) return invalid_input;
        auto opened = decrypt_aes256_gcm(*sealed, *protection.key, protection.aad, block.stored_bytes);
        if (auto* error = std::get_if<TransformError>(&opened)) return *error;
        buffer = std::move(std::get<Bytes>(opened));
        bytes = buffer;
    } else {
        bytes = std::get<Bytes>(block.data);
        if (bytes.size() != block.stored_bytes) return invalid_input;
    }
    if (order->compress) {
        auto decoded = decompress_zstd(bytes, sizes->inner, limits.intermediate_bytes);
        if (auto* error = std::get_if<TransformError>(&decoded)) return *error;
        buffer = std::move(std::get<Bytes>(decoded));
        bytes = buffer;
    }
    if (bytes.size() != sizes->inner) return invalid_input;
    return unpack(bytes, block.shape, sizes->logical);
} catch (const std::bad_alloc&) {
    return resource_limit;
}

}  // namespace ddm
