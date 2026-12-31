// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/storage.hpp"
#include "error_boundary.hpp"

#include <cstring>
#include <limits>

namespace ddm {
namespace {
using Code = DocumentErrorCode;
using Lease = OperationContext::AllocationLease;
using Retained = OperationContext::RetainedLease;
} // namespace

struct OverflowStore::Slot {
    Lease allocation;
    Retained retained;
    std::unique_ptr<std::byte[]> data;
    std::size_t length = 0;
    std::uint64_t generation = 0;
};

OverflowStore::~OverflowStore() = default;

DocumentResult<std::unique_ptr<OverflowStore>> OverflowStore::create(
    std::size_t max_entries, std::size_t max_bytes, std::shared_ptr<OperationContext> context) {
    return detail::translate_document_result([&]() -> DocumentResult<std::unique_ptr<OverflowStore>> {
        detail::context_checkpoint(context);
        if (!max_entries) return DocumentError{Code::invalid_structure, 0, {}};
        constexpr auto fixed = sizeof(OverflowStore) + sizeof(std::byte);
        if (max_entries > (std::numeric_limits<std::size_t>::max() - fixed) / sizeof(Slot)) {
            return DocumentError{Code::resource_limit, 0, {}};
        }
        if (context) detail::require_status(context->charge_work(max_entries));
        auto [status, metadata] = Lease::acquire(context, fixed + max_entries * sizeof(Slot));
        detail::require_status(status);
        auto store = std::unique_ptr<OverflowStore>(new OverflowStore);
        store->metadata_ = std::move(metadata);
        store->owner_ = std::make_shared<const std::byte>();
        store->slots_ = std::make_unique<Slot[]>(max_entries);
        store->capacity_ = max_entries;
        store->remaining_ = max_bytes;
        detail::context_checkpoint(context);
        store->context_ = std::move(context);
        return store;
    });
}

bool OverflowStore::current(const OverflowHandle& handle) const noexcept {
    return handle.owner_.lock() == owner_ && handle.id_ && handle.id_ <= count_ &&
           slots_[handle.id_ - 1].generation == handle.generation_;
}

DocumentResult<std::size_t> OverflowStore::size(const OverflowHandle& handle) const {
    return detail::translate_document_result([&]() -> DocumentResult<std::size_t> {
        detail::context_checkpoint(context_);
        if (!current(handle)) return DocumentError{Code::conflict, 0, {}};
        return slots_[handle.id_ - 1].length;
    });
}

std::optional<DocumentError> OverflowStore::read(
    const OverflowHandle& handle, std::uint64_t offset, std::span<std::byte> destination) const {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(context_);
        if (!current(handle)) return DocumentError{Code::conflict, 0, {}};
        const auto& slot = slots_[handle.id_ - 1];
        if (offset > slot.length || destination.size() > slot.length - offset) {
            return DocumentError{Code::truncated_input, slot.length, {}};
        }
        if (context_) {
            detail::require_status(context_->charge_work(destination.size()));
            detail::require_status(context_->charge_output(destination.size()));
        }
        if (!destination.empty()) std::memcpy(destination.data(), slot.data.get() + offset, destination.size());
        return {};
    });
}

DocumentResult<OverflowHandle> OverflowStore::allocate(std::span<const std::byte> bytes) {
    return write(nullptr, bytes);
}

DocumentResult<OverflowHandle> OverflowStore::replace(
    const OverflowHandle& handle, std::span<const std::byte> bytes) {
    return write(&handle, bytes);
}

DocumentResult<OverflowHandle> OverflowStore::write(
    const OverflowHandle* handle, std::span<const std::byte> bytes) {
    return detail::translate_document_result([&]() -> DocumentResult<OverflowHandle> {
        detail::context_checkpoint(context_);
        if (handle && !current(*handle)) return DocumentError{Code::conflict, 0, {}};
        const DocumentError limit{Code::resource_limit, 0, {}};
        if (!handle && count_ == capacity_) return limit;
        const auto index = handle ? handle->id_ - 1 : count_;
        auto& slot = slots_[index];
        // Remaining space excludes all current extents, including this slot.
        const auto available = remaining_ + slot.length;
        if (bytes.size() > available || slot.generation == UINT64_MAX) return limit;
        if (context_) {
            detail::require_status(context_->charge_work(bytes.size()));
            detail::require_status(context_->charge_input(bytes.size()));
        }
        auto [status, allocation] = Lease::acquire(context_, bytes.size());
        detail::require_status(status);
        auto [retained_status, retained] = Retained::acquire(context_, bytes.size());
        detail::require_status(retained_status);
        std::unique_ptr<std::byte[]> data;
        if (!bytes.empty()) {
            data = std::make_unique_for_overwrite<std::byte[]>(bytes.size());
            std::memcpy(data.get(), bytes.data(), bytes.size());
        }
        detail::context_checkpoint(context_);
        slot.data = std::move(data);
        slot.allocation = std::move(allocation);
        slot.retained = std::move(retained);
        slot.length = bytes.size();
        ++slot.generation;
        remaining_ = available - slot.length;
        if (!handle) ++count_;
        return OverflowHandle(owner_, index + 1, slot.generation);
    });
}
} // namespace ddm
