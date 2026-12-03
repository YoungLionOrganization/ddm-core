// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace ddm {

enum class BinaryError {
    none,
    truncated_input,
    insufficient_output,
    invalid_width,
    integer_overflow,
};

// Both cursors borrow their buffers. A failed operation leaves the cursor
// and its output unchanged. A read view shares the input's lifetime.
class BinaryReader {
public:
    explicit BinaryReader(std::span<const std::byte> input) noexcept : input_(input) {}

    [[nodiscard]] std::size_t position() const noexcept { return position_; }
    [[nodiscard]] BinaryError read_bytes(
        std::size_t count, std::span<const std::byte>& value) noexcept;

    // Reads an unsigned little-endian value in 1 to 8 bytes.
    [[nodiscard]] BinaryError read_uint_le(std::size_t width, std::uint64_t& value) noexcept;

private:
    std::span<const std::byte> input_;
    std::size_t position_ = 0;
};

class BinaryWriter {
public:
    explicit BinaryWriter(std::span<std::byte> output) noexcept : output_(output) {}

    [[nodiscard]] std::size_t position() const noexcept { return position_; }
    [[nodiscard]] BinaryError write_bytes(std::span<const std::byte> value) noexcept;
    [[nodiscard]] BinaryError write_uint_le(std::size_t width, std::uint64_t value) noexcept;

private:
    std::span<std::byte> output_;
    std::size_t position_ = 0;
};

}  // namespace ddm
