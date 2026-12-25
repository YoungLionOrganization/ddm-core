// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/binary.hpp"
#include "ddm/document.hpp"

#include <algorithm>
#include <array>
#include <istream>
#include <limits>
#include <new>
#include <ostream>

namespace ddm::detail {

inline constexpr auto max_stream_offset = std::numeric_limits<std::uint64_t>::max();
inline constexpr auto max_stream_transfer =
    static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max());
inline constexpr auto max_stream_seek =
    static_cast<std::uintmax_t>(std::numeric_limits<std::streamoff>::max());

struct StreamTransferResult {
    std::optional<DocumentError> error;
    std::uint64_t transferred = 0;
};

// Sequential adapters share checked counts, report partial external I/O bytes,
// and preserve the caller's logical offset on failure.
inline StreamTransferResult read_exact_checked(
    std::istream& input, std::uint64_t offset, std::span<std::byte> bytes) {
    std::uint64_t end = 0;
    if (bytes.size() > max_stream_transfer ||
        checked_add<std::uint64_t>(offset, static_cast<std::uint64_t>(bytes.size()), end) != BinaryError::none) {
        return {DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt}, 0};
    }
    if (bytes.empty()) {
        return {std::nullopt, 0};
    }
    try {
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    } catch (const std::bad_alloc&) {
        const auto count = input.gcount() > 0 ? static_cast<std::uint64_t>(input.gcount()) : std::uint64_t{0};
        return {DocumentError{DocumentErrorCode::resource_limit, offset + count, std::nullopt}, count};
    } catch (...) {
        const auto count = input.gcount() > 0 ? static_cast<std::uint64_t>(input.gcount()) : std::uint64_t{0};
        if (input.bad() || !input.eof()) {
            return {DocumentError{DocumentErrorCode::io_error, offset + count, std::nullopt}, count};
        }
    }
    const auto count = input.gcount() > 0 ? static_cast<std::uint64_t>(input.gcount()) : std::uint64_t{0};
    if (!input) {
        const auto code = input.eof() && !input.bad() ? DocumentErrorCode::truncated_input
                                                      : DocumentErrorCode::io_error;
        return {DocumentError{code, offset + count, std::nullopt}, count};
    }
    return {std::nullopt, static_cast<std::uint64_t>(bytes.size())};
}

inline StreamTransferResult write_exact_checked(
    std::ostream& output, std::uint64_t offset, std::span<const std::byte> bytes) {
    std::uint64_t end = 0;
    if (checked_add<std::uint64_t>(offset, static_cast<std::uint64_t>(bytes.size()), end) != BinaryError::none) {
        return {DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt}, 0};
    }
    std::uint64_t written = 0;
    while (!bytes.empty()) {
        const auto count = static_cast<std::size_t>(std::min<std::uintmax_t>(bytes.size(), max_stream_transfer));
        try {
            if (output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(count))) {
                bytes = bytes.subspan(count);
                offset += count;
                written += count;
                continue;
            }
        } catch (const std::bad_alloc&) {
            return {DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt}, written};
        } catch (...) {
            return {DocumentError{DocumentErrorCode::io_error, offset, std::nullopt}, written};
        }
        return {DocumentError{DocumentErrorCode::io_error, offset, std::nullopt}, written};
    }
    return {std::nullopt, written};
}

inline std::optional<DocumentError> read_exact(
    std::istream& input, std::uint64_t offset, std::span<std::byte> bytes) {
    return read_exact_checked(input, offset, bytes).error;
}

inline std::optional<DocumentError> write_exact(
    std::ostream& output, std::uint64_t offset, std::span<const std::byte> bytes) {
    return write_exact_checked(output, offset, bytes).error;
}

inline std::optional<DocumentError> read_exact_at(
    std::istream& input, std::uint64_t offset, std::span<std::byte> bytes) {
    std::uint64_t end = 0;
    if (offset > max_stream_seek || bytes.size() > max_stream_transfer ||
        checked_add<std::uint64_t>(offset, static_cast<std::uint64_t>(bytes.size()), end) != BinaryError::none) {
        return DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt};
    }
    try {
        input.clear();
        if (input.seekg(static_cast<std::streamoff>(offset))) {
            return read_exact(input, offset, bytes);
        }
    } catch (const std::bad_alloc&) {
        return DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt};
    } catch (...) {
        return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
    }
    return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
}

class StreamReadCursor {
public:
    explicit StreamReadCursor(std::istream& input, std::uint64_t origin = 0) noexcept
        : input_(input), position_(origin) {}

    [[nodiscard]] std::uint64_t position() const noexcept { return position_; }
    [[nodiscard]] std::uint64_t last_transferred() const noexcept { return last_transferred_; }

    [[nodiscard]] std::optional<DocumentError> seek(std::uint64_t offset) {
        last_transferred_ = 0;
        if (offset > max_stream_seek) {
            return DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt};
        }
        try {
            input_.clear();
            if (!input_.seekg(static_cast<std::streamoff>(offset))) {
                return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
            }
        } catch (const std::bad_alloc&) {
            return DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt};
        } catch (...) {
            return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
        }
        position_ = offset;
        return std::nullopt;
    }

    [[nodiscard]] std::optional<DocumentError> read_bytes(std::span<std::byte> bytes) {
        const auto result = read_exact_checked(input_, position_, bytes);
        last_transferred_ = result.transferred;
        if (result.error) {
            return result.error;
        }
        position_ += bytes.size();
        return std::nullopt;
    }

    [[nodiscard]] std::optional<DocumentError> read_uint_le(std::size_t width, std::uint64_t& value) {
        last_transferred_ = 0;
        if (width == 0 || width > 8) {
            return DocumentError{DocumentErrorCode::invalid_width, position_, std::nullopt};
        }
        std::array<std::byte, 8> storage{};
        const auto bytes = std::span{storage}.first(width);
        if (const auto error = read_bytes(bytes)) {
            return error;
        }
        std::uint64_t decoded = 0;
        BinaryReader reader(bytes);
        if (reader.read_uint_le(width, decoded) != BinaryError::none) {
            return DocumentError{DocumentErrorCode::invalid_width, position_, std::nullopt};
        }
        value = decoded;
        return std::nullopt;
    }

private:
    std::istream& input_;
    std::uint64_t position_ = 0;
    std::uint64_t last_transferred_ = 0;
};

class StreamWriteCursor {
public:
    explicit StreamWriteCursor(std::ostream& output, std::uint64_t origin = 0) noexcept
        : output_(output), position_(origin) {}

    [[nodiscard]] std::uint64_t position() const noexcept { return position_; }
    [[nodiscard]] std::uint64_t last_transferred() const noexcept { return last_transferred_; }

    [[nodiscard]] std::optional<DocumentError> seek(std::uint64_t offset) {
        last_transferred_ = 0;
        if (offset > max_stream_seek) {
            return DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt};
        }
        try {
            output_.clear();
            if (!output_.seekp(static_cast<std::streamoff>(offset))) {
                return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
            }
        } catch (const std::bad_alloc&) {
            return DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt};
        } catch (...) {
            return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
        }
        position_ = offset;
        return std::nullopt;
    }

    [[nodiscard]] std::optional<DocumentError> write_bytes(std::span<const std::byte> bytes) {
        const auto result = write_exact_checked(output_, position_, bytes);
        last_transferred_ = result.transferred;
        if (result.error) {
            return result.error;
        }
        position_ += bytes.size();
        return std::nullopt;
    }

    [[nodiscard]] std::optional<DocumentError> write_uint_le(std::size_t width, std::uint64_t value) {
        last_transferred_ = 0;
        if (width == 0 || width > 8) {
            return DocumentError{DocumentErrorCode::invalid_width, position_, std::nullopt};
        }
        std::array<std::byte, 8> storage{};
        BinaryWriter writer(storage);
        if (writer.write_uint_le(width, value) != BinaryError::none) {
            return DocumentError{DocumentErrorCode::invalid_width, position_, std::nullopt};
        }
        return write_bytes(std::span{storage}.first(width));
    }

private:
    std::ostream& output_;
    std::uint64_t position_ = 0;
    std::uint64_t last_transferred_ = 0;
};

}  // namespace ddm::detail
