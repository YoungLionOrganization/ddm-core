// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/mapped_edit.hpp"
#include "ddm/storage.hpp"
#include "error_boundary.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <new>

#if !defined(DDM_DISABLE_MMAP) && defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif !defined(_WIN32)
#include <sys/file.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace ddm {
namespace {

using Code = DocumentErrorCode;

DocumentError failure(Code code) {
    return {code, 0, std::nullopt};
}

#if !defined(DDM_DISABLE_MMAP)
std::shared_ptr<void> map_private(const std::filesystem::path& path, std::size_t size) {
    if (size == 0 || size > static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max())) {
        return {};
    }
#ifdef _WIN32
    const auto file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return {};
    }
    const auto mapping = CreateFileMappingW(file, nullptr, PAGE_WRITECOPY, 0, 0, nullptr);
    CloseHandle(file);
    if (mapping == nullptr) {
        return {};
    }
    const auto address = MapViewOfFile(mapping, FILE_MAP_COPY, 0, 0, size);
    CloseHandle(mapping);
    return address ? std::shared_ptr<void>(address, [](void* ptr) { UnmapViewOfFile(ptr); })
                   : std::shared_ptr<void>{};
#else
    const auto file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (file < 0) {
        return {};
    }
    const auto address = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE, file, 0);
    close(file);
    return address != MAP_FAILED ? std::shared_ptr<void>(address, [size](void* ptr) { munmap(ptr, size); })
                                 : std::shared_ptr<void>{};
#endif
}
#endif

}  // namespace


#ifndef _WIN32
namespace {
// Cooperative publication only. The controlled directory remains stable
// through validation, comparison, rename and (if requested) directory sync.
struct DirectoryLock {
    int fd = -1;
    explicit DirectoryLock(const std::filesystem::path& target) {
        fd = ::open(target.has_parent_path() ? target.parent_path().c_str() : ".",
                    O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd < 0) throw failure(Code::io_error);
        if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
            const auto code = errno == EWOULDBLOCK ? Code::conflict : Code::unsupported_feature;
            close(fd);
            throw failure(code);
        }
    }
    ~DirectoryLock() { close(fd); }
};
}  // namespace
#endif

struct MappedEdit::Snapshot {
#ifndef _WIN32
    int fd = -1;
    struct stat original {};
    OperationContext::AllocationLease lease;
    OperationContext::RetainedLease retained;
    std::vector<std::byte> baseline;
    ~Snapshot() { if (fd >= 0) close(fd); }

    bool matches(const std::filesystem::path& target, const std::shared_ptr<OperationContext>& context) const {
        struct stat actual {};
        if (fd < 0 || lstat(target.c_str(), &actual) != 0 ||
            actual.st_dev != original.st_dev || actual.st_ino != original.st_ino ||
            actual.st_size != original.st_size) return false;
        std::array<std::byte, 8192> block;
        for (std::size_t pos = 0; pos < baseline.size();) {
            const auto amount = std::min(block.size(), baseline.size() - pos);
            if (context) {
                detail::require_status(context->charge_input(amount), pos);
                detail::require_status(context->charge_work(amount), pos);
            }
            const auto count = pread(fd, block.data(), amount, static_cast<off_t>(pos));
            if (count < 0) throw failure(Code::io_error);
            if (static_cast<std::size_t>(count) != amount ||
                !std::equal(block.data(), block.data() + amount, baseline.data() + pos)) return false;
            pos += amount;
        }
        return true;
    }
#endif
};

DocumentResult<MappedEdit> MappedEdit::open_conditional(
    const std::filesystem::path& source, std::size_t max_bytes, std::shared_ptr<OperationContext> context) {
#ifdef _WIN32
    (void)source;
    (void)max_bytes;
    (void)context;
    return failure(Code::unsupported_feature);
#else
    return detail::translate_document_result([&]() -> DocumentResult<MappedEdit> {
        detail::context_checkpoint(context);
        DirectoryLock lock(source);
        MappedEdit edit(max_bytes, context);
        edit.snapshot_ = std::make_shared<Snapshot>();
        auto& snapshot = *edit.snapshot_;
        snapshot.fd = ::open(source.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        if (snapshot.fd < 0 || fstat(snapshot.fd, &snapshot.original) != 0 ||
            !S_ISREG(snapshot.original.st_mode) || snapshot.original.st_size < 0) return failure(Code::io_error);
        const auto extent = static_cast<std::uintmax_t>(snapshot.original.st_size);
        if (extent > max_bytes || extent > edit.buffer_.max_size()) return failure(Code::resource_limit);
        const auto size = static_cast<std::size_t>(extent);
        if (context) detail::require_status(context->charge_input(size));
        auto [status, lease] = OperationContext::AllocationLease::acquire(context, size);
        detail::require_status(status);
        snapshot.lease = std::move(lease);
        auto [held, retained] = OperationContext::RetainedLease::acquire(context, size);
        detail::require_status(held);
        snapshot.retained = std::move(retained);
        snapshot.baseline.resize(size);
        for (std::size_t pos = 0; pos < size;) {
            detail::context_checkpoint(context, pos);
            const auto count = pread(snapshot.fd, snapshot.baseline.data() + pos,
                                     std::min<std::size_t>(65536, size - pos), static_cast<off_t>(pos));
            if (count <= 0) return failure(Code::io_error);
            pos += static_cast<std::size_t>(count);
        }
        auto [allocated, private_copy] = OperationContext::AllocationLease::acquire(context, size);
        detail::require_status(allocated);
        edit.allocation_lease_ = std::move(private_copy);
        edit.buffer_ = snapshot.baseline;
        return edit;
    });
#endif
}

void MappedEdit::abort() noexcept {
    snapshot_.reset();
    mapping_.reset();
    retained_lease_.release();
    std::vector<std::byte>().swap(buffer_);
    allocation_lease_.release();
}

std::optional<DocumentError> MappedEdit::commit(
    const std::filesystem::path& target, EditPolicy policy, bool durable, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        if (!active()) return failure(Code::conflict);
        if (!limits.context) limits.context = context_;
        detail::context_checkpoint(context_);
        detail::context_checkpoint(limits.context);
        std::optional<DocumentError> error;
        if (policy == EditPolicy::create_only) {
            error = durable ? publish_durable_snapshot(target, bytes(), limits)
                            : publish_snapshot(target, bytes(), limits);
        } else {
            if (policy != EditPolicy::replace_if_unchanged && policy != EditPolicy::explicit_replace) {
                return failure(Code::unsupported_feature);
            }
#ifdef _WIN32
            if (policy == EditPolicy::replace_if_unchanged) return failure(Code::unsupported_feature);
#else
            DirectoryLock lock(target);
            if (policy == EditPolicy::replace_if_unchanged && !snapshot_->matches(target, limits.context)) {
                return failure(Code::conflict);
            }
#endif
            error = durable ? publish_durable_document(target, bytes(), limits)
                            : publish_document(target, bytes(), limits);
        }
        if (!error || error->code == Code::durability_uncertain) abort();
        return error;
    });
}

DocumentResult<MappedEdit> MappedEdit::open(
    const std::filesystem::path& source, std::size_t max_bytes,
    std::shared_ptr<OperationContext> context) {
    return detail::translate_document_result([&]() -> DocumentResult<MappedEdit> {
        detail::context_checkpoint(context);
        std::error_code status;
        if (!std::filesystem::is_regular_file(source, status)) {
            return failure(Code::io_error);
        }
        std::ifstream file(source, std::ios::binary | std::ios::ate);
        const auto end = file.tellg();
        if (end < 0) {
            return failure(Code::io_error);
        }
        const auto length = static_cast<std::uintmax_t>(end);
        if (length > max_bytes) {
            return failure(Code::resource_limit);
        }
        if (context) {
            detail::require_status(context->charge_input(length));
        }
        const auto size = static_cast<std::size_t>(length);
        MappedEdit edit(max_bytes, context);
        edit.snapshot_ = std::make_shared<Snapshot>();
        edit.mapped_size_ = size;
#if !defined(DDM_DISABLE_MMAP)
        if (size != 0) {
            OperationContext::RetainedLease retained_lease;
            if (context) {
                auto [lease_status, lease] = OperationContext::RetainedLease::acquire(context, size);
                detail::require_status(lease_status);
                retained_lease = std::move(lease);
            }
            edit.mapping_ = map_private(source, size);
            if (edit.mapping_) {
                edit.retained_lease_ = std::move(retained_lease);
                return edit;
            }
        }
#endif
        if (size > edit.buffer_.max_size() ||
            length > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
            return failure(Code::resource_limit);
        }
        if (context) {
            auto [alloc_status, alloc_lease] = OperationContext::AllocationLease::acquire(context, size);
            detail::require_status(alloc_status);
            edit.allocation_lease_ = std::move(alloc_lease);
        }
        edit.buffer_.resize(size);
        if (!file.seekg(0) || (size != 0 && !file.read(reinterpret_cast<char*>(edit.buffer_.data()),
                                                      static_cast<std::streamsize>(size)))) {
            return failure(Code::io_error);
        }
        return edit;
    });
}

std::span<std::byte> MappedEdit::bytes() noexcept {
    if (!active()) return {};
    if (mapping_) {
        return {static_cast<std::byte*>(mapping_.get()), mapped_size_};
    }
    return buffer_;
}

std::span<const std::byte> MappedEdit::bytes() const noexcept {
    if (!active()) return {};
    if (mapping_) {
        return {static_cast<const std::byte*>(mapping_.get()), mapped_size_};
    }
    return buffer_;
}

std::optional<DocumentError> MappedEdit::resize(std::size_t size) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        if (!active()) return failure(Code::conflict);
        detail::context_checkpoint(context_);
        if (size > limit_ || size > buffer_.max_size()) {
            return failure(Code::resource_limit);
        }
        if (size == bytes().size()) {
            return std::nullopt;
        }
        if (!mapping_ && size <= buffer_.capacity()) {
            // Shrinking retains capacity. Keep it charged and reuse it on growth.
            buffer_.resize(size);
            return std::nullopt;
        }

        // Keep the old backing and charge until the complete replacement
        // exists. A denied lease or allocation failure leaves both intact.
        auto [status, next_charge] = OperationContext::AllocationLease::acquire(context_, size);
        detail::require_status(status);
        std::vector<std::byte> replacement(size);
        std::ranges::copy(bytes().first(std::min(size, bytes().size())), replacement.begin());
        buffer_ = std::move(replacement);
        allocation_lease_ = std::move(next_charge);
        mapping_.reset();
        retained_lease_.release();
        return std::nullopt;
    });
}

std::optional<DocumentError> MappedEdit::publish(const std::filesystem::path& target, ReadLimits limits) const {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        if (!active()) return failure(Code::conflict);
        if (!limits.context) {
            limits.context = context_;
        }
        detail::context_checkpoint(limits.context);
        return publish_snapshot(target, bytes(), std::move(limits));
    });
}

}  // namespace ddm
