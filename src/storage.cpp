// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/storage.hpp"

#include <cstdio>
#include <fstream>
#include <limits>
#include <system_error>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <random>
#else
#include <cerrno>
#include <cstdlib>
#include <unistd.h>
#include <algorithm>
#endif

namespace ddm {
namespace {

struct TemporaryFile {
    std::filesystem::path path;
    ~TemporaryFile() {
        if (!path.empty()) {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
    }
};

DocumentError io_error(std::uint64_t offset = 0) {
    return {DocumentErrorCode::io_error, offset, std::nullopt};
}

#ifdef _WIN32
std::optional<DocumentError> write_temp(const std::filesystem::path& directory,
                                       std::span<const std::byte> bytes, TemporaryFile& temp) {
    std::random_device random;
    HANDLE file = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 64; ++i) {
        auto path = directory / (L".ddm-" + std::to_wstring(random()) + L".tmp");
        file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            temp.path = std::move(path);
            break;
        }
        const auto error = GetLastError();
        if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS) {
            return io_error();
        }
    }
    if (file == INVALID_HANDLE_VALUE) {
        return io_error();
    }
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        constexpr DWORD chunk_size = 1024 * 1024;
        const auto count = static_cast<DWORD>(std::min<std::size_t>(chunk_size, bytes.size() - offset));
        DWORD written = 0;
        if (!WriteFile(file, bytes.data() + offset, count, &written, nullptr) || written == 0) {
            CloseHandle(file);
            return io_error(offset);
        }
        offset += written;
    }
    const bool flushed = FlushFileBuffers(file) != 0;
    const bool closed = CloseHandle(file) != 0;
    return flushed && closed ? std::nullopt : std::optional{io_error(offset)};
}
#else
std::optional<DocumentError> write_temp(const std::filesystem::path& directory,
                                       std::span<const std::byte> bytes, TemporaryFile& temp) {
    auto pattern = (directory / ".ddm-XXXXXX").native();
    const auto file = mkstemp(pattern.data());
    if (file < 0) {
        return io_error();
    }
    temp.path = std::move(pattern);
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto count = std::min(bytes.size() - offset,
                                    static_cast<std::size_t>(std::numeric_limits<ssize_t>::max()));
        const auto written = write(file, bytes.data() + offset, count);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            close(file);
            return io_error(offset);
        }
        offset += static_cast<std::size_t>(written);
    }
    int flushed;
    do {
        flushed = fsync(file);
    } while (flushed < 0 && errno == EINTR);
    const auto closed = close(file);
    return flushed == 0 && closed == 0 ? std::nullopt : std::optional{io_error(offset)};
}
#endif

}  // namespace

std::optional<DocumentError> publish_document(const std::filesystem::path& target,
                                              std::span<const std::byte> bytes,
                                              ReadLimits limits) {
    if (target.filename().empty()) {
        return io_error();
    }
    const auto directory = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
    TemporaryFile temp;
    if (const auto error = write_temp(directory, bytes, temp)) {
        return error;
    }
    {
        const auto opened = DocumentReader::open_file(temp.path, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
            return error;
        }
    }
#ifdef _WIN32
    if (!MoveFileExW(temp.path.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return io_error();
    }
#else
    if (std::rename(temp.path.c_str(), target.c_str()) != 0) {
        return io_error();
    }
#endif
    temp.path.clear();
    return std::nullopt;
}

std::optional<DocumentError> upgrade_document_file(const std::filesystem::path& source,
                                                   const std::filesystem::path& target,
                                                   std::size_t max_file_bytes,
                                                   ReadLimits limits) {
    std::vector<std::byte> bytes;
    {
        std::ifstream input(source, std::ios::binary | std::ios::ate);
        const auto end = input.tellg();
        if (end < 0) {
            return io_error();
        }
        const auto size = static_cast<std::uint64_t>(end);
        if (size > max_file_bytes || size > bytes.max_size() ||
            size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
            return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
        }
        bytes.resize(static_cast<std::size_t>(size));
        if (!input.seekg(0) ||
            (!bytes.empty() && !input.read(reinterpret_cast<char*>(bytes.data()),
                                          static_cast<std::streamsize>(bytes.size())))) {
            return io_error();
        }
    }
    const auto opened = DocumentReader::open_memory(bytes, limits);
    if (const auto* error = std::get_if<DocumentError>(&opened)) {
        return *error;
    }
    if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
        return error;
    }
    bytes[5] = std::byte{1};
    return publish_document(target, bytes, limits);
}

}  // namespace ddm
