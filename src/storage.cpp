// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/storage.hpp"

#include <cstdio>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <random>
#else
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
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
struct DirectoryHandle {
    int fd;
    ~DirectoryHandle() {
        if (fd >= 0) {
            close(fd);
        }
    }
};

bool sync_file(int fd) {
    int status;
    do {
        status = fsync(fd);
    } while (status < 0 && errno == EINTR);
    return status == 0;
}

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
    const bool flushed = sync_file(file);
    const auto closed = close(file);
    return flushed && closed == 0 ? std::nullopt : std::optional{io_error(offset)};
}
#endif

}  // namespace

namespace {

std::optional<DocumentError> publish_impl(const std::filesystem::path& target,
                                          std::span<const std::byte> bytes,
                                          ReadLimits limits, bool replace, bool durable = false) {
    if (target.filename().empty()) {
        return io_error();
    }
    const auto directory = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
#ifdef _WIN32
    if (durable) {
        return DocumentError{DocumentErrorCode::unsupported_feature, 0, std::nullopt};
    }
#else
    const DirectoryHandle directory_handle{
        durable ? ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1,
    };
    if (durable && directory_handle.fd < 0) {
        return io_error();
    }
#endif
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
    const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!MoveFileExW(temp.path.c_str(), target.c_str(), flags)) {
        const auto failure = GetLastError();
        if (!replace && (failure == ERROR_FILE_EXISTS || failure == ERROR_ALREADY_EXISTS)) {
            return DocumentError{DocumentErrorCode::destination_exists, 0, std::nullopt};
        }
        return io_error();
    }
    temp.path.clear();
    return std::nullopt;
#else
    if (!replace) {
        if (::link(temp.path.c_str(), target.c_str()) != 0) {
            if (errno == EEXIST) {
                return DocumentError{DocumentErrorCode::destination_exists, 0, std::nullopt};
            }
            return io_error();
        }
        // Remove the staging name before syncing a durable directory.
        // If unlink fails the scope guard will make a second cleanup attempt.
        if (::unlink(temp.path.c_str()) == 0) {
            temp.path.clear();
        }
    } else {
        if (std::rename(temp.path.c_str(), target.c_str()) != 0) {
            return io_error();
        }
        temp.path.clear();
    }
    if (durable && !sync_file(directory_handle.fd)) {
        return DocumentError{DocumentErrorCode::durability_uncertain, 0, std::nullopt};
    }
    return std::nullopt;
#endif
}

}  // namespace

std::optional<DocumentError> publish_document(const std::filesystem::path& target,
                                              std::span<const std::byte> bytes,
                                              ReadLimits limits) {
    return publish_impl(target, bytes, limits, true);
}

std::optional<DocumentError> publish_snapshot(const std::filesystem::path& target,
                                              std::span<const std::byte> bytes,
                                              ReadLimits limits) {
    return publish_impl(target, bytes, limits, false);
}

std::optional<DocumentError> publish_durable_document(const std::filesystem::path& target,
                                                      std::span<const std::byte> bytes,
                                                      ReadLimits limits) {
    return publish_impl(target, bytes, std::move(limits), true, true);
}

std::optional<DocumentError> publish_durable_snapshot(const std::filesystem::path& target,
                                                      std::span<const std::byte> bytes,
                                                      ReadLimits limits) {
    return publish_impl(target, bytes, std::move(limits), false, true);
}

namespace {

DocumentResult<std::vector<std::byte>> reconstruct_snapshot(
    std::span<const std::byte> base, const Sha256Digest& expected_base,
    std::span<const DeltaEdit> edits, std::size_t max_output_bytes, const ReadLimits& limits) {
    const auto digest = sha256(base);
    if (const auto* error = std::get_if<TransformError>(&digest)) {
        return *error == TransformError::provider_unavailable
            ? DocumentError{DocumentErrorCode::provider_unavailable, 0, std::nullopt} : io_error();
    }
    if (std::get<Sha256Digest>(digest) != expected_base) {
        return DocumentError{DocumentErrorCode::integrity_failure, 0, std::nullopt};
    }
    const auto opened = DocumentReader::open_memory(base, limits);
    if (const auto* error = std::get_if<DocumentError>(&opened)) {
        return *error;
    }
    if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
        return *error;
    }
    std::vector<std::byte> output;
    const auto append = [&](std::span<const std::byte> bytes) {
        if (bytes.size() > max_output_bytes - output.size() ||
            bytes.size() > output.max_size() - output.size()) {
            return false;
        }
        output.insert(output.end(), bytes.begin(), bytes.end());
        return true;
    };
    std::size_t cursor = 0;
    for (const auto& edit : edits) {
        if (edit.offset < cursor || edit.offset > base.size() ||
            edit.remove_bytes > base.size() - edit.offset) {
            return DocumentError{DocumentErrorCode::invalid_structure, edit.offset, std::nullopt};
        }
        const auto start = static_cast<std::size_t>(edit.offset);
        if (!append(base.subspan(cursor, start - cursor)) || !append(edit.inserted)) {
            return DocumentError{DocumentErrorCode::resource_limit, edit.offset, std::nullopt};
        }
        cursor = start + static_cast<std::size_t>(edit.remove_bytes);
    }
    if (!append(base.subspan(cursor))) {
        return DocumentError{DocumentErrorCode::resource_limit, cursor, std::nullopt};
    }
    return output;
}

}  // namespace

std::optional<DocumentError> apply_snapshot_delta(
    std::span<const std::byte> base, const Sha256Digest& expected_base,
    std::span<const DeltaEdit> edits, const std::filesystem::path& target,
    std::size_t max_output_bytes, ReadLimits limits) {
    auto output = reconstruct_snapshot(base, expected_base, edits, max_output_bytes, limits);
    if (const auto* error = std::get_if<DocumentError>(&output)) {
        return *error;
    }
    return publish_snapshot(target, std::get<std::vector<std::byte>>(output), limits);
}

DocumentResult<std::vector<std::byte>> reconstruct_delta_document(
    std::span<const std::byte> base, const DocumentReader& delta,
    std::size_t max_output_bytes, ReadLimits limits) {
    const auto info = delta.delta_info();
    if (!info || info->base_bytes != base.size()) {
        return DocumentError{DocumentErrorCode::invalid_structure, 0, std::nullopt};
    }
    const auto count = delta.info().entry_count;
    if (info->target_bytes > max_output_bytes || count > limits.max_fields) {
        return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
    }
    std::vector<StoredDeltaEdit> stored;
    for (std::uint64_t i = 0; i < count; ++i) {
        auto edit = delta.delta_edit(i);
        if (const auto* error = std::get_if<DocumentError>(&edit)) {
            return *error;
        }
        auto& entry = std::get<std::optional<StoredDeltaEdit>>(edit).value();
        if (entry.inserted.size() > limits.max_value_bytes) {
            return DocumentError{DocumentErrorCode::resource_limit, entry.offset, std::nullopt};
        }
        stored.push_back(std::move(entry));
    }
    std::vector<DeltaEdit> edits;
    edits.reserve(stored.size());
    for (const auto& edit : stored) {
        edits.push_back(DeltaEdit{edit.offset, edit.remove_bytes, edit.inserted});
    }
    auto output = reconstruct_snapshot(base, info->base_digest, edits, max_output_bytes, limits);
    if (const auto* error = std::get_if<DocumentError>(&output)) {
        return *error;
    }
    const auto& bytes = std::get<std::vector<std::byte>>(output);
    const auto digest = sha256(bytes);
    const auto* target_digest = std::get_if<Sha256Digest>(&digest);
    if (bytes.size() != info->target_bytes || !target_digest || *target_digest != info->target_digest) {
        return DocumentError{DocumentErrorCode::integrity_failure, 0, std::nullopt};
    }
    const auto document = DocumentReader::open_memory(bytes, limits);
    if (const auto* error = std::get_if<DocumentError>(&document)) {
        return *error;
    }
    if (const auto error = std::get<DocumentReader>(document).validate_all()) {
        return *error;
    }
    return output;
}

std::optional<DocumentError> apply_delta_document(
    std::span<const std::byte> base, const DocumentReader& delta, const std::filesystem::path& target,
    std::size_t max_output_bytes, ReadLimits limits) {
    const auto reconstructed = reconstruct_delta_document(base, delta, max_output_bytes, limits);
    if (const auto* error = std::get_if<DocumentError>(&reconstructed)) {
        return *error;
    }
    return publish_snapshot(target, std::get<std::vector<std::byte>>(reconstructed), limits);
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
