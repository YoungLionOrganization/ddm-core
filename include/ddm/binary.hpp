// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>
#include <variant>

namespace ddm {

enum class BinaryError {
    none,
    truncated_input,
    insufficient_output,
    invalid_width,
    integer_overflow,
    work_limit,
};

template<std::unsigned_integral T>
[[nodiscard]] constexpr BinaryError checked_add(T lhs, T rhs, T& out) noexcept {
    if (rhs > std::numeric_limits<T>::max() - lhs) {
        return BinaryError::integer_overflow;
    }
    out = static_cast<T>(lhs + rhs);
    return BinaryError::none;
}

template<std::unsigned_integral T>
[[nodiscard]] constexpr BinaryError checked_sub(T lhs, T rhs, T& out) noexcept {
    if (rhs > lhs) {
        return BinaryError::integer_overflow;
    }
    out = static_cast<T>(lhs - rhs);
    return BinaryError::none;
}

template<std::unsigned_integral T>
[[nodiscard]] constexpr BinaryError checked_mul(T lhs, T rhs, T& out) noexcept {
    if (rhs != 0 && lhs > std::numeric_limits<T>::max() / rhs) {
        return BinaryError::integer_overflow;
    }
    out = static_cast<T>(lhs * rhs);
    return BinaryError::none;
}

template<std::unsigned_integral T>
[[nodiscard]] constexpr BinaryError checked_ceil_div(T numerator, T denominator, T& out) noexcept {
    if (denominator == 0) {
        return BinaryError::invalid_width;
    }
    out = static_cast<T>(numerator / denominator + static_cast<T>(numerator % denominator != 0));
    return BinaryError::none;
}

// In-memory UINTs only. DDM 1.1 mode 8 remains limited to 1..64 bits.
// Width must be positive even for zero entries. Errors leave outputs intact.
[[nodiscard]] constexpr BinaryError packed_uint_size(
    std::size_t count, std::size_t bits, std::size_t& bytes) noexcept {
    if (bits == 0) return BinaryError::invalid_width;
    std::size_t total = 0;
    if (checked_mul(count, bits, total) != BinaryError::none) return BinaryError::integer_overflow;
    return checked_ceil_div<std::size_t>(total, 8, bytes);
}

// Input must contain exactly count little-endian slots of ceil(bits/8)
// bytes. Nonzero excess magnitude bits cause integer_overflow. Packs low
// bits first with zero high padding. Only the required prefix is written.
// Both operations reject overlapping input and written bytes, excess
// input and dirty packed padding with invalid_width. Short input or an
// absent ordinal gives truncated_input, short output insufficient_output.
[[nodiscard]] BinaryError pack_uint_bits(
    std::span<const std::byte> slots, std::size_t count, std::size_t bits,
    std::span<std::byte> output) noexcept;

// Read one zero-based ordinal from exactly packed_uint_size bytes.
// Writes one complete little-endian slot with unused high bits cleared.
[[nodiscard]] BinaryError unpack_uint_bits_at(
    std::span<const std::byte> packed, std::size_t count, std::size_t bits,
    std::size_t ordinal, std::span<std::byte> output) noexcept;

// Separate caller-owned masks for raw buffers only. Each has ceil(count/8)
// bytes, low bit first, with zero tail padding. Validity implies presence.
struct UIntMasks {
    std::span<const std::byte> present;
    std::span<const std::byte> valid;
};

enum class UIntSlotState { missing, null_value, value };

// As pack_uint_bits, with one dense slot per ordinal. Missing (0,0) and
// explicit NULL (1,0) require all-zero slots. Numeric zero uses (1,1).
// Invalid masks, filler or overlap with the written prefix give invalid_width.
// Short inputs give truncated_input. No output is modified on failure.
[[nodiscard]] BinaryError pack_optional_uint_bits(
    std::span<const std::byte> slots, std::size_t count, std::size_t bits,
    UIntMasks masks, std::span<std::byte> output) noexcept;

class OptionalUIntView {
public:
    // Validate all masks, padding and filler before replacing this view.
    // Keep all three borrowed buffers alive and unchanged while in use.
    [[nodiscard]] BinaryError open(std::span<const std::byte> packed,
                                   std::size_t count, std::size_t bits, UIntMasks masks) noexcept;

    // Only value writes a slot, following unpack_uint_bits_at. The written
    // prefix must also be disjoint from both masks. Missing and NULL need
    // no storage. An out-of-range ordinal returns truncated_input.
    [[nodiscard]] std::variant<UIntSlotState, BinaryError> read(
        std::size_t ordinal, std::span<std::byte> output) const noexcept;

private:
    std::span<const std::byte> packed_;
    UIntMasks masks_;
    std::size_t count_ = 0;
    std::size_t bits_ = 0;
};

// In-memory frame of nonempty, equally sized little-endian integer slots.
// Order selects how the top bit participates in comparisons and range checks.
enum class FrameOrder { unsigned_magnitude, twos_complement };

// Revision 1 is an in-memory transform. Unsigned slots use minimal
// base-128 groups, signed slots first use ZigZag. No DDM wire ID.
struct VarintPlan {
    std::size_t count;
    std::size_t width;
    FrameOrder order;
    std::size_t encoded_bytes;
    unsigned version = 1;
    constexpr bool operator==(const VarintPlan&) const = default;
};

using VarintResult = std::variant<VarintPlan, BinaryError>;

// Zero or more little-endian slots of a common positive width.
[[nodiscard]] VarintResult plan_varints(
    std::span<const std::byte> slots, std::size_t width, FrameOrder order) noexcept;

// Written prefixes must be disjoint from input. Errors leave output intact.
[[nodiscard]] VarintResult pack_varints(
    std::span<const std::byte> slots, std::size_t width, FrameOrder order,
    std::span<std::byte> output) noexcept;

// Both operations require exact encoded input and check max_bytes before
// scanning. Unpack validates all values before writing count * width bytes.
[[nodiscard]] BinaryError validate_varints(
    std::span<const std::byte> encoded, VarintPlan plan, std::size_t max_bytes) noexcept;

[[nodiscard]] BinaryError unpack_varints(
    std::span<const std::byte> encoded, VarintPlan plan, std::size_t max_bytes,
    std::span<std::byte> output) noexcept;

// In-memory byte dictionaries. Each block starts with a complete value.
enum class PrefixMode { anchor, previous };

struct PrefixPlan {
    std::size_t count;
    PrefixMode mode;
    std::size_t interval;
    std::size_t max_length;
    std::size_t logical_bytes;
    std::size_t suffix_bytes;
    unsigned version = 1;
    constexpr bool operator==(const PrefixPlan&) const = default;
};

struct PrefixRecord {
    std::size_t offset;
    std::size_t prefix;
    std::size_t suffix;
    constexpr bool operator==(const PrefixRecord&) const = default;
};

struct PrefixTable {
    PrefixPlan plan;
    std::span<const PrefixRecord> records;
    std::span<const std::byte> suffixes;
};

using PrefixResult = std::variant<PrefixPlan, BinaryError>;
using PrefixLength = std::variant<std::size_t, BinaryError>;

// Entries retain their order. Interval must be positive.
[[nodiscard]] PrefixResult plan_prefixes(
    std::span<const std::span<const std::byte>> values, PrefixMode mode, std::size_t interval) noexcept;

// Written prefixes must be mutually disjoint and separate from all inputs.
[[nodiscard]] PrefixResult pack_prefixes(
    std::span<const std::span<const std::byte>> values, PrefixMode mode, std::size_t interval,
    std::span<PrefixRecord> records, std::span<std::byte> suffixes) noexcept;

// Use exact table spans and max_length scratch bytes separate from the
// table and output. Scratch may change on failure. Outputs stay intact.
[[nodiscard]] BinaryError validate_prefixes(
    PrefixTable table, std::size_t max_entries, std::size_t max_suffix_bytes,
    std::span<std::byte> scratch) noexcept;

// Checks the path from the block start through ordinal, with exactly
// ordinal % interval replay steps. Returns the byte count written.
[[nodiscard]] PrefixLength read_prefix_at(
    PrefixTable table, std::size_t ordinal, std::size_t max_steps,
    std::span<std::byte> scratch, std::span<std::byte> output) noexcept;

struct IntegerFramePlan {
    std::size_t count;
    std::size_t residual_bits;
    std::size_t residual_bytes;
    constexpr bool operator==(const IntegerFramePlan&) const = default;
};

using IntegerFrameResult = std::variant<IntegerFramePlan, BinaryError>;

// Choose the numeric minimum and the smallest positive unsigned width
// holding max - min. The residual byte count excludes the base.
[[nodiscard]] IntegerFrameResult plan_integer_frame(
    std::span<const std::byte> slots, std::size_t width, FrameOrder order) noexcept;

// Write width bytes of base and residual_bytes of low-bit-first differences.
// Written prefixes must be disjoint from each other and the input. Errors
// leave both buffers intact. Keep the returned dimensions with the buffers.
[[nodiscard]] IntegerFrameResult pack_integer_frame(
    std::span<const std::byte> slots, std::size_t width, FrameOrder order,
    std::span<std::byte> base, std::span<std::byte> residuals) noexcept;

// Supply exact base and residual spans. Check dimensions, padding and the
// selected sum. No other ordinal is decoded. Writes base.size() bytes on
// success only. The written prefix must be disjoint from both inputs.
[[nodiscard]] BinaryError read_integer_frame_at(
    std::span<const std::byte> base, std::span<const std::byte> residuals,
    IntegerFramePlan plan, FrameOrder order, std::size_t ordinal,
    std::span<std::byte> output) noexcept;

// In-memory first-order differences. Every interval-th slot is stored
// verbatim. Other slots contribute one negative flag and one unsigned
// magnitude, in ordinal order with no entries for the checkpoints.
struct IntegerDeltaPlan {
    std::size_t count;
    std::size_t width;
    FrameOrder order;
    std::size_t interval;
    std::size_t bits;
    std::size_t checkpoint_bytes;
    std::size_t sign_bytes;
    std::size_t magnitude_bytes;
    constexpr bool operator==(const IntegerDeltaPlan&) const = default;
};

using IntegerDeltaResult = std::variant<IntegerDeltaPlan, BinaryError>;

// Nonempty, equal-width little-endian slots and a positive interval.
[[nodiscard]] IntegerDeltaResult plan_integer_deltas(
    std::span<const std::byte> slots, std::size_t width, FrameOrder order,
    std::size_t interval) noexcept;

// All three written prefixes must be disjoint from one another and slots.
// Low bits come first. On failure no output is modified.
[[nodiscard]] IntegerDeltaResult pack_integer_deltas(
    std::span<const std::byte> slots, std::size_t width, FrameOrder order,
    std::size_t interval, std::span<std::byte> checkpoints,
    std::span<std::byte> signs, std::span<std::byte> magnitudes) noexcept;

// Supply exact input spans and two disjoint writable slots, separate from
// all inputs. Checks global dimensions and padding, then validates only
// the requested checkpoint path. Requires ordinal % interval steps.
// Scratch may change on failure. Output is committed only on success.
[[nodiscard]] BinaryError read_integer_delta_at(
    std::span<const std::byte> checkpoints, std::span<const std::byte> signs,
    std::span<const std::byte> magnitudes, IntegerDeltaPlan plan,
    std::size_t ordinal, std::size_t max_steps, std::span<std::byte> scratch,
    std::span<std::byte> output) noexcept;

// In-memory revision 1. After each checkpoint encode one first difference,
// then changes in first difference. Magnitudes can need 8 * width + 1 bits.
struct SecondDeltaPlan {
    IntegerDeltaPlan shape;
    unsigned version = 1;
    constexpr bool operator==(const SecondDeltaPlan&) const = default;
};

using SecondDeltaResult = std::variant<SecondDeltaPlan, BinaryError>;

// Nonempty, equal-width little-endian slots and a positive interval.
[[nodiscard]] SecondDeltaResult plan_second_deltas(
    std::span<const std::byte> slots, std::size_t width, FrameOrder order,
    std::size_t interval) noexcept;

// All three written prefixes must be disjoint from one another and slots.
// Low bits come first. On failure no output is modified.
[[nodiscard]] SecondDeltaResult pack_second_deltas(
    std::span<const std::byte> slots, std::size_t width, FrameOrder order,
    std::size_t interval, std::span<std::byte> checkpoints,
    std::span<std::byte> signs, std::span<std::byte> magnitudes) noexcept;

// Supply exact input spans and two scratch slots and one output slot,
// mutually disjoint and separate from
// all inputs. Checks global dimensions and padding, then validates only
// the requested checkpoint path. Requires ordinal % interval steps.
// Scratch may change on failure. Output is committed only on success.
[[nodiscard]] BinaryError read_second_delta_at(
    std::span<const std::byte> checkpoints, std::span<const std::byte> signs,
    std::span<const std::byte> magnitudes, SecondDeltaPlan plan,
    std::size_t ordinal, std::size_t max_steps, std::span<std::byte> scratch,
    std::span<std::byte> output) noexcept;

// Process-local identities only. The typed plan retains all parameters.
enum class EncodingKind { packed_uint, frame, delta, second_delta, varint, zigzag_varint, prefix, front };
enum class EncodingContext { absent, frame_base, checkpoints_and_signs, prefix_records };

struct PackedUIntShape {
    std::size_t count;
    std::size_t bits;
    constexpr bool operator==(const PackedUIntShape&) const = default;
};

struct FrameShape {
    IntegerFramePlan plan;
    std::size_t width;
    FrameOrder order;
    constexpr bool operator==(const FrameShape&) const = default;
};

using EncodingParameters = std::variant<PackedUIntShape, FrameShape, IntegerDeltaPlan,
                                        SecondDeltaPlan, VarintPlan, PrefixPlan>;

struct EncodingLayout {
    EncodingKind kind;
    unsigned version;
    std::size_t count;
    std::size_t logical_bytes;
    std::size_t payload_bytes;
    EncodingContext context;
    std::size_t context_bytes;
    std::size_t sign_bytes;
    std::size_t stored_bytes;
    std::size_t scratch_bytes;
    constexpr bool operator==(const EncodingLayout&) const = default;
};

struct EncodingDescriptor {
    EncodingParameters parameters;
    EncodingLayout layout;
};

using EncodingResult = std::variant<EncodingDescriptor, BinaryError>;

// Checks shape and arithmetic only. Stored bytes include all required
// side buffers, excluding the descriptor, output and reader scratch.
[[nodiscard]] EncodingResult describe_encoding(const EncodingParameters& parameters) noexcept;

enum class EncodingOperation { estimate, encode, decode, validate, get, iterate };

enum class EncodingDomain { unsigned_integer, signed_integer, byte_strings };
enum class EncodingStage {
    bit_pack, subtract_base, difference, split_sign, zigzag, base128, anchor_prefix, previous_prefix
};

struct EncodingCapability {
    EncodingKind kind;
    unsigned version;
    std::span<const EncodingDomain> domains;
    std::size_t minimum_count;
    std::size_t parameter_index;  // EncodingParameters::index(), process-local
    EncodingContext context;
    std::span<const EncodingStage> stages;
    std::span<const EncodingOperation> operations;
    std::string_view framing;
    std::string_view canonical;
};

// Entries and their views have static lifetime. Unknown kinds return null.
[[nodiscard]] std::span<const EncodingCapability> encoding_registry() noexcept;
[[nodiscard]] const EncodingCapability* find_encoding(EncodingKind kind) noexcept;

struct EncodingLimits {
    std::size_t count;
    std::size_t logical_bytes;
    std::size_t stored_bytes;
    std::size_t scratch_bytes;
};

// Standalone operations only. Indexed access does not imply iteration.
[[nodiscard]] bool supports_encoding(EncodingKind kind, EncodingOperation operation) noexcept;

// Recompute the layout before checking operation and limits. Invalid
// metadata or unsupported operations return invalid_width. Limits apply
// to the entire shape and scratch for the selected operation.
[[nodiscard]] BinaryError check_encoding(const EncodingDescriptor& descriptor,
                                         EncodingOperation operation, EncodingLimits limits) noexcept;

// After check_encoding succeeds, require the concrete input domain,
// including the selected integer order. Mismatches return invalid_width.
[[nodiscard]] BinaryError check_encoding_for(const EncodingDescriptor& descriptor, EncodingDomain domain,
                                             EncodingOperation operation, EncodingLimits limits) noexcept;

// Physical memory only. Native metadata spans are borrowed and must
// remain stable for each call. No arrangement implies a logical type.
struct SmallInlineLayout {
    std::size_t capacity;
    std::span<const std::size_t> lengths;
};

struct SparseLayout {
    std::size_t count;
    std::size_t width;
    std::span<const std::size_t> ordinals;
};

struct TiledLayout {
    std::size_t rows;
    std::size_t columns;
    std::size_t tile_rows;
    std::size_t tile_columns;
    std::size_t width;
};

struct PhysicalDescriptor {
    std::variant<SmallInlineLayout, SparseLayout, TiledLayout> parameters;
    unsigned version = 1;
};

struct PhysicalSize {
    std::size_t count;
    std::size_t logical_bytes;
    std::size_t payload_bytes;
    std::size_t context_bytes;
    std::size_t stored_bytes;
    constexpr bool operator==(const PhysicalSize&) const = default;
};

struct PhysicalRange {
    bool stored;
    std::size_t offset;
    std::size_t length;
    constexpr bool operator==(const PhysicalRange&) const = default;
};

using PhysicalSizeResult = std::variant<PhysicalSize, BinaryError>;
using PhysicalRangeResult = std::variant<PhysicalRange, BinaryError>;

// Both calls validate the full metadata under the same limits. No scratch.
[[nodiscard]] PhysicalSizeResult measure_physical(PhysicalDescriptor descriptor,
                                                   EncodingLimits limits) noexcept;

// Requires the exact payload extent. A sparse gap returns {false, 0, 0}.
// Tiled ordinals are logical row-major indices.
[[nodiscard]] PhysicalRangeResult locate_physical(PhysicalDescriptor descriptor,
                                                   std::size_t payload_bytes, std::size_t ordinal,
                                                   EncodingLimits limits) noexcept;

// In-memory metadata for contiguous byte strings. Zero is a stored
// empty value. The caller supplies the exact payload extent.
struct WidthTableSpec {
    std::span<const std::size_t> widths;
    std::size_t payload_bytes;
    std::size_t max_width;
    std::size_t interval;
};

struct WidthTablePlan {
    std::size_t checkpoint_count;
    std::size_t context_bytes;  // Native widths plus checkpoints.
    std::size_t stored_bytes;   // Context plus payload.
    constexpr bool operator==(const WidthTablePlan&) const = default;
};

using WidthTableResult = std::variant<WidthTablePlan, BinaryError>;

[[nodiscard]] WidthTableResult plan_width_table(WidthTableSpec spec, EncodingLimits limits) noexcept;

// Write one exclusive byte prefix per block. The written prefix must
// be disjoint from widths. Failure leaves all output unchanged.
[[nodiscard]] WidthTableResult build_width_table(WidthTableSpec spec, EncodingLimits limits,
                                                 std::span<std::size_t> checkpoints) noexcept;

class WidthTableView {
public:
    // Validate exact metadata before replacing the current view. Both
    // borrowed arrays must remain alive and unchanged while in use.
    [[nodiscard]] BinaryError open(WidthTableSpec spec, std::span<const std::size_t> checkpoints,
                                   EncodingLimits limits) noexcept;

    // Sum exactly ordinal % interval preceding widths within one block.
    [[nodiscard]] PhysicalRangeResult locate(std::size_t ordinal, std::size_t max_steps) const noexcept;

private:
    std::span<const std::size_t> widths_;
    std::span<const std::size_t> checkpoints_;
    std::size_t interval_ = 1;
};

// Raw memory policies. Each payload contains all fixed slots followed
// by a contiguous tail. No native record is a serialized descriptor.
enum class OverflowPolicy { fixed, whole, chunked };
enum class CapacityKind { local, external, chunks };

struct CapacityPolicy {
    std::size_t capacity;
    OverflowPolicy overflow;
    std::size_t chunk_size = 0;
};

struct CapacityRecord {
    CapacityKind kind;
    std::size_t length;
    std::size_t offset;  // Tail-relative, zero for a local slot.
    constexpr bool operator==(const CapacityRecord&) const = default;
};

struct CapacityPlan {
    std::size_t count;
    std::size_t logical_bytes;
    std::size_t inline_bytes;
    std::size_t tail_bytes;
    std::size_t stored_bytes;  // Both regions plus native records.
    constexpr bool operator==(const CapacityPlan&) const = default;
};

struct CapacityTable {
    CapacityPolicy policy;
    std::span<const CapacityRecord> records;
    std::span<const std::byte> payload;
};

using CapacitySource = std::variant<std::span<const std::span<const std::byte>>, CapacityTable>;
using CapacityResult = std::variant<CapacityPlan, BinaryError>;
using CapacityView = std::variant<std::span<const std::byte>, BinaryError>;

// A table source requests relocation. Limits apply to each table.
// Input views must remain stable. Errors leave both outputs unchanged.
[[nodiscard]] CapacityResult plan_capacity(CapacitySource source, CapacityPolicy policy,
                                           EncodingLimits limits) noexcept;
[[nodiscard]] CapacityResult pack_capacity(CapacitySource source, CapacityPolicy policy,
                                           EncodingLimits limits, std::span<CapacityRecord> records,
                                           std::span<std::byte> payload) noexcept;

// All reads validate the entire table first. Returned views borrow the
// payload. Chunk indices are zero-based within a chunked external value.
[[nodiscard]] CapacityResult validate_capacity(CapacityTable table, EncodingLimits limits) noexcept;
[[nodiscard]] CapacityView read_capacity(CapacityTable table, std::size_t ordinal,
                                         EncodingLimits limits) noexcept;
[[nodiscard]] CapacityView read_capacity_chunk(CapacityTable table, std::size_t ordinal,
                                               std::size_t chunk, EncodingLimits limits) noexcept;

[[nodiscard]] constexpr BinaryError narrow_to_size(std::uint64_t value, std::size_t& out) noexcept {
    if constexpr (sizeof(std::size_t) < sizeof(std::uint64_t)) {
        if (value > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
            return BinaryError::integer_overflow;
        }
    }
    out = static_cast<std::size_t>(value);
    return BinaryError::none;
}

[[nodiscard]] constexpr std::size_t min_uint_width(std::uint64_t value) noexcept {
    return value == 0 ? 1 : (static_cast<std::size_t>(std::bit_width(value)) + 7) / 8;
}

[[nodiscard]] constexpr BinaryError checked_subspan(
    std::span<const std::byte> input, std::uint64_t offset, std::uint64_t length,
    std::span<const std::byte>& out) noexcept {
    std::uint64_t end = 0;
    if (checked_add(offset, length, end) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    std::size_t offset_size = 0;
    std::size_t length_size = 0;
    if (narrow_to_size(offset, offset_size) != BinaryError::none ||
        narrow_to_size(length, length_size) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    if (offset_size > input.size() || length_size > input.size() - offset_size) {
        return BinaryError::truncated_input;
    }
    out = input.subspan(offset_size, length_size);
    return BinaryError::none;
}

[[nodiscard]] constexpr BinaryError checked_subspan(
    std::span<std::byte> output, std::uint64_t offset, std::uint64_t length,
    std::span<std::byte>& out) noexcept {
    std::uint64_t end = 0;
    if (checked_add(offset, length, end) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    std::size_t offset_size = 0;
    std::size_t length_size = 0;
    if (narrow_to_size(offset, offset_size) != BinaryError::none ||
        narrow_to_size(length, length_size) != BinaryError::none) {
        return BinaryError::integer_overflow;
    }
    if (offset_size > output.size() || length_size > output.size() - offset_size) {
        return BinaryError::insufficient_output;
    }
    out = output.subspan(offset_size, length_size);
    return BinaryError::none;
}

// Narrow a nonempty little-endian unsigned magnitude. Zero extension is
// allowed. A failed conversion preserves the caller's output.
[[nodiscard]] BinaryError narrow_uint_le(
    std::span<const std::byte> magnitude, std::uint64_t& value) noexcept;

// Narrow a nonempty little-endian unsigned magnitude directly to host size_t.
[[nodiscard]] BinaryError narrow_uint_le_size(
    std::span<const std::byte> magnitude, std::size_t& value) noexcept;

// Both cursors borrow their buffers. A failed operation leaves the cursor
// and its output unchanged. A read view shares the input's lifetime.
class BinaryReader {
public:
    explicit BinaryReader(std::span<const std::byte> input, std::uint64_t origin = 0) noexcept
        : input_(input), origin_(origin) {}

    [[nodiscard]] std::size_t position() const noexcept { return position_; }
    [[nodiscard]] std::size_t size() const noexcept { return input_.size(); }
    [[nodiscard]] std::size_t remaining() const noexcept { return input_.size() - position_; }
    [[nodiscard]] bool at_end() const noexcept { return position_ == input_.size(); }
    [[nodiscard]] std::uint64_t origin() const noexcept { return origin_; }
    [[nodiscard]] std::span<const std::byte> bytes() const noexcept { return input_; }
    [[nodiscard]] BinaryError checked_absolute_position(std::uint64_t& out) const noexcept;
    [[nodiscard]] std::uint64_t absolute_position() const noexcept;

    [[nodiscard]] BinaryError seek(std::size_t offset) noexcept;
    [[nodiscard]] BinaryError skip(std::size_t count) noexcept;
    [[nodiscard]] BinaryError read_bytes(
        std::size_t count, std::span<const std::byte>& value) noexcept;

    // Reads an unsigned little-endian value in 1 to 8 bytes.
    [[nodiscard]] BinaryError read_uint_le(std::size_t width, std::uint64_t& value) noexcept;
    // Internal arbitrary-width magnitude. Its width must be positive.
    [[nodiscard]] BinaryError read_uint_magnitude(
        std::size_t width, std::span<const std::byte>& value) noexcept;

    // Bounded sub-cursor preserving absolute diagnostic origin.
    [[nodiscard]] BinaryError subreader(
        std::uint64_t offset, std::uint64_t length, BinaryReader& child) const noexcept;
    [[nodiscard]] BinaryError read_subreader(
        std::uint64_t length, BinaryReader& child) noexcept;

private:
    std::span<const std::byte> input_;
    std::uint64_t origin_ = 0;
    std::size_t position_ = 0;
};

class BinaryWriter {
public:
    explicit BinaryWriter(std::span<std::byte> output) noexcept : output_(output) {}

    [[nodiscard]] std::size_t position() const noexcept { return position_; }
    [[nodiscard]] std::size_t size() const noexcept { return output_.size(); }
    [[nodiscard]] std::size_t remaining() const noexcept { return output_.size() - position_; }
    [[nodiscard]] bool at_end() const noexcept { return position_ == output_.size(); }
    [[nodiscard]] std::span<std::byte> bytes() const noexcept { return output_; }

    [[nodiscard]] BinaryError seek(std::size_t offset) noexcept;
    [[nodiscard]] BinaryError write_bytes(std::span<const std::byte> value) noexcept;
    [[nodiscard]] BinaryError write_uint_le(std::size_t width, std::uint64_t value) noexcept;
    // Copy or zero-extend an arbitrary-width magnitude without truncating bits.
    [[nodiscard]] BinaryError write_uint_magnitude(
        std::size_t width, std::span<const std::byte> value) noexcept;

    [[nodiscard]] BinaryError subwriter(
        std::uint64_t offset, std::uint64_t length, BinaryWriter& child) noexcept;

private:
    std::span<std::byte> output_;
    std::size_t position_ = 0;
};

}  // namespace ddm
