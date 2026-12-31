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
    std::size_t id = 0;
    std::size_t next_free = 0;
    std::weak_ptr<Lease> pins;

    void stage_copy(std::span<const std::byte> bytes, const std::shared_ptr<OperationContext>& context);
};

// The source can be this very slot. Keep it live through the final checkpoint.
void OverflowStore::Slot::stage_copy(std::span<const std::byte> bytes,
                                     const std::shared_ptr<OperationContext>& context) {
    auto [status, allocation] = Lease::acquire(context, bytes.size());
    detail::require_status(status);
    auto [retained_status, retained] = Retained::acquire(context, bytes.size());
    detail::require_status(retained_status);
    std::unique_ptr<std::byte[]> data;
    if (!bytes.empty()) {
        data = std::make_unique_for_overwrite<std::byte[]>(bytes.size());
        std::memcpy(data.get(), bytes.data(), bytes.size());
    }
    detail::context_checkpoint(context);
    this->data = std::move(data);
    this->allocation = std::move(allocation);
    this->retained = std::move(retained);
    length = bytes.size();
}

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
    return handle.owner_.lock() == owner_ && handle.index_ < initialized_ &&
           slots_[handle.index_].id == handle.id_ &&
           slots_[handle.index_].generation == handle.generation_;
}

DocumentResult<std::size_t> OverflowStore::size(const OverflowHandle& handle) const {
    return detail::translate_document_result([&]() -> DocumentResult<std::size_t> {
        detail::context_checkpoint(context_);
        if (!current(handle)) return DocumentError{Code::conflict, 0, {}};
        return slots_[handle.index_].length;
    });
}

std::optional<DocumentError> OverflowStore::read(
    const OverflowHandle& handle, std::uint64_t offset, std::span<std::byte> destination) const {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(context_);
        if (!current(handle)) return DocumentError{Code::conflict, 0, {}};
        const auto& slot = slots_[handle.index_];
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
        if (!handle && ((!free_head_ && initialized_ == capacity_) || last_id_ == SIZE_MAX)) return limit;
        const auto index = handle ? handle->index_ : (free_head_ ? free_head_ - 1 : initialized_);
        auto& slot = slots_[index];
        if (!slot.pins.expired()) return DocumentError{Code::conflict, 0, {}};
        // Remaining space excludes all current extents, including this slot.
        const auto available = remaining_ + slot.length;
        if (bytes.size() > available || slot.generation == UINT64_MAX) return limit;
        if (context_) {
            detail::require_status(context_->charge_work(bytes.size()));
            detail::require_status(context_->charge_input(bytes.size()));
        }
        slot.stage_copy(bytes, context_);
        if (!handle) {
            if (free_head_) free_head_ = slot.next_free;
            else ++initialized_;
            slot.id = ++last_id_;
            slot.next_free = 0;
        }
        ++slot.generation;
        remaining_ = available - slot.length;
        return OverflowHandle(owner_, index, slot.id, slot.generation);
    });
}

DocumentResult<OverflowPin> OverflowStore::pin(const OverflowHandle& handle) {
    return detail::translate_document_result([&]() -> DocumentResult<OverflowPin> {
        detail::context_checkpoint(context_);
        if (!current(handle)) return DocumentError{Code::conflict, 0, {}};
        if (context_) detail::require_status(context_->charge_reference());
        auto& pins = slots_[handle.index_].pins;
        auto token = pins.lock();
        if (!token) {
            auto [status, lease] = Lease::acquire(context_, sizeof(Lease));
            detail::require_status(status);
            token = std::make_shared<Lease>(std::move(lease));
            pins = token;
        }
        return OverflowPin(handle, std::move(token));
    });
}

std::optional<DocumentError> OverflowStore::relocate(const OverflowHandle& handle) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(context_);
        if (!current(handle)) return DocumentError{Code::conflict, 0, {}};
        auto& slot = slots_[handle.index_];
        if (context_) detail::require_status(context_->charge_work(slot.length));
        if (slot.length) slot.stage_copy({slot.data.get(), slot.length}, context_);
        return {};
    });
}

std::optional<DocumentError> OverflowStore::release(const OverflowHandle& handle) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(context_);
        if (!current(handle)) return DocumentError{Code::conflict, 0, {}};
        auto& slot = slots_[handle.index_];
        if (!slot.pins.expired()) return DocumentError{Code::conflict, 0, {}};
        if (context_) detail::require_status(context_->charge_work(1));
        remaining_ += slot.length;
        slot = Slot{};
        slot.next_free = free_head_;
        free_head_ = handle.index_ + 1;
        return {};
    });
}
} // namespace ddm
