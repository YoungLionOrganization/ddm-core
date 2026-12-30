// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/binary.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <functional>

namespace ddm {

namespace {

bool overlaps(std::span<const std::byte> input, std::span<const std::byte> output) noexcept {
    if (input.empty() || output.empty()) return false;
    const std::less<const std::byte*> before;
    return before(input.data(), output.data() + output.size()) &&
           before(output.data(), input.data() + input.size());
}

constexpr std::size_t slot_bytes(std::size_t bits) noexcept {
    return bits / 8 + (bits % 8 != 0);
}

// Both cursors are bounded by the checked bit extent. Destination bytes
// start at zero and each iteration transfers at most one byte.
void copy_bits(std::span<const std::byte> source, std::size_t from,
               std::span<std::byte> destination, std::size_t to, std::size_t bits) noexcept {
    while (bits != 0) {
        const auto take = std::min({bits, 8 - from % 8, 8 - to % 8});
        const auto value = std::to_integer<unsigned>(source[from / 8]) >> (from % 8);
        destination[to / 8] |= static_cast<std::byte>((value & ((1u << take) - 1u)) << (to % 8));
        from += take;
        to += take;
        bits -= take;
    }
}

bool mask_bit(std::span<const std::byte> mask, std::size_t i) noexcept {
    return (mask[i / 8] & static_cast<std::byte>(1u << (i % 8))) != std::byte{};
}

BinaryError validate_masks(UIntMasks masks, std::size_t count) noexcept {
    const auto bytes = slot_bytes(count);
    if (masks.present.size() < bytes || masks.valid.size() < bytes) return BinaryError::truncated_input;
    if (masks.present.size() != bytes || masks.valid.size() != bytes) return BinaryError::invalid_width;
    if (count % 8 && (std::to_integer<unsigned>(masks.present.back()) >> (count % 8)) != 0) {
        return BinaryError::invalid_width;
    }
    for (std::size_t i = 0; i < bytes; ++i) {
        // Also rejects dirty validity padding once presence padding is clear.
        if ((masks.valid[i] & ~masks.present[i]) != std::byte{}) return BinaryError::invalid_width;
    }
    return BinaryError::none;
}

bool zero_bits(std::span<const std::byte> data, std::size_t start, std::size_t bits) noexcept {
    while (bits) {
        const auto take = std::min(bits, 8 - start % 8);
        const auto part = std::to_integer<unsigned>(data[start / 8]) >> (start % 8);
        if ((part & ((1u << take) - 1u)) != 0) return false;
        bits -= take;
        start += take;
    }
    return true;
}

BinaryError pack_slots(std::span<const std::byte> slots, std::size_t count,
                       std::size_t bits, std::span<std::byte> output, const UIntMasks* masks) noexcept {
    std::size_t bytes = 0;
    if (const auto error = packed_uint_size(count, bits, bytes); error != BinaryError::none) return error;
    const auto stride = slot_bytes(bits);
    std::size_t required = 0;
    if (checked_mul(count, stride, required) != BinaryError::none) return BinaryError::integer_overflow;
    if (slots.size() < required) return BinaryError::truncated_input;
    if (slots.size() != required) return BinaryError::invalid_width;
    if (output.size() < bytes) return BinaryError::insufficient_output;
    output = output.first(bytes);
    if (overlaps(slots, output)) return BinaryError::invalid_width;
    if (masks) {
        if (const auto error = validate_masks(*masks, count); error != BinaryError::none) return error;
        if (overlaps(masks->present, output) || overlaps(masks->valid, output)) return BinaryError::invalid_width;
        for (std::size_t i = 0; i < count; ++i) {
            if (mask_bit(masks->valid, i)) continue;
            for (auto byte : slots.subspan(i * stride, stride)) {
                if (byte != std::byte{}) return BinaryError::invalid_width;
            }
        }
    }
    if (bits % 8 == 0) {
        std::copy(slots.begin(), slots.end(), output.begin());
        return BinaryError::none;
    }
    for (std::size_t end = 0; end < required;) {
        end += stride;
        if ((std::to_integer<unsigned>(slots[end - 1]) >> (bits % 8)) != 0) {
            return BinaryError::integer_overflow;
        }
    }
    std::fill(output.begin(), output.end(), std::byte{});
    for (std::size_t i = 0; i < count; ++i) {
        copy_bits(slots.subspan(i * stride, stride), 0, output, i * bits, bits);
    }
    return BinaryError::none;
}

}  // namespace

BinaryError pack_uint_bits(std::span<const std::byte> slots, std::size_t count,
                           std::size_t bits, std::span<std::byte> output) noexcept {
    return pack_slots(slots, count, bits, output, nullptr);
}

BinaryError unpack_uint_bits_at(std::span<const std::byte> packed, std::size_t count,
                                std::size_t bits, std::size_t ordinal,
                                std::span<std::byte> output) noexcept {
    std::size_t bytes = 0;
    if (const auto error = packed_uint_size(count, bits, bytes); error != BinaryError::none) return error;
    if (ordinal >= count || packed.size() < bytes) return BinaryError::truncated_input;
    if (packed.size() != bytes) return BinaryError::invalid_width;
    const auto stride = slot_bytes(bits);
    if (output.size() < stride) return BinaryError::insufficient_output;
    output = output.first(stride);
    if (overlaps(packed, output)) return BinaryError::invalid_width;
    const auto tail = (count * bits) % 8;
    if (tail && (std::to_integer<unsigned>(packed.back()) >> tail) != 0) return BinaryError::invalid_width;
    std::fill(output.begin(), output.end(), std::byte{});
    copy_bits(packed, ordinal * bits, output, 0, bits);
    return BinaryError::none;
}

BinaryError pack_optional_uint_bits(std::span<const std::byte> slots,
                                    std::size_t count, std::size_t bits,
                                    UIntMasks masks, std::span<std::byte> output) noexcept {
    return pack_slots(slots, count, bits, output, &masks);
}

BinaryError OptionalUIntView::open(std::span<const std::byte> packed, std::size_t count,
                                   std::size_t bits, UIntMasks masks) noexcept {
    std::size_t bytes = 0;
    if (const auto error = packed_uint_size(count, bits, bytes); error != BinaryError::none) return error;
    if (packed.size() < bytes) return BinaryError::truncated_input;
    if (packed.size() != bytes) return BinaryError::invalid_width;
    if (const auto error = validate_masks(masks, count); error != BinaryError::none) return error;
    const auto tail = (count * bits) % 8;
    if (tail && (std::to_integer<unsigned>(packed.back()) >> tail) != 0) return BinaryError::invalid_width;
    for (std::size_t i = 0; i < count; ++i) {
        if (!mask_bit(masks.valid, i) && !zero_bits(packed, i * bits, bits)) {
            return BinaryError::invalid_width;
        }
    }
    packed_ = packed;
    masks_ = masks;
    count_ = count;
    bits_ = bits;
    return BinaryError::none;
}

std::variant<UIntSlotState, BinaryError> OptionalUIntView::read(
    std::size_t ordinal, std::span<std::byte> output) const noexcept {
    if (ordinal >= count_) return BinaryError::truncated_input;
    if (!mask_bit(masks_.present, ordinal)) return UIntSlotState::missing;
    if (!mask_bit(masks_.valid, ordinal)) return UIntSlotState::null_value;
    const auto stride = slot_bytes(bits_);
    if (output.size() < stride) return BinaryError::insufficient_output;
    output = output.first(stride);
    if (overlaps(masks_.present, output) || overlaps(masks_.valid, output)) return BinaryError::invalid_width;
    const auto error = unpack_uint_bits_at(packed_, count_, bits_, ordinal, output);
    if (error != BinaryError::none) return error;
    return UIntSlotState::value;
}

namespace {

using Slot = std::span<const std::byte>;

bool valid_order(FrameOrder order) noexcept {
    return order == FrameOrder::unsigned_magnitude || order == FrameOrder::twos_complement;
}

// Flipping the sign bit maps signed order to unsigned order by adding
// the same bias to every value. Differences are unchanged.
unsigned ordered_byte(Slot slot, std::size_t i, FrameOrder order) noexcept {
    const bool sign = order == FrameOrder::twos_complement && i == slot.size() - 1;
    return std::to_integer<unsigned>(slot[i]) ^ (sign ? 128u : 0u);
}

bool less_slot(Slot a, Slot b, FrameOrder order) noexcept {
    for (auto i = a.size(); i-- > 0;) {
        const auto x = ordered_byte(a, i, order);
        const auto y = ordered_byte(b, i, order);
        if (x != y) return x < y;
    }
    return false;
}

template<class Visit>
void difference(Slot value, Slot base, FrameOrder order, Visit visit) noexcept {
    unsigned borrow = 0;
    for (std::size_t i = 0; i < base.size(); ++i) {
        const auto x = ordered_byte(value, i, order);
        const auto y = ordered_byte(base, i, order) + borrow;
        visit(i, (256u + x - y) & 255u);
        borrow = x < y ? 1u : 0u;
    }
}

IntegerFrameResult measure_frame(Slot slots, std::size_t width, FrameOrder order, Slot& low) noexcept {
    if (!valid_order(order) || !width || slots.empty() || slots.size() % width) {
        return BinaryError::invalid_width;
    }
    if (width > std::numeric_limits<std::size_t>::max() / 8) return BinaryError::integer_overflow;
    low = slots.first(width);
    auto high = low;
    for (auto offset = width; offset < slots.size(); offset += width) {
        const auto slot = slots.subspan(offset, width);
        if (less_slot(slot, low, order)) low = slot;
        else if (less_slot(high, slot, order)) high = slot;
    }
    IntegerFramePlan plan{slots.size() / width, 1, 0};
    difference(high, low, order, [&](std::size_t i, unsigned digit) {
        if (digit) plan.residual_bits = i * 8 + static_cast<std::size_t>(std::bit_width(digit));
    });
    const auto error = packed_uint_size(plan.count, plan.residual_bits, plan.residual_bytes);
    if (error != BinaryError::none) return error;
    return plan;
}

}  // namespace

IntegerFrameResult plan_integer_frame(Slot slots, std::size_t width, FrameOrder order) noexcept {
    Slot low;
    return measure_frame(slots, width, order, low);
}

IntegerFrameResult pack_integer_frame(Slot slots, std::size_t width, FrameOrder order,
                                      std::span<std::byte> base, std::span<std::byte> residuals) noexcept {
    Slot low;
    const auto result = measure_frame(slots, width, order, low);
    const auto* plan = std::get_if<IntegerFramePlan>(&result);
    if (!plan) return result;
    if (base.size() < width || residuals.size() < plan->residual_bytes) return BinaryError::insufficient_output;
    base = base.first(width);
    residuals = residuals.first(plan->residual_bytes);
    if (overlaps(slots, base) || overlaps(slots, residuals) || overlaps(base, residuals)) {
        return BinaryError::invalid_width;
    }
    std::copy(low.begin(), low.end(), base.begin());
    std::fill(residuals.begin(), residuals.end(), std::byte{});
    std::size_t position = 0;
    for (std::size_t offset = 0; offset < slots.size(); offset += width) {
        auto left = plan->residual_bits;
        difference(slots.subspan(offset, width), low, order, [&](std::size_t, unsigned digit) {
            if (!left) return;
            const auto take = std::min<std::size_t>(8, left);
            const auto byte = static_cast<std::byte>(digit);
            copy_bits({&byte, 1}, 0, residuals, position, take);
            position += take;
            left -= take;
        });
    }
    return result;
}

BinaryError read_integer_frame_at(Slot base, Slot residuals, IntegerFramePlan plan,
                                  FrameOrder order, std::size_t ordinal,
                                  std::span<std::byte> output) noexcept {
    if (!valid_order(order) || !plan.count || base.empty() || slot_bytes(plan.residual_bits) > base.size()) {
        return BinaryError::invalid_width;
    }
    std::size_t bytes = 0;
    const auto error = packed_uint_size(plan.count, plan.residual_bits, bytes);
    if (error != BinaryError::none) return error;
    if (plan.residual_bytes != bytes || residuals.size() > bytes) return BinaryError::invalid_width;
    if (ordinal >= plan.count || residuals.size() < bytes) return BinaryError::truncated_input;
    const auto tail = (plan.count * plan.residual_bits) % 8;
    if (tail && (std::to_integer<unsigned>(residuals.back()) >> tail) != 0) return BinaryError::invalid_width;
    if (output.size() < base.size()) return BinaryError::insufficient_output;
    output = output.first(base.size());
    if (overlaps(base, output) || overlaps(residuals, output)) return BinaryError::invalid_width;

    // Check the final carry before committing any output byte.
    const auto add = [&](bool write) {
        auto position = ordinal * plan.residual_bits;
        auto left = plan.residual_bits;
        unsigned carry = 0;
        for (std::size_t i = 0; i < base.size(); ++i) {
            const auto take = std::min<std::size_t>(8, left);
            std::byte digit{};
            copy_bits(residuals, position, {&digit, 1}, 0, take);
            position += take;
            left -= take;
            auto sum = ordered_byte(base, i, order) + std::to_integer<unsigned>(digit) + carry;
            carry = sum >> 8;
            if (order == FrameOrder::twos_complement && i == base.size() - 1) sum ^= 128u;
            if (write) output[i] = static_cast<std::byte>(sum & 255u);
        }
        return carry;
    };
    if (add(false)) return BinaryError::integer_overflow;
    add(true);
    return BinaryError::none;
}

namespace {

using Entries = std::span<const Slot>;

bool valid_prefix_mode(PrefixMode mode) noexcept {
    return mode == PrefixMode::anchor || mode == PrefixMode::previous;
}

std::size_t shared_prefix(Entries values, std::size_t i, PrefixMode mode, std::size_t interval) noexcept {
    const auto step = i % interval;
    if (!step) return 0;
    const auto base = values[i - (mode == PrefixMode::anchor ? step : 1)];
    const auto value = values[i];
    const auto limit = std::min(base.size(), value.size());
    std::size_t n = 0;
    while (n < limit && base[n] == value[n]) ++n;
    return n;
}

BinaryError prefix_shape(PrefixTable table) noexcept {
    const auto& p = table.plan;
    if (p.version != 1 || !valid_prefix_mode(p.mode) || !p.interval ||
        p.max_length > p.suffix_bytes || p.suffix_bytes > p.logical_bytes) return BinaryError::invalid_width;
    if (p.count > std::numeric_limits<std::size_t>::max() / sizeof(PrefixRecord)) {
        return BinaryError::integer_overflow;
    }
    if (table.records.size() < p.count || table.suffixes.size() < p.suffix_bytes) {
        return BinaryError::truncated_input;
    }
    if (table.records.size() != p.count || table.suffixes.size() != p.suffix_bytes) {
        return BinaryError::invalid_width;
    }
    return BinaryError::none;
}

bool aliases_table(PrefixTable table, std::span<std::byte> dest) noexcept {
    return overlaps(table.suffixes, dest) || overlaps(std::as_bytes(table.records), dest);
}

// Scan [first,end) from a restart. Anchor mode borrows the complete
// restart directly. Previous mode retains the shared bytes in scratch.
PrefixLength scan_prefixes(PrefixTable table, std::size_t first, std::size_t end,
                           std::span<std::byte> scratch) noexcept {
    const auto& p = table.plan;
    std::size_t offset = first ? table.records[first].offset : 0;
    std::size_t total = 0, longest = 0, length = 0;
    Slot base;
    for (auto i = first; i < end; ++i) {
        if (i % p.interval == 0) base = {};
        const auto r = table.records[i];
        if (r.offset != offset || r.prefix > base.size()) return BinaryError::invalid_width;
        if (checked_add(offset, r.suffix, offset) != BinaryError::none) return BinaryError::integer_overflow;
        if (offset > p.suffix_bytes) return BinaryError::truncated_input;
        const auto tail = table.suffixes.subspan(r.offset, r.suffix);
        if (r.prefix < base.size() && !tail.empty() && base[r.prefix] == tail.front()) {
            return BinaryError::invalid_width;
        }
        if (checked_add(r.prefix, r.suffix, length) != BinaryError::none ||
            checked_add(total, length, total) != BinaryError::none) return BinaryError::integer_overflow;
        if (length > p.max_length || total > p.logical_bytes) return BinaryError::invalid_width;
        longest = std::max(longest, length);
        if (p.mode == PrefixMode::previous || i + 1 == end) {
            if (p.mode == PrefixMode::anchor && r.prefix) std::copy_n(base.data(), r.prefix, scratch.data());
            if (!tail.empty()) std::copy(tail.begin(), tail.end(), scratch.data() + r.prefix);
        }
        if (p.mode == PrefixMode::previous) base = scratch.first(length);
        else if (i % p.interval == 0) base = tail;
    }
    if (end == p.count && offset != p.suffix_bytes) return BinaryError::invalid_width;
    if (!first && end == p.count && (longest != p.max_length || total != p.logical_bytes)) {
        return BinaryError::invalid_width;
    }
    return length;
}

}  // namespace

PrefixResult plan_prefixes(Entries values, PrefixMode mode, std::size_t interval) noexcept {
    if (!valid_prefix_mode(mode) || !interval) return BinaryError::invalid_width;
    PrefixPlan plan{values.size(), mode, interval, 0, 0, 0};
    if (values.size() > std::numeric_limits<std::size_t>::max() / sizeof(PrefixRecord)) {
        return BinaryError::integer_overflow;
    }
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto size = values[i].size();
        if (checked_add(plan.logical_bytes, size, plan.logical_bytes) != BinaryError::none) {
            return BinaryError::integer_overflow;
        }
        plan.max_length = std::max(plan.max_length, size);
        plan.suffix_bytes += size - shared_prefix(values, i, mode, interval);
    }
    return plan;
}

PrefixResult pack_prefixes(Entries values, PrefixMode mode, std::size_t interval,
                           std::span<PrefixRecord> records, std::span<std::byte> suffixes) noexcept {
    const auto result = plan_prefixes(values, mode, interval);
    const auto* p = std::get_if<PrefixPlan>(&result);
    if (!p) return result;
    if (records.size() < p->count || suffixes.size() < p->suffix_bytes) return BinaryError::insufficient_output;
    const auto index = std::as_writable_bytes(records.first(p->count));
    suffixes = suffixes.first(p->suffix_bytes);
    const auto aliases = [&](Slot input) { return overlaps(input, index) || overlaps(input, suffixes); };
    if (overlaps(index, suffixes) || aliases(std::as_bytes(values))) return BinaryError::invalid_width;
    for (auto value : values) {
        if (aliases(value)) return BinaryError::invalid_width;
    }
    std::size_t offset = 0;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto prefix = shared_prefix(values, i, mode, interval);
        const auto tail = values[i].subspan(prefix);
        records[i] = {offset, prefix, tail.size()};
        if (!tail.empty()) std::copy(tail.begin(), tail.end(), suffixes.data() + offset);
        offset += tail.size();
    }
    return result;
}

BinaryError validate_prefixes(PrefixTable table, std::size_t max_entries, std::size_t max_suffix_bytes,
                              std::span<std::byte> scratch) noexcept {
    const auto error = prefix_shape(table);
    if (error != BinaryError::none) return error;
    const auto& p = table.plan;
    if (p.count > max_entries || p.suffix_bytes > max_suffix_bytes) return BinaryError::work_limit;
    if (scratch.size() < p.max_length) return BinaryError::insufficient_output;
    scratch = scratch.first(p.max_length);
    if (aliases_table(table, scratch)) return BinaryError::invalid_width;
    const auto result = scan_prefixes(table, 0, p.count, scratch);
    if (const auto* failure = std::get_if<BinaryError>(&result)) return *failure;
    return BinaryError::none;
}

PrefixLength read_prefix_at(PrefixTable table, std::size_t ordinal, std::size_t max_steps,
                            std::span<std::byte> scratch, std::span<std::byte> output) noexcept {
    const auto error = prefix_shape(table);
    if (error != BinaryError::none) return error;
    const auto& p = table.plan;
    if (ordinal >= p.count) return BinaryError::truncated_input;
    const auto steps = ordinal % p.interval;
    if (steps > max_steps) return BinaryError::work_limit;
    if (scratch.size() < p.max_length) return BinaryError::insufficient_output;
    scratch = scratch.first(p.max_length);
    if (aliases_table(table, scratch) || overlaps(output, scratch)) return BinaryError::invalid_width;
    const auto result = scan_prefixes(table, ordinal - steps, ordinal + 1, scratch);
    const auto* length = std::get_if<std::size_t>(&result);
    if (!length) return result;
    if (output.size() < *length) return BinaryError::insufficient_output;
    if (aliases_table(table, output.first(*length))) return BinaryError::invalid_width;
    if (*length) std::copy_n(scratch.data(), *length, output.data());
    return result;
}

namespace {

// Compute one byte of (x << 1) XOR sign_mask directly from adjacent
// unsigned bytes. The discarded high bit is the original sign.
unsigned varint_digit(Slot slot, std::size_t i, FrameOrder order) noexcept {
    const auto x = std::to_integer<unsigned>(slot[i]);
    if (order == FrameOrder::unsigned_magnitude) return x;
    const auto carry = i ? std::to_integer<unsigned>(slot[i - 1]) >> 7 : 0u;
    const auto mask = (slot.back() & std::byte{128}) == std::byte{} ? 0u : 255u;
    return (((x << 1) & 255u) | carry) ^ mask;
}

std::size_t group_count(Slot slot, FrameOrder order) noexcept {
    for (auto i = slot.size(); i-- > 0;) {
        const auto digit = varint_digit(slot, i, order);
        if (digit) return 1 + (i * 8 + static_cast<std::size_t>(std::bit_width(digit)) - 1) / 7;
    }
    return 1;
}

}  // namespace

VarintResult plan_varints(Slot slots, std::size_t width, FrameOrder order) noexcept {
    if (!width || slots.size() % width || !valid_order(order)) return BinaryError::invalid_width;
    if (width > std::numeric_limits<std::size_t>::max() / 8) return BinaryError::integer_overflow;
    VarintPlan plan{slots.size() / width, width, order, 0};
    while (!slots.empty()) {
        const auto groups = group_count(slots.first(width), order);
        const auto error = checked_add(plan.encoded_bytes, groups, plan.encoded_bytes);
        if (error != BinaryError::none) return error;
        slots = slots.subspan(width);
    }
    return plan;
}

VarintResult pack_varints(Slot slots, std::size_t width, FrameOrder order,
                          std::span<std::byte> output) noexcept {
    const auto result = plan_varints(slots, width, order);
    const auto* plan = std::get_if<VarintPlan>(&result);
    if (!plan) return result;
    if (output.size() < plan->encoded_bytes) return BinaryError::insufficient_output;
    if (overlaps(slots, output.first(plan->encoded_bytes))) return BinaryError::invalid_width;
    std::size_t pos = 0;
    while (!slots.empty()) {
        const auto slot = slots.first(width);
        const auto groups = group_count(slot, order);
        for (std::size_t g = 0; g < groups; ++g) {
            const auto i = g * 7 / 8;
            const auto shift = g * 7 % 8;
            unsigned pair = varint_digit(slot, i, order);
            if (i + 1 < width) pair |= varint_digit(slot, i + 1, order) << 8;
            const auto more = g + 1 < groups ? 128u : 0u;
            output[pos++] = static_cast<std::byte>(((pair >> shift) & 127u) | more);
        }
        slots = slots.subspan(width);
    }
    return result;
}

BinaryError validate_varints(Slot encoded, VarintPlan plan, std::size_t max_bytes) noexcept {
    if (plan.version != 1 || !plan.width || !valid_order(plan.order)) return BinaryError::invalid_width;
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    if (plan.width > limit / 8 || plan.count > limit / plan.width) return BinaryError::integer_overflow;
    if (encoded.size() < plan.encoded_bytes) return BinaryError::truncated_input;
    if (encoded.size() > plan.encoded_bytes) return BinaryError::invalid_width;
    if (encoded.size() > max_bytes) return BinaryError::work_limit;
    for (std::size_t n = 0; n < plan.count; ++n) {
        auto left = plan.width * 8;
        for (;;) {
            if (encoded.empty()) return BinaryError::truncated_input;
            const auto group = std::to_integer<unsigned>(encoded.front());
            encoded = encoded.subspan(1);
            if (left <= 7 && group >= (1u << left)) return BinaryError::integer_overflow;
            if (group < 128) {
                if (!group && left != plan.width * 8) return BinaryError::invalid_width;
                break;
            }
            left -= 7;
        }
    }
    return encoded.empty() ? BinaryError::none : BinaryError::invalid_width;
}

BinaryError unpack_varints(Slot encoded, VarintPlan plan, std::size_t max_bytes,
                           std::span<std::byte> output) noexcept {
    const auto error = validate_varints(encoded, plan, max_bytes);
    if (error != BinaryError::none) return error;
    const auto bytes = plan.count * plan.width;
    if (output.size() < bytes) return BinaryError::insufficient_output;
    if (overlaps(encoded, output.first(bytes))) return BinaryError::invalid_width;
    while (!encoded.empty()) {
        auto slot = output.first(plan.width);
        std::fill(slot.begin(), slot.end(), std::byte{});
        std::size_t bit = 0;
        for (;;) {
            const auto take = std::min<std::size_t>(7, plan.width * 8 - bit);
            copy_bits(encoded, 0, slot, bit, take);
            bit += take;
            const auto group = encoded.front();
            encoded = encoded.subspan(1);
            if (group < std::byte{128}) break;
        }
        if (plan.order == FrameOrder::twos_complement) {
            const auto mask = mask_bit(slot, 0) ? 255u : 0u;
            unsigned carry = 0;
            for (auto i = slot.size(); i-- > 0;) {
                const auto x = std::to_integer<unsigned>(slot[i]);
                slot[i] = static_cast<std::byte>(((x >> 1) | carry) ^ mask);
                carry = (x & 1u) << 7;
            }
        }
        output = output.subspan(plan.width);
    }
    return BinaryError::none;
}

namespace {

IntegerDeltaResult delta_shape(std::size_t count, std::size_t width, FrameOrder order,
                               std::size_t interval, std::size_t bits, bool second) noexcept {
    if (!count || !width || !interval || !valid_order(order) || !bits || slot_bytes(bits - unsigned(second)) > width) {
        return BinaryError::invalid_width;
    }
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    if (width > limit / 8 || count > limit / width) return BinaryError::integer_overflow;
    const auto starts = 1 + (count - 1) / interval;
    const auto changes = count - starts;
    IntegerDeltaPlan plan{count, width, order, interval, bits, starts * width, slot_bytes(changes), 0};
    const auto error = packed_uint_size(changes, bits, plan.magnitude_bytes);
    if (error != BinaryError::none) return error;
    return plan;
}

// Split a signed base-256 coefficient using floor division. Even with
// extrapolation, two slot digits, a change and carry stay within +/- 768.
unsigned split_digit(int coefficient, int& carry) noexcept {
    const int biased = 1024 + coefficient + carry;
    carry = biased / 256 - 4;
    return static_cast<unsigned>(biased % 256);
}

template<class Visit>
void delta_magnitude(Slot slots, std::size_t offset, std::size_t width, FrameOrder order,
                     bool extrapolate, Visit visit) noexcept {
    const auto current = slots.subspan(offset, width);
    const auto previous = slots.subspan(offset - width, width);
    if (extrapolate) {
        const auto earlier = slots.subspan(offset - 2 * width, width);
        // Determine the sign first, then stream absolute digits without a temporary slot.
        const auto scan = [&](int factor, bool emit) {
            int carry = 0;
            for (std::size_t i = 0; i < width; ++i) {
                const int change = static_cast<int>(ordered_byte(current, i, order))
                                 - 2 * static_cast<int>(ordered_byte(previous, i, order))
                                 + static_cast<int>(ordered_byte(earlier, i, order));
                const auto digit = split_digit(factor * change, carry);
                if (emit) visit(i, digit, factor < 0);
            }
            return carry;
        };
        const bool negative = scan(1, false) < 0;
        const auto top = scan(negative ? -1 : 1, true);
        visit(width, static_cast<unsigned>(top), negative);
        return;
    }
    const bool negative = less_slot(current, previous, order);
    difference(negative ? previous : current, negative ? current : previous, order,
               [&](std::size_t i, unsigned digit) { visit(i, digit, negative); });
}

bool dirty_tail(Slot bytes, std::size_t bits) noexcept {
    return bits % 8 && (std::to_integer<unsigned>(bytes.back()) >> (bits % 8)) != 0;
}

BinaryError apply_delta(Slot slot, std::span<std::byte> dest, bool extrapolate,
                        Slot magnitudes, std::size_t position,
                        std::size_t bits, bool negative, FrameOrder order) noexcept {
    int carry = 0;
    const int factor = negative ? -1 : 1;
    bool nonzero = false;
    for (std::size_t i = 0; i < slot.size(); ++i) {
        const auto take = std::min<std::size_t>(8, bits);
        std::byte digit{};
        copy_bits(magnitudes, position, {&digit, 1}, 0, take);
        position += take;
        bits -= take;
        nonzero |= digit != std::byte{};
        const int x = static_cast<int>(ordered_byte(slot, i, order));
        const int predicted = extrapolate ? 2 * x - static_cast<int>(ordered_byte(dest, i, order)) : x;
        auto value = split_digit(predicted + factor * std::to_integer<int>(digit), carry);
        if (order == FrameOrder::twos_complement && i == slot.size() - 1) value ^= 128u;
        dest[i] = static_cast<std::byte>(value);
    }
    if (bits && mask_bit(magnitudes, position)) {
        nonzero = true;
        carry += factor;
    }
    if (negative && !nonzero) return BinaryError::invalid_width;
    return carry ? BinaryError::integer_overflow : BinaryError::none;
}

IntegerDeltaResult plan_deltas(Slot slots, std::size_t width, FrameOrder order,
                               std::size_t interval, bool second) noexcept {
    if (!width || slots.size() % width) return BinaryError::invalid_width;
    const auto count = slots.size() / width;
    const auto initial = delta_shape(count, width, order, interval, 1, second);
    if (std::holds_alternative<BinaryError>(initial) || interval == 1) return initial;
    std::size_t bits = 1;
    for (std::size_t i = 1; i < count; ++i) {
        if (i % interval == 0) continue;
        delta_magnitude(slots, i * width, width, order, second && i % interval > 1,
                        [&](std::size_t j, unsigned digit, bool) {
            if (digit) bits = std::max(bits, j * 8 + static_cast<std::size_t>(std::bit_width(digit)));
        });
    }
    return delta_shape(count, width, order, interval, bits, second);
}

IntegerDeltaResult pack_deltas(Slot slots, std::size_t width, FrameOrder order,
                               std::size_t interval, std::span<std::byte> checkpoints,
                               std::span<std::byte> signs, std::span<std::byte> magnitudes, bool second) noexcept {
    const auto result = plan_deltas(slots, width, order, interval, second);
    const auto* plan = std::get_if<IntegerDeltaPlan>(&result);
    if (!plan) return result;
    if (checkpoints.size() < plan->checkpoint_bytes || signs.size() < plan->sign_bytes ||
        magnitudes.size() < plan->magnitude_bytes) return BinaryError::insufficient_output;
    checkpoints = checkpoints.first(plan->checkpoint_bytes);
    signs = signs.first(plan->sign_bytes);
    magnitudes = magnitudes.first(plan->magnitude_bytes);
    if (overlaps(slots, checkpoints) || overlaps(slots, signs) || overlaps(slots, magnitudes) ||
        overlaps(checkpoints, signs) || overlaps(checkpoints, magnitudes) || overlaps(signs, magnitudes)) {
        return BinaryError::invalid_width;
    }
    std::fill(signs.begin(), signs.end(), std::byte{});
    std::fill(magnitudes.begin(), magnitudes.end(), std::byte{});
    std::size_t change = 0;
    std::size_t position = 0;
    for (std::size_t i = 0; i < plan->count; ++i) {
        const auto offset = i * width;
        if (i % interval == 0) {
            std::copy_n(slots.data() + offset, width, checkpoints.data() + (i / interval) * width);
            continue;
        }
        auto left = plan->bits;
        delta_magnitude(slots, offset, width, order, second && i % interval > 1,
                        [&](std::size_t j, unsigned digit, bool negative) {
            if (!j && negative) signs[change / 8] |= static_cast<std::byte>(1u << (change % 8));
            const auto take = std::min<std::size_t>(8, left);
            const auto byte = static_cast<std::byte>(digit);
            copy_bits({&byte, 1}, 0, magnitudes, position, take);
            position += take;
            left -= take;
        });
        position += left;  // A first difference can leave the extra high bit zero.
        ++change;
    }
    return result;
}

BinaryError read_delta(Slot checkpoints, Slot signs, Slot magnitudes, IntegerDeltaPlan plan,
                          std::size_t ordinal, std::size_t max_steps, std::span<std::byte> scratch,
                          std::span<std::byte> output, bool second) noexcept {
    const auto shape = delta_shape(plan.count, plan.width, plan.order, plan.interval, plan.bits, second);
    if (const auto* error = std::get_if<BinaryError>(&shape)) return *error;
    if (std::get<IntegerDeltaPlan>(shape) != plan) return BinaryError::invalid_width;
    if (ordinal >= plan.count || checkpoints.size() < plan.checkpoint_bytes ||
        signs.size() < plan.sign_bytes || magnitudes.size() < plan.magnitude_bytes) {
        return BinaryError::truncated_input;
    }
    const auto changes = plan.count - plan.checkpoint_bytes / plan.width;
    if (checkpoints.size() != plan.checkpoint_bytes || signs.size() != plan.sign_bytes ||
        magnitudes.size() != plan.magnitude_bytes || dirty_tail(signs, changes) ||
        dirty_tail(magnitudes, changes * plan.bits)) return BinaryError::invalid_width;
    const auto steps = ordinal % plan.interval;
    if (steps > max_steps) return BinaryError::work_limit;
    const auto work = second ? 2 * plan.width : plan.width;
    if (scratch.size() < work || output.size() < plan.width) return BinaryError::insufficient_output;
    scratch = scratch.first(work);
    output = output.first(plan.width);
    for (const auto input : {checkpoints, signs, magnitudes}) {
        if (overlaps(input, scratch) || overlaps(input, output)) return BinaryError::invalid_width;
    }
    if (overlaps(scratch, output)) return BinaryError::invalid_width;
    const auto block = ordinal / plan.interval;
    std::copy_n(checkpoints.data() + block * plan.width, plan.width, scratch.data());
    auto current = scratch.first(plan.width);
    auto dest = scratch.last(plan.width);
    // Each previous block contributes one fewer difference than values.
    const auto first = ordinal - steps - block;
    for (std::size_t step = 0; step < steps; ++step) {
        const auto i = first + step;
        const auto error = apply_delta(current, dest, second && step != 0,
                                       magnitudes, i * plan.bits, plan.bits,
                                       mask_bit(signs, i), plan.order);
        if (error != BinaryError::none) return error;
        std::swap(current, dest);
    }
    std::copy(current.begin(), current.end(), output.begin());
    return BinaryError::none;
}

SecondDeltaResult as_second(IntegerDeltaResult result) noexcept {
    if (const auto* plan = std::get_if<IntegerDeltaPlan>(&result)) return SecondDeltaPlan{*plan};
    return std::get<BinaryError>(result);
}

}  // namespace

IntegerDeltaResult plan_integer_deltas(Slot slots, std::size_t width, FrameOrder order,
                                       std::size_t interval) noexcept {
    return plan_deltas(slots, width, order, interval, false);
}

IntegerDeltaResult pack_integer_deltas(Slot slots, std::size_t width, FrameOrder order,
                                       std::size_t interval, std::span<std::byte> checkpoints,
                                       std::span<std::byte> signs, std::span<std::byte> magnitudes) noexcept {
    return pack_deltas(slots, width, order, interval, checkpoints, signs, magnitudes, false);
}

BinaryError read_integer_delta_at(Slot checkpoints, Slot signs, Slot magnitudes, IntegerDeltaPlan plan,
                                  std::size_t ordinal, std::size_t max_steps, std::span<std::byte> scratch,
                                  std::span<std::byte> output) noexcept {
    return read_delta(checkpoints, signs, magnitudes, plan, ordinal, max_steps, scratch, output, false);
}

SecondDeltaResult plan_second_deltas(Slot slots, std::size_t width, FrameOrder order,
                                      std::size_t interval) noexcept {
    return as_second(plan_deltas(slots, width, order, interval, true));
}

SecondDeltaResult pack_second_deltas(Slot slots, std::size_t width, FrameOrder order,
                                      std::size_t interval, std::span<std::byte> checkpoints,
                                      std::span<std::byte> signs, std::span<std::byte> magnitudes) noexcept {
    return as_second(pack_deltas(slots, width, order, interval, checkpoints, signs, magnitudes, true));
}

BinaryError read_second_delta_at(Slot checkpoints, Slot signs, Slot magnitudes, SecondDeltaPlan plan,
                                 std::size_t ordinal, std::size_t max_steps, std::span<std::byte> scratch,
                                 std::span<std::byte> output) noexcept {
    if (plan.version != 1) return BinaryError::invalid_width;
    return read_delta(checkpoints, signs, magnitudes, plan.shape, ordinal, max_steps, scratch, output, true);
}

namespace {

using LayoutResult = std::variant<EncodingLayout, BinaryError>;

LayoutResult fixed_layout(EncodingKind kind, std::size_t count, std::size_t width,
                          std::size_t payload, EncodingContext context = EncodingContext::absent,
                          std::size_t side = 0, std::size_t signs = 0, std::size_t scratch = 0) noexcept {
    std::size_t logical = 0, stored = 0;
    if (checked_mul(count, width, logical) != BinaryError::none ||
        checked_add(payload, side, stored) != BinaryError::none ||
        checked_add(stored, signs, stored) != BinaryError::none) return BinaryError::integer_overflow;
    return EncodingLayout{kind, 1, count, logical, payload, context, side, signs, stored, scratch};
}

LayoutResult layout_for(PackedUIntShape p) noexcept {
    std::size_t bytes = 0;
    const auto error = packed_uint_size(p.count, p.bits, bytes);
    if (error != BinaryError::none) return error;
    return fixed_layout(EncodingKind::packed_uint, p.count, slot_bytes(p.bits), bytes);
}

LayoutResult layout_for(FrameShape f) noexcept {
    const auto& p = f.plan;
    if (!p.count || !valid_order(f.order) || slot_bytes(p.residual_bits) > f.width) {
        return BinaryError::invalid_width;
    }
    if (f.width > std::numeric_limits<std::size_t>::max() / 8) return BinaryError::integer_overflow;
    std::size_t bytes = 0;
    const auto error = packed_uint_size(p.count, p.residual_bits, bytes);
    if (error != BinaryError::none) return error;
    if (bytes != p.residual_bytes) return BinaryError::invalid_width;
    return fixed_layout(EncodingKind::frame, p.count, f.width, bytes, EncodingContext::frame_base, f.width);
}

LayoutResult delta_layout(IntegerDeltaPlan p, bool second) noexcept {
    const auto expected = delta_shape(p.count, p.width, p.order, p.interval, p.bits, second);
    if (const auto* error = std::get_if<BinaryError>(&expected)) return *error;
    if (std::get<IntegerDeltaPlan>(expected) != p) return BinaryError::invalid_width;
    return fixed_layout(second ? EncodingKind::second_delta : EncodingKind::delta,
                        p.count, p.width, p.magnitude_bytes, EncodingContext::checkpoints_and_signs,
                        p.checkpoint_bytes, p.sign_bytes, second ? 2 * p.width : p.width);
}

LayoutResult layout_for(IntegerDeltaPlan p) noexcept {
    return delta_layout(p, false);
}

LayoutResult layout_for(SecondDeltaPlan p) noexcept {
    if (p.version != 1) return BinaryError::invalid_width;
    return delta_layout(p.shape, true);
}

// Compare against a mathematical upper bound even if the bound itself
// exceeds size_t. Only the actual extents must be representable.
bool exceeds_product(std::size_t size, std::size_t count, std::size_t width) noexcept {
    std::size_t bound = 0;
    return checked_mul(count, width, bound) == BinaryError::none && size > bound;
}

LayoutResult layout_for(VarintPlan p) noexcept {
    if (p.version != 1 || !p.width || !valid_order(p.order)) return BinaryError::invalid_width;
    if (p.width > std::numeric_limits<std::size_t>::max() / 8) return BinaryError::integer_overflow;
    const auto groups = 1 + (p.width * 8 - 1) / 7;
    if (p.encoded_bytes < p.count || exceeds_product(p.encoded_bytes, p.count, groups)) {
        return BinaryError::invalid_width;
    }
    const auto kind = p.order == FrameOrder::twos_complement ? EncodingKind::zigzag_varint : EncodingKind::varint;
    return fixed_layout(kind, p.count, p.width, p.encoded_bytes);
}

LayoutResult layout_for(PrefixPlan p) noexcept {
    if (p.version != 1 || !valid_prefix_mode(p.mode) || !p.interval ||
        p.max_length > p.suffix_bytes || p.suffix_bytes > p.logical_bytes ||
        exceeds_product(p.logical_bytes, p.count, p.max_length) ||
        exceeds_product(p.logical_bytes, p.interval, p.suffix_bytes)) return BinaryError::invalid_width;
    std::size_t records = 0, stored = 0;
    if (checked_mul(p.count, sizeof(PrefixRecord), records) != BinaryError::none ||
        checked_add(records, p.suffix_bytes, stored) != BinaryError::none) return BinaryError::integer_overflow;
    const auto kind = p.mode == PrefixMode::anchor ? EncodingKind::prefix : EncodingKind::front;
    return EncodingLayout{kind, 1, p.count, p.logical_bytes, p.suffix_bytes, EncodingContext::prefix_records,
                          records, 0, stored, p.max_length};
}

}  // namespace

EncodingResult describe_encoding(const EncodingParameters& parameters) noexcept {
    const auto result = std::visit([](const auto& p) { return layout_for(p); }, parameters);
    if (const auto* error = std::get_if<BinaryError>(&result)) return *error;
    return EncodingDescriptor{parameters, std::get<EncodingLayout>(result)};
}

std::span<const EncodingCapability> encoding_registry() noexcept {
    using enum EncodingContext;
    using enum EncodingDomain;
    using enum EncodingKind;
    using enum EncodingOperation;
    using enum EncodingStage;
    static constexpr std::array integers{unsigned_integer, signed_integer};
    static constexpr std::array strings{byte_strings};
    static constexpr std::array indexed{estimate, encode, get};
    static constexpr std::array sequential{estimate, encode, decode, validate};
    static constexpr std::array dictionary{estimate, encode, validate, get};
    static constexpr std::array packed{bit_pack};
    static constexpr std::array residuals{subtract_base, bit_pack};
    static constexpr std::array first{difference, split_sign, bit_pack};
    static constexpr std::array second{difference, difference, split_sign, bit_pack};
    static constexpr std::array plain{base128};
    static constexpr std::array folded{zigzag, base128};
    static constexpr std::array anchor{anchor_prefix};
    static constexpr std::array previous{previous_prefix};
    static constexpr auto uints = std::span{integers}.first<1>();
    static constexpr auto sints = std::span{integers}.last<1>();
    static constexpr EncodingCapability entries[]{
        {packed_uint, 1, uints, 0, EncodingParameters{PackedUIntShape{}}.index(), absent, packed, indexed,
         "Low bits first", "Positive bit width and zero tail padding"},
        {frame, 1, integers, 1, EncodingParameters{FrameShape{}}.index(), frame_base, residuals, indexed,
         "Base slot and packed residuals", "Numeric minimum base and minimal positive residual width"},
        {delta, 1, integers, 1, EncodingParameters{IntegerDeltaPlan{}}.index(), checkpoints_and_signs,
         first, indexed, "Checkpoint slots, sign bits and packed magnitudes", "No negative zero or nonzero padding"},
        {second_delta, 1, integers, 1, EncodingParameters{SecondDeltaPlan{}}.index(), checkpoints_and_signs,
         second, indexed, "Checkpoint slots, sign bits and packed changes of delta",
         "Restart with zero prior delta and reject negative zero"},
        {varint, 1, uints, 0, EncodingParameters{VarintPlan{}}.index(), absent, plain, sequential,
         "Low seven-bit groups first", "Minimal groups within slot width"},
        {zigzag_varint, 1, sints, 0, EncodingParameters{VarintPlan{}}.index(), absent, folded, sequential,
         "Low seven-bit groups first after ZigZag", "Minimal groups within slot width"},
        {prefix, 1, strings, 0, EncodingParameters{PrefixPlan{}}.index(), prefix_records, anchor, dictionary,
         "Record per entry and contiguous suffixes", "Full restart and longest prefix with block anchor"},
        {front, 1, strings, 0, EncodingParameters{PrefixPlan{}}.index(), prefix_records, previous, dictionary,
         "Record per entry and contiguous suffixes", "Full restart and longest prefix with previous entry"},
    };
    return entries;
}

const EncodingCapability* find_encoding(EncodingKind kind) noexcept {
    for (const auto& entry : encoding_registry()) {
        if (entry.kind == kind) return &entry;
    }
    return nullptr;
}

namespace {

bool supports(const EncodingCapability* entry, EncodingOperation operation) noexcept {
    return entry && std::ranges::find(entry->operations, operation) != entry->operations.end();
}

}  // namespace

bool supports_encoding(EncodingKind kind, EncodingOperation operation) noexcept {
    return supports(find_encoding(kind), operation);
}

BinaryError check_encoding(const EncodingDescriptor& descriptor, EncodingOperation operation,
                           EncodingLimits limits) noexcept {
    const auto result = describe_encoding(descriptor.parameters);
    if (const auto* error = std::get_if<BinaryError>(&result)) return *error;
    const auto& layout = std::get<EncodingDescriptor>(result).layout;
    const auto* entry = find_encoding(layout.kind);
    if (layout != descriptor.layout || !supports(entry, operation) || layout.version != entry->version ||
        layout.count < entry->minimum_count || layout.context != entry->context ||
        descriptor.parameters.index() != entry->parameter_index) {
        return BinaryError::invalid_width;
    }
    const bool reads = operation == EncodingOperation::get || operation == EncodingOperation::validate ||
                       operation == EncodingOperation::decode;
    if (layout.count > limits.count || layout.logical_bytes > limits.logical_bytes ||
        layout.stored_bytes > limits.stored_bytes || (reads && layout.scratch_bytes > limits.scratch_bytes)) {
        return BinaryError::work_limit;
    }
    return BinaryError::none;
}

BinaryError check_encoding_for(const EncodingDescriptor& descriptor, EncodingDomain domain,
                               EncodingOperation operation, EncodingLimits limits) noexcept {
    const auto error = check_encoding(descriptor, operation, limits);
    if (error != BinaryError::none) return error;
    const auto domains = find_encoding(descriptor.layout.kind)->domains;
    if (std::ranges::find(domains, domain) == domains.end()) return BinaryError::invalid_width;

    const auto matches = [domain](FrameOrder order) {
        return domain == (order == FrameOrder::twos_complement ? EncodingDomain::signed_integer
                                                               : EncodingDomain::unsigned_integer);
    };
    return std::visit([&](const auto& plan) {
        if constexpr (requires { plan.order; }) return matches(plan.order);
        else if constexpr (requires { plan.shape.order; }) return matches(plan.shape.order);
        else return true;
    }, descriptor.parameters) ? BinaryError::none : BinaryError::invalid_width;
}

namespace {

BinaryError physical_storage(PhysicalSize& size, std::size_t slots, std::size_t width,
                             std::size_t context_count, EncodingLimits limits) noexcept {
    if (!width) return BinaryError::invalid_width;
    if (checked_mul(slots, width, size.payload_bytes) != BinaryError::none ||
        checked_mul(context_count, sizeof(std::size_t), size.context_bytes) != BinaryError::none ||
        checked_add(size.payload_bytes, size.context_bytes, size.stored_bytes) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    if (size.count > limits.count || size.stored_bytes > limits.stored_bytes ||
        size.logical_bytes > limits.logical_bytes) return BinaryError::work_limit;
    return BinaryError::none;
}

PhysicalSizeResult measure_layout(SmallInlineLayout p, EncodingLimits limits) noexcept {
    PhysicalSize size{p.lengths.size(), 0, 0, 0, 0};
    const auto error = physical_storage(size, size.count, p.capacity, size.count, limits);
    if (error != BinaryError::none) return error;
    for (auto length : p.lengths) {
        if (length > p.capacity) return BinaryError::invalid_width;
        size.logical_bytes += length;  // Bounded by the checked capacity product.
        if (size.logical_bytes > limits.logical_bytes) return BinaryError::work_limit;
    }
    return size;
}

PhysicalSizeResult measure_layout(SparseLayout p, EncodingLimits limits) noexcept {
    if (p.ordinals.size() > p.count) return BinaryError::invalid_width;
    PhysicalSize size{p.count, 0, 0, 0, 0};
    if (checked_mul(p.count, p.width, size.logical_bytes) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    const auto error = physical_storage(size, p.ordinals.size(), p.width, p.ordinals.size(), limits);
    if (error != BinaryError::none) return error;
    for (std::size_t i = 0; i < p.ordinals.size(); ++i) {
        if (p.ordinals[i] >= p.count || (i && p.ordinals[i - 1] >= p.ordinals[i])) {
            return BinaryError::invalid_width;
        }
    }
    return size;
}

PhysicalSizeResult measure_layout(TiledLayout p, EncodingLimits limits) noexcept {
    if (!p.tile_rows || !p.tile_columns) return BinaryError::invalid_width;
    PhysicalSize size{};
    if (checked_mul(p.rows, p.columns, size.count) != BinaryError::none) return BinaryError::integer_overflow;
    const auto error = physical_storage(size, size.count, p.width, 0, limits);
    if (error != BinaryError::none) return error;
    size.logical_bytes = size.payload_bytes;
    if (size.logical_bytes > limits.logical_bytes) return BinaryError::work_limit;
    return size;
}

PhysicalRange locate_slot(SmallInlineLayout p, std::size_t i) noexcept {
    return {true, i * p.capacity, p.lengths[i]};
}

PhysicalRange locate_slot(SparseLayout p, std::size_t i) noexcept {
    const auto it = std::lower_bound(p.ordinals.begin(), p.ordinals.end(), i);
    if (it == p.ordinals.end() || *it != i) return {false, 0, 0};
    return {true, static_cast<std::size_t>(it - p.ordinals.begin()) * p.width, p.width};
}

PhysicalRange locate_slot(TiledLayout p, std::size_t i) noexcept {
    const auto row = i / p.columns;
    const auto col = i % p.columns;
    const auto top = row - row % p.tile_rows;
    const auto left = col - col % p.tile_columns;
    const auto height = std::min(p.tile_rows, p.rows - top);
    const auto width = std::min(p.tile_columns, p.columns - left);
    // Complete horizontal bands, preceding tiles in this band, then
    // the local cell. Each partial sum is below the checked cell count.
    const auto cell = top * p.columns + left * height + (row - top) * width + (col - left);
    return {true, cell * p.width, p.width};
}

}  // namespace

PhysicalSizeResult measure_physical(PhysicalDescriptor descriptor, EncodingLimits limits) noexcept {
    if (descriptor.version != 1) return BinaryError::invalid_width;
    return std::visit([&](auto p) { return measure_layout(p, limits); }, descriptor.parameters);
}

PhysicalRangeResult locate_physical(PhysicalDescriptor descriptor, std::size_t payload_bytes,
                                    std::size_t ordinal, EncodingLimits limits) noexcept {
    const auto result = measure_physical(descriptor, limits);
    if (const auto* error = std::get_if<BinaryError>(&result)) return *error;
    const auto& size = std::get<PhysicalSize>(result);
    if (ordinal >= size.count || payload_bytes < size.payload_bytes) return BinaryError::truncated_input;
    if (payload_bytes > size.payload_bytes) return BinaryError::invalid_width;
    return std::visit([&](auto p) { return locate_slot(p, ordinal); }, descriptor.parameters);
}

WidthTableResult plan_width_table(WidthTableSpec spec, EncodingLimits limits) noexcept {
    if (!spec.interval) return BinaryError::invalid_width;
    const auto count = spec.widths.size();
    if (count > limits.count || spec.payload_bytes > limits.logical_bytes) return BinaryError::work_limit;

    WidthTablePlan plan{};
    std::size_t entries = 0;
    if (checked_ceil_div(count, spec.interval, plan.checkpoint_count) != BinaryError::none ||
        checked_add(count, plan.checkpoint_count, entries) != BinaryError::none ||
        checked_mul(entries, sizeof(std::size_t), plan.context_bytes) != BinaryError::none ||
        checked_add(plan.context_bytes, spec.payload_bytes, plan.stored_bytes) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    if (plan.stored_bytes > limits.stored_bytes) return BinaryError::work_limit;

    std::size_t sum = 0;
    for (auto width : spec.widths) {
        if (width > spec.max_width) return BinaryError::invalid_width;
        if (checked_add(sum, width, sum) != BinaryError::none) return BinaryError::integer_overflow;
    }
    if (sum > spec.payload_bytes) return BinaryError::truncated_input;
    if (sum < spec.payload_bytes) return BinaryError::invalid_width;
    return plan;
}

WidthTableResult build_width_table(WidthTableSpec spec, EncodingLimits limits,
                                   std::span<std::size_t> checkpoints) noexcept {
    const auto result = plan_width_table(spec, limits);
    const auto* plan = std::get_if<WidthTablePlan>(&result);
    if (!plan) return result;
    if (checkpoints.size() < plan->checkpoint_count) return BinaryError::insufficient_output;
    checkpoints = checkpoints.first(plan->checkpoint_count);
    if (overlaps(std::as_bytes(spec.widths), std::as_bytes(checkpoints))) return BinaryError::invalid_width;

    // Planning proved that every partial sum fits. No writes can fail.
    std::size_t offset = 0;
    for (std::size_t i = 0; i < spec.widths.size(); ++i) {
        if (i % spec.interval == 0) checkpoints[i / spec.interval] = offset;
        offset += spec.widths[i];
    }
    return result;
}

BinaryError WidthTableView::open(WidthTableSpec spec, std::span<const std::size_t> checkpoints,
                                 EncodingLimits limits) noexcept {
    const auto result = plan_width_table(spec, limits);
    if (const auto* error = std::get_if<BinaryError>(&result)) return *error;
    const auto count = std::get<WidthTablePlan>(result).checkpoint_count;
    if (checkpoints.size() < count) return BinaryError::truncated_input;
    if (checkpoints.size() != count) return BinaryError::invalid_width;

    std::size_t offset = 0;
    for (std::size_t i = 0; i < spec.widths.size(); ++i) {
        if (i % spec.interval == 0 && checkpoints[i / spec.interval] != offset)
            return BinaryError::invalid_width;
        offset += spec.widths[i];
    }
    widths_ = spec.widths;
    checkpoints_ = checkpoints;
    interval_ = spec.interval;
    return BinaryError::none;
}

PhysicalRangeResult WidthTableView::locate(std::size_t ordinal, std::size_t max_steps) const noexcept {
    if (ordinal >= widths_.size()) return BinaryError::truncated_input;
    const auto steps = ordinal % interval_;
    if (steps > max_steps) return BinaryError::work_limit;
    auto offset = checkpoints_[ordinal / interval_];
    for (auto i = ordinal - steps; i < ordinal; ++i) offset += widths_[i];
    return PhysicalRange{true, offset, widths_[ordinal]};
}

namespace {

bool valid_policy(CapacityPolicy p) noexcept {
    if (!p.capacity) return false;
    if (p.overflow == OverflowPolicy::chunked) return p.chunk_size != 0;
    return !p.chunk_size && (p.overflow == OverflowPolicy::fixed || p.overflow == OverflowPolicy::whole);
}

CapacityRecord placement(CapacityPolicy p, std::size_t length, std::size_t tail) noexcept {
    if (length <= p.capacity) return {CapacityKind::local, length, 0};
    const auto kind = p.chunk_size ? CapacityKind::chunks : CapacityKind::external;
    return {kind, length, tail};
}

std::size_t padding(CapacityPolicy p, std::size_t length) noexcept {
    if (!p.chunk_size || length % p.chunk_size == 0) return 0;
    return p.chunk_size - length % p.chunk_size;
}

template<class Length>
CapacityResult capacity_shape(CapacityPolicy p, std::size_t count, EncodingLimits limits,
                              Length length_at) noexcept {
    if (!valid_policy(p)) return BinaryError::invalid_width;
    CapacityPlan plan{count, 0, 0, 0, 0};
    std::size_t metadata = 0;
    if (checked_mul(count, sizeof(CapacityRecord), metadata) != BinaryError::none ||
        checked_mul(count, p.capacity, plan.inline_bytes) != BinaryError::none ||
        checked_add(metadata, plan.inline_bytes, plan.stored_bytes) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    if (count > limits.count || plan.stored_bytes > limits.stored_bytes) return BinaryError::work_limit;
    for (std::size_t i = 0; i < count; ++i) {
        const auto length = length_at(i);
        if (checked_add(plan.logical_bytes, length, plan.logical_bytes) != BinaryError::none) {
            return BinaryError::integer_overflow;
        }
        if (plan.logical_bytes > limits.logical_bytes) return BinaryError::work_limit;
        if (length <= p.capacity) continue;
        if (p.overflow == OverflowPolicy::fixed) return BinaryError::invalid_width;
        std::size_t extent = 0;
        if (checked_add(length, padding(p, length), extent) != BinaryError::none ||
            checked_add(plan.stored_bytes, extent, plan.stored_bytes) != BinaryError::none) {
            return BinaryError::integer_overflow;
        }
        if (plan.stored_bytes > limits.stored_bytes) return BinaryError::work_limit;
        plan.tail_bytes += extent;  // Included in checked stored_bytes.
    }
    return plan;
}

bool zero_bytes(Slot bytes) noexcept {
    return std::all_of(bytes.begin(), bytes.end(), [](auto b) { return b == std::byte{}; });
}

// Only called after checking the entire table and ordinal.
Slot capacity_value(CapacityTable table, std::size_t i) noexcept {
    const auto& r = table.records[i];
    const auto start = r.kind == CapacityKind::local ? i * table.policy.capacity
        : table.records.size() * table.policy.capacity + r.offset;
    return table.payload.subspan(start, r.length);
}

}  // namespace

CapacityResult validate_capacity(CapacityTable table, EncodingLimits limits) noexcept {
    const auto p = table.policy;
    const auto result = capacity_shape(p, table.records.size(), limits,
                                       [&](std::size_t i) { return table.records[i].length; });
    const auto* plan = std::get_if<CapacityPlan>(&result);
    if (!plan) return result;
    const auto size = plan->inline_bytes + plan->tail_bytes;
    if (table.payload.size() < size) return BinaryError::truncated_input;
    if (table.payload.size() != size || overlaps(std::as_bytes(table.records), table.payload)) {
        return BinaryError::invalid_width;
    }
    // Recompute canonical offsets from checked lengths. Never use an
    // untrusted offset to address the tail.
    std::size_t tail = 0;
    for (std::size_t i = 0; i < plan->count; ++i) {
        const auto r = table.records[i];
        if (r != placement(p, r.length, tail)) return BinaryError::invalid_width;
        const auto slot = table.payload.subspan(i * p.capacity, p.capacity);
        const auto used = r.kind == CapacityKind::local ? r.length : 0;
        if (!zero_bytes(slot.subspan(used))) return BinaryError::invalid_width;
        if (r.kind == CapacityKind::local) continue;
        const auto pad = padding(p, r.length);
        tail += r.length;
        if (!zero_bytes(table.payload.subspan(plan->inline_bytes + tail, pad))) return BinaryError::invalid_width;
        tail += pad;
    }
    return result;
}

CapacityResult plan_capacity(CapacitySource source, CapacityPolicy policy, EncodingLimits limits) noexcept {
    if (const auto* table = std::get_if<CapacityTable>(&source)) {
        const auto checked = validate_capacity(*table, limits);
        if (const auto* error = std::get_if<BinaryError>(&checked)) return *error;
        return capacity_shape(policy, table->records.size(), limits,
                              [&](std::size_t i) { return table->records[i].length; });
    }
    const auto entries = std::get<Entries>(source);
    return capacity_shape(policy, entries.size(), limits, [&](std::size_t i) { return entries[i].size(); });
}

CapacityResult pack_capacity(CapacitySource source, CapacityPolicy policy, EncodingLimits limits,
                             std::span<CapacityRecord> records, std::span<std::byte> payload) noexcept {
    const auto result = plan_capacity(source, policy, limits);
    const auto* plan = std::get_if<CapacityPlan>(&result);
    if (!plan) return result;
    const auto size = plan->inline_bytes + plan->tail_bytes;
    if (records.size() < plan->count || payload.size() < size) return BinaryError::insufficient_output;
    const auto index = std::as_bytes(records.first(plan->count));
    payload = payload.first(size);
    if (overlaps(index, payload)) return BinaryError::invalid_width;
    const auto aliases = [&](Slot bytes) { return overlaps(bytes, index) || overlaps(bytes, payload); };
    const auto* table = std::get_if<CapacityTable>(&source);
    if (table) {
        if (aliases(std::as_bytes(table->records)) || aliases(table->payload)) return BinaryError::invalid_width;
    } else {
        const auto entries = std::get<Entries>(source);
        if (aliases(std::as_bytes(entries))) return BinaryError::invalid_width;
        for (auto value : entries) {
            if (aliases(value)) return BinaryError::invalid_width;
        }
    }
    std::fill(payload.begin(), payload.end(), std::byte{});
    std::size_t tail = 0;
    for (std::size_t i = 0; i < plan->count; ++i) {
        const auto value = table ? capacity_value(*table, i) : std::get<Entries>(source)[i];
        records[i] = placement(policy, value.size(), tail);
        auto start = i * policy.capacity;
        if (records[i].kind != CapacityKind::local) {
            start = plan->inline_bytes + tail;
            tail += value.size() + padding(policy, value.size());
        }
        if (!value.empty()) std::copy(value.begin(), value.end(), payload.data() + start);
    }
    return result;
}

CapacityView read_capacity(CapacityTable table, std::size_t ordinal, EncodingLimits limits) noexcept {
    const auto result = validate_capacity(table, limits);
    if (const auto* error = std::get_if<BinaryError>(&result)) return *error;
    if (ordinal >= table.records.size()) return BinaryError::truncated_input;
    return capacity_value(table, ordinal);
}

CapacityView read_capacity_chunk(CapacityTable table, std::size_t ordinal, std::size_t chunk,
                                 EncodingLimits limits) noexcept {
    const auto result = read_capacity(table, ordinal, limits);
    if (const auto* error = std::get_if<BinaryError>(&result)) return *error;
    if (table.records[ordinal].kind != CapacityKind::chunks) return BinaryError::invalid_width;
    const auto value = std::get<Slot>(result);
    const auto width = table.policy.chunk_size;
    if (chunk > (value.size() - 1) / width) return BinaryError::truncated_input;
    const auto offset = chunk * width;
    return value.subspan(offset, std::min(width, value.size() - offset));
}

BinaryError narrow_uint_le(std::span<const std::byte> magnitude, std::uint64_t& value) noexcept {
    if (magnitude.empty()) {
        return BinaryError::invalid_width;
    }
    if (magnitude.size() > sizeof(value)) {
        if (std::ranges::any_of(magnitude.subspan(sizeof(value)), [](auto byte) { return byte != std::byte{0}; })) {
            return BinaryError::integer_overflow;
        }
        magnitude = magnitude.first(sizeof(value));
    }
    return BinaryReader(magnitude).read_uint_le(magnitude.size(), value);
}

BinaryError narrow_uint_le_size(std::span<const std::byte> magnitude, std::size_t& value) noexcept {
    std::uint64_t wide = 0;
    if (const auto error = narrow_uint_le(magnitude, wide); error != BinaryError::none) {
        return error;
    }
    return narrow_to_size(wide, value);
}

BinaryError BinaryReader::checked_absolute_position(std::uint64_t& out) const noexcept {
    return checked_add<std::uint64_t>(origin_, static_cast<std::uint64_t>(position_), out);
}

std::uint64_t BinaryReader::absolute_position() const noexcept {
    std::uint64_t out = 0;
    if (checked_absolute_position(out) != BinaryError::none) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return out;
}

BinaryError BinaryReader::seek(std::size_t offset) noexcept {
    if (offset > input_.size()) {
        return BinaryError::truncated_input;
    }
    position_ = offset;
    return BinaryError::none;
}

BinaryError BinaryReader::skip(std::size_t count) noexcept {
    if (count > remaining()) {
        return BinaryError::truncated_input;
    }
    position_ += count;
    return BinaryError::none;
}

BinaryError BinaryReader::read_bytes(
    std::size_t count, std::span<const std::byte>& value) noexcept {
    if (count > remaining()) {
        return BinaryError::truncated_input;
    }
    value = input_.subspan(position_, count);
    position_ += count;
    return BinaryError::none;
}

BinaryError BinaryReader::read_uint_le(std::size_t width, std::uint64_t& value) noexcept {
    if (width == 0 || width > sizeof(value)) {
        return BinaryError::invalid_width;
    }
    std::span<const std::byte> bytes;
    if (const auto error = read_bytes(width, bytes); error != BinaryError::none) {
        return error;
    }
    value = 0;
    for (std::size_t i = 0; i < width; ++i) {
        value |= std::to_integer<std::uint64_t>(bytes[i]) << (8 * i);
    }
    return BinaryError::none;
}

BinaryError BinaryReader::read_uint_magnitude(
    std::size_t width, std::span<const std::byte>& value) noexcept {
    return width == 0 ? BinaryError::invalid_width : read_bytes(width, value);
}

BinaryError BinaryReader::subreader(
    std::uint64_t offset, std::uint64_t length, BinaryReader& child) const noexcept {
    std::span<const std::byte> slice;
    if (const auto error = checked_subspan(input_, offset, length, slice); error != BinaryError::none) {
        return error;
    }
    std::uint64_t child_origin = 0;
    std::uint64_t child_end = 0;
    if (checked_add(origin_, offset, child_origin) != BinaryError::none ||
        checked_add(child_origin, length, child_end) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    child = BinaryReader(slice, child_origin);
    return BinaryError::none;
}

BinaryError BinaryReader::read_subreader(std::uint64_t length, BinaryReader& child) noexcept {
    BinaryReader next(std::span<const std::byte>{});
    if (const auto error = subreader(position_, length, next); error != BinaryError::none) {
        return error;
    }
    position_ += next.size();
    child = next;
    return BinaryError::none;
}

BinaryError BinaryWriter::seek(std::size_t offset) noexcept {
    if (offset > output_.size()) {
        return BinaryError::insufficient_output;
    }
    position_ = offset;
    return BinaryError::none;
}

BinaryError BinaryWriter::write_bytes(std::span<const std::byte> value) noexcept {
    if (value.size() > remaining()) {
        return BinaryError::insufficient_output;
    }
    if (!value.empty()) {
        std::memmove(output_.subspan(position_).data(), value.data(), value.size());
    }
    position_ += value.size();
    return BinaryError::none;
}

BinaryError BinaryWriter::write_uint_le(std::size_t width, std::uint64_t value) noexcept {
    if (width == 0 || width > sizeof(value)) {
        return BinaryError::invalid_width;
    }
    if (width < sizeof(value) && (value >> (8 * width)) != 0) {
        return BinaryError::integer_overflow;
    }
    std::array<std::byte, sizeof(value)> bytes{};
    for (std::size_t i = 0; i < width; ++i) {
        bytes[i] = static_cast<std::byte>(value & 0xff);
        value >>= 8;
    }
    return write_bytes(std::span{bytes}.first(width));
}

BinaryError BinaryWriter::write_uint_magnitude(
    std::size_t width, std::span<const std::byte> value) noexcept {
    if (width == 0 || value.empty()) {
        return BinaryError::invalid_width;
    }
    if (width > remaining()) {
        return BinaryError::insufficient_output;
    }
    if (value.size() > width) {
        if (std::ranges::any_of(value.subspan(width), [](auto byte) { return byte != std::byte{0}; })) {
            return BinaryError::integer_overflow;
        }
        value = value.first(width);
    }
    const auto destination = output_.subspan(position_, width);
    std::memmove(destination.data(), value.data(), value.size());
    std::ranges::fill(destination.subspan(value.size()), std::byte{0});
    position_ += width;
    return BinaryError::none;
}

BinaryError BinaryWriter::subwriter(
    std::uint64_t offset, std::uint64_t length, BinaryWriter& child) noexcept {
    std::span<std::byte> slice;
    if (const auto error = checked_subspan(output_, offset, length, slice); error != BinaryError::none) {
        return error;
    }
    child = BinaryWriter(slice);
    return BinaryError::none;
}

}  // namespace ddm
