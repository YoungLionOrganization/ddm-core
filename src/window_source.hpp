// SPDX-License-Identifier: LGPL-3.0-only
#pragma once

#include "ddm/document.hpp"
#include "error_boundary.hpp"

#include <algorithm>
#include <cerrno>
#include <mutex>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ddm::detail {

// One open file identity for both mapping and fallback. The cache holds
// only the most recent window. Every slice pins its own lease.
class WindowSource {
    struct Window {
        OperationContext::RetainedLease charge;
        std::uint64_t start;
        std::span<const std::byte> bytes{};
        ~Window() {
            if (bytes.empty()) return;
#ifdef _WIN32
            UnmapViewOfFile(bytes.data());
#else
            munmap(const_cast<std::byte*>(bytes.data()), bytes.size());
#endif
        }
    };

    mutable std::mutex mutex_;
    std::shared_ptr<Window> current_;
    std::size_t width_ = 0;
    std::uint64_t size_ = 0;
#ifdef _WIN32
    HANDLE file_ = INVALID_HANDLE_VALUE;
    HANDLE mapping_ = nullptr;
#else
    int file_ = -1;
#endif

public:
    ~WindowSource() {
#ifdef _WIN32
        if (mapping_) CloseHandle(mapping_);
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
#else
        if (file_ >= 0) close(file_);
#endif
    }

    bool open(const std::filesystem::path& path, std::size_t requested) {
#ifdef _WIN32
        file_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        LARGE_INTEGER length{};
        if (file_ == INVALID_HANDLE_VALUE || !GetFileSizeEx(file_, &length) || length.QuadPart < 0) return false;
        size_ = static_cast<std::uint64_t>(length.QuadPart);
        SYSTEM_INFO info{};
        GetSystemInfo(&info);
        const auto unit = info.dwAllocationGranularity;
#else
        file_ = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        struct stat status {};
        if (file_ < 0 || fstat(file_, &status) || !S_ISREG(status.st_mode) || status.st_size < 0) return false;
        size_ = static_cast<std::uint64_t>(status.st_size);
        const auto page = sysconf(_SC_PAGESIZE);
        if (page <= 0) return true;
        const auto unit = static_cast<std::size_t>(page);
#endif
        width_ = std::min(requested, static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()));
        width_ -= width_ % unit;
        return true;
    }

    std::uint64_t size() const noexcept { return size_; }
    bool mapped() const {
        std::lock_guard lock(mutex_);
        return static_cast<bool>(current_);
    }

#ifndef DDM_DISABLE_MMAP
    // Caller checks the absolute extent before entry.
    std::optional<std::span<const std::byte>> view(std::uint64_t offset, std::size_t count,
            const ReadLimits& limits, std::shared_ptr<const void>& owner) {
        std::lock_guard lock(mutex_);
        if (!width_ || !count || count > width_ - offset % width_) return {};
        const auto start = offset - offset % width_;
        if (!current_ || current_->start != start) {
            current_.reset();
            const auto length = static_cast<std::size_t>(std::min<std::uint64_t>(width_, size_ - start));
            auto [status, lease] = OperationContext::RetainedLease::acquire(limits.context, length);
            if (status == OperationStatus::resource_limit) return {};
            require_status(status, offset);
            auto next = std::make_shared<Window>();
#ifdef _WIN32
            if (!mapping_) mapping_ = CreateFileMappingW(file_, nullptr, PAGE_READONLY, 0, 0, nullptr);
            auto* address = mapping_ ? MapViewOfFile(mapping_, FILE_MAP_READ, static_cast<DWORD>(start >> 32),
                                                     static_cast<DWORD>(start), length) : nullptr;
            if (!address) {
#else
            auto* address = mmap(nullptr, length, PROT_READ, MAP_PRIVATE, file_, static_cast<off_t>(start));
            if (address == MAP_FAILED) {
#endif
                width_ = 0;
                return {};
            }
            next->charge = std::move(lease);
            next->start = start;
            next->bytes = {static_cast<const std::byte*>(address), length};
            current_ = std::move(next);
        }
        owner = current_;
        return current_->bytes.subspan(static_cast<std::size_t>(offset - start), count);
    }

#endif
    void read(std::uint64_t offset, std::span<std::byte> out, const ReadLimits& limits) {
#ifndef DDM_DISABLE_MMAP
        std::shared_ptr<const void> owner;
        if (auto direct = view(offset, out.size(), limits, owner)) {
            std::ranges::copy(*direct, out.begin());
            return;
        }
#endif
        if (limits.trace_read) limits.trace_read(offset, out.size());
        std::lock_guard lock(mutex_);
        while (!out.empty()) {
            context_checkpoint(limits.context, offset);
            const auto amount = std::min<std::size_t>(65536, out.size());
#ifdef _WIN32
            LARGE_INTEGER position{};
            position.QuadPart = static_cast<LONGLONG>(offset);
            DWORD got = 0;
            if (!SetFilePointerEx(file_, position, nullptr, FILE_BEGIN) ||
                !ReadFile(file_, out.data(), static_cast<DWORD>(amount), &got, nullptr) || !got) {
#else
            const auto got = pread(file_, out.data(), amount, static_cast<off_t>(offset));
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) {
#endif
                throw DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
            }
            offset += static_cast<std::size_t>(got);
            out = out.subspan(static_cast<std::size_t>(got));
        }
    }
};

}  // namespace ddm::detail
