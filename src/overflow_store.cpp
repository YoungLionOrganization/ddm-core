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
    // Nonempty values without a private buffer occupy a packed range.
    Buffer standalone;
    std::size_t offset = 0;
    std::size_t length = 0;
    std::uint64_t generation = 0;
    std::size_t id = 0;
    std::size_t next_free = 0;
    std::weak_ptr<Lease> pins;
};

OverflowStore::Buffer::Buffer(std::size_t bytes, const std::shared_ptr<OperationContext>& context)
    : size(bytes) {
    if (!bytes) return;
    auto [status, live] = Lease::acquire(context, bytes);
    detail::require_status(status);
    auto [retained_status, held] = Retained::acquire(context, bytes);
    detail::require_status(retained_status);
    data = std::make_unique_for_overwrite<std::byte[]>(bytes);
    allocation = std::move(live);
    retained = std::move(held);
}

const std::byte* OverflowStore::payload(const Slot& slot) const noexcept {
    if (!slot.length) return nullptr;
    return slot.standalone.data ? slot.standalone.data.get() : packed_.data.get() + slot.offset;
}

void OverflowStore::detach(Slot& slot) noexcept {
    if (!slot.length) return;
    --nonempty_;
    if (!slot.standalone.data) {
        packed_used_ -= slot.length;
        if (!packed_used_) packed_ = {};
    }
}

// Source may alias the current value. Stage the entire copy before detach.
void OverflowStore::copy_into(Slot& slot, std::span<const std::byte> bytes) {
    const auto length = bytes.size();
    Buffer staged(length, context_);
    if (length) std::memcpy(staged.data.get(), bytes.data(), length);
    detail::context_checkpoint(context_);
    detach(slot);
    slot.standalone = std::move(staged);
    slot.offset = 0;
    slot.length = length;
    if (length) ++nonempty_;
}

OverflowSpace OverflowStore::space() const noexcept {
    const auto used = limit_ - remaining_;
    const auto holes = packed_.size - packed_used_;
    const bool contiguous = !holes && (nonempty_ <= 1 || packed_used_ == used);
    return {used, used + holes, remaining_, holes, contiguous ? 0 : used};
}

DocumentResult<std::size_t> OverflowStore::compact(std::size_t max_copy_bytes) {
    return detail::translate_document_result([&]() -> DocumentResult<std::size_t> {
        detail::context_checkpoint(context_);
        const auto bytes = space().relocation_bytes;
        if (!bytes) return bytes;
        if (bytes > max_copy_bytes) return DocumentError{Code::resource_limit, 0, {}};
        if (context_) {
            detail::require_status(context_->charge_work(initialized_));
            detail::require_status(context_->charge_work(initialized_));
            detail::require_status(context_->charge_work(bytes));
        }
        Buffer staged(bytes, context_);
        std::size_t cursor = 0;
        for (std::size_t i = 0; i < initialized_; ++i) {
            detail::context_checkpoint(context_);
            const auto& slot = slots_[i];
            if (!slot.length) continue;
            if (slot.length > bytes - cursor) return DocumentError{Code::invalid_structure, cursor, {}};
            std::memcpy(staged.data.get() + cursor, payload(slot), slot.length);
            cursor += slot.length;
        }
        if (cursor != bytes) return DocumentError{Code::invalid_structure, cursor, {}};
        detail::context_checkpoint(context_);
        // Repeat the same prefix sums without fallible work or index changes.
        cursor = 0;
        for (std::size_t i = 0; i < initialized_; ++i) {
            auto& slot = slots_[i];
            if (!slot.length) continue;
            slot.standalone = {};
            slot.offset = cursor;
            cursor += slot.length;
        }
        packed_ = std::move(staged);
        packed_used_ = bytes;
        return bytes;
    });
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
        store->limit_ = max_bytes;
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
        if (!destination.empty()) std::memcpy(destination.data(), payload(slot) + offset, destination.size());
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
        copy_into(slot, bytes);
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
        if (slot.length) copy_into(slot, {payload(slot), slot.length});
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
        detach(slot);
        remaining_ += slot.length;
        slot = Slot{};
        slot.next_free = free_head_;
        free_head_ = handle.index_ + 1;
        return {};
    });
}
} // namespace ddm
