// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>

namespace ddm {

class DocumentReader;
enum class ValueType;

// The view retains the backing storage, including when copied or sliced.
class ByteView {
public:
    ByteView(const ByteView&) noexcept = default;
    ByteView& operator=(const ByteView&) noexcept = default;
    ByteView(ByteView&& other) noexcept
        : owner_(std::move(other.owner_)), bytes_(std::exchange(other.bytes_, {})) {}
    ByteView& operator=(ByteView&& other) noexcept {
        if (this != &other) {
            owner_ = std::move(other.owner_);
            bytes_ = std::exchange(other.bytes_, {});
        }
        return *this;
    }

    // The span is valid while a view retains its backing storage.
    [[nodiscard]] std::span<const std::byte> bytes() const & noexcept { return bytes_; }
    std::span<const std::byte> bytes() const && = delete;
    [[nodiscard]] std::size_t size() const noexcept { return bytes_.size(); }
    [[nodiscard]] std::optional<ByteView> subview(std::size_t offset, std::size_t length) const noexcept;

    // Decode widths 1–8 in either byte order of the host, including widths
    // without a native counterpart. Wider values remain available as bytes.
    [[nodiscard]] std::optional<std::uint64_t> read_uint_le(std::size_t offset, std::size_t width) const noexcept;

private:
    friend class LazyReader;
    friend class MemorySource;
    friend class DocumentReader;
    ByteView(std::shared_ptr<const void> owner, std::span<const std::byte> bytes) noexcept
        : owner_(std::move(owner)), bytes_(bytes) {}

    std::shared_ptr<const void> owner_;
    std::span<const std::byte> bytes_;
};

struct FieldValueView {
    ValueType type;
    ByteView payload;
};

// Non-owning slice referencing encoded bytes within a parent value, view, or buffer.
struct BorrowedFieldValue {
    ValueType type;
    std::span<const std::byte> bytes{};
};

struct BorrowedMapEntry {
    BorrowedFieldValue key;
    BorrowedFieldValue value;
};

struct CompositeNodeView {
    std::size_t depth = 0;
    ValueType container_type;
    std::uint64_t index = 0;
    std::optional<std::uint64_t> field_id{};
    bool is_map_key = false;
    BorrowedFieldValue value{};
};

// A contiguous fixed-width sequence of encoded elements. Its storage and
// bounds are checked on construction. Raw element bytes retain their encoding.
class FixedSequenceView {
public:
    [[nodiscard]] ValueType type() const noexcept { return type_; }
    [[nodiscard]] std::size_t width() const noexcept { return width_; }
    [[nodiscard]] std::size_t size() const noexcept { return payload_.size() / width_; }
    [[nodiscard]] ByteView payload() const noexcept { return payload_; }
    [[nodiscard]] std::optional<ByteView> at(std::size_t index) const noexcept;

    // Decode by value. C++20 does not establish native object lifetimes in
    // mapped file bytes, even when the byte order, width and alignment match.
    [[nodiscard]] std::optional<std::uint64_t> unsigned_at(std::size_t index) const noexcept;
    [[nodiscard]] std::optional<std::int64_t> signed_at(std::size_t index) const noexcept;
    [[nodiscard]] std::optional<float> float32_at(std::size_t index) const noexcept;
    [[nodiscard]] std::optional<double> float64_at(std::size_t index) const noexcept;

private:
    friend class DocumentReader;
    FixedSequenceView(ValueType type, std::size_t width, ByteView payload) noexcept
        : type_(type), width_(width), payload_(std::move(payload)) {}

    ValueType type_;
    std::size_t width_;
    ByteView payload_;
};

}  // namespace ddm
