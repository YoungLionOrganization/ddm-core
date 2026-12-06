// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "ddm/document.hpp"

#include <algorithm>
#include <istream>
#include <limits>
#include <ostream>

namespace ddm::detail {

inline constexpr auto max_stream_offset = std::numeric_limits<std::uint64_t>::max();
inline constexpr auto max_stream_transfer =
    static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max());

// Sequential adapters share checked counts and preserve the caller's
// logical offset on failure. They never own or flush the stream.
inline std::optional<DocumentError> read_exact(
    std::istream& input, std::uint64_t offset, std::span<std::byte> bytes) {
    if (bytes.size() > max_stream_transfer || bytes.size() > max_stream_offset - offset) {
        return DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt};
    }
    if (bytes.empty()) {
        return std::nullopt;
    }
    try {
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    } catch (...) {
        if (input.bad() || !input.eof()) {
            return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
        }
    }
    if (!input) {
        const auto code = input.eof() && !input.bad() ? DocumentErrorCode::truncated_input
                                                    : DocumentErrorCode::io_error;
        return DocumentError{code, offset + static_cast<std::uint64_t>(input.gcount()), std::nullopt};
    }
    return std::nullopt;
}

inline std::optional<DocumentError> write_exact(
    std::ostream& output, std::uint64_t offset, std::span<const std::byte> bytes) {
    if (bytes.size() > max_stream_offset - offset) {
        return DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt};
    }
    while (!bytes.empty()) {
        const auto count = static_cast<std::size_t>(std::min<std::uintmax_t>(bytes.size(), max_stream_transfer));
        try {
            if (output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(count))) {
                bytes = bytes.subspan(count);
                offset += count;
                continue;
            }
        } catch (...) {
            return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
        }
        return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
    }
    return std::nullopt;
}

inline std::optional<DocumentError> read_exact_at(
    std::istream& input, std::uint64_t offset, std::span<std::byte> bytes) {
    if (offset > static_cast<std::uintmax_t>(std::numeric_limits<std::streamoff>::max()) ||
        bytes.size() > max_stream_transfer || bytes.size() > max_stream_offset - offset) {
        return DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt};
    }
    try {
        input.clear();
        if (input.seekg(static_cast<std::streamoff>(offset))) {
            return read_exact(input, offset, bytes);
        }
    } catch (...) {
        return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
    }
    return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
}

}  // namespace ddm::detail
