// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/mapped_edit.hpp"
#include "ddm/storage.hpp"
#include "error_boundary.hpp"

#include <algorithm>
#include <fstream>
#include <new>

#if !defined(DDM_DISABLE_MMAP) && defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif !defined(DDM_DISABLE_MMAP)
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
    if (mapping_) {
        return {static_cast<std::byte*>(mapping_.get()), mapped_size_};
    }
    return buffer_;
}

std::span<const std::byte> MappedEdit::bytes() const noexcept {
    if (mapping_) {
        return {static_cast<const std::byte*>(mapping_.get()), mapped_size_};
    }
    return buffer_;
}

std::optional<DocumentError> MappedEdit::resize(std::size_t size) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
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
        if (!limits.context) {
            limits.context = context_;
        }
        detail::context_checkpoint(limits.context);
        return publish_snapshot(target, bytes(), std::move(limits));
    });
}

}  // namespace ddm
