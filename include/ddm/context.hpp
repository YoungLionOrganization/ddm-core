// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace ddm {

enum class OperationStatus { ok, resource_limit, cancelled };

class CancellationToken {
public:
    CancellationToken() : state_(std::make_shared<std::atomic<bool>>(false)) {}

    void cancel() noexcept {
        if (state_) {
            state_->store(true, std::memory_order_release);
        }
    }

    [[nodiscard]] bool cancelled() const noexcept {
        return state_ && state_->load(std::memory_order_acquire);
    }

private:
    std::shared_ptr<std::atomic<bool>> state_;
};

struct OperationLimits {
    std::uint64_t max_input_bytes = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_output_bytes = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_nodes = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_allocated_bytes = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_live_allocated_bytes = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_materialized_bytes = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_retained_bytes = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_work = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_reference_steps = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_decompressed_bytes = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_decompression_ratio = 0;
    std::uint64_t max_temp_storage_bytes = std::numeric_limits<std::uint64_t>::max();
    std::size_t max_recursion_depth = std::numeric_limits<std::size_t>::max();
    std::optional<std::chrono::steady_clock::time_point> deadline{};
};

struct OperationUsage {
    std::uint64_t input_bytes = 0;
    std::uint64_t output_bytes = 0;
    std::uint64_t nodes = 0;
    std::uint64_t allocated_bytes = 0;
    std::uint64_t live_allocated_bytes = 0;
    std::uint64_t peak_allocated_bytes = 0;
    std::uint64_t materialized_bytes = 0;
    std::uint64_t retained_bytes = 0;
    std::uint64_t peak_retained_bytes = 0;
    std::uint64_t work = 0;
    std::uint64_t reference_steps = 0;
    std::uint64_t compressed_input_bytes = 0;
    std::uint64_t decompressed_bytes = 0;
    std::uint64_t temp_storage_bytes = 0;
    std::uint64_t peak_temp_storage_bytes = 0;
    std::size_t peak_recursion_depth = 0;
};

struct OperationRemaining {
    std::uint64_t input_bytes = 0;
    std::uint64_t output_bytes = 0;
    std::uint64_t nodes = 0;
    std::uint64_t allocated_bytes = 0;
    std::uint64_t live_allocated_bytes = 0;
    std::uint64_t materialized_bytes = 0;
    std::uint64_t retained_bytes = 0;
    std::uint64_t work = 0;
    std::uint64_t reference_steps = 0;
    std::uint64_t decompressed_bytes = 0;
    std::uint64_t temp_storage_bytes = 0;
};

class OperationContext {
public:
    class AllocationLease {
    public:
        AllocationLease() = default;
        AllocationLease(AllocationLease&& other) noexcept
            : context_(std::move(other.context_)), bytes_(std::exchange(other.bytes_, 0)) {}
        AllocationLease& operator=(AllocationLease&& other) noexcept {
            if (this != &other) {
                release();
                context_ = std::move(other.context_);
                bytes_ = std::exchange(other.bytes_, 0);
            }
            return *this;
        }
        AllocationLease(const AllocationLease&) = delete;
        AllocationLease& operator=(const AllocationLease&) = delete;
        ~AllocationLease() { release(); }

        [[nodiscard]] static std::pair<OperationStatus, AllocationLease> acquire(
            std::shared_ptr<OperationContext> context, std::uint64_t bytes) noexcept {
            if (!context) {
                return {OperationStatus::ok, AllocationLease{}};
            }
            const auto status = context->charge_allocation(bytes);
            if (status != OperationStatus::ok) {
                return {status, AllocationLease{}};
            }
            return {OperationStatus::ok, AllocationLease(std::move(context), bytes)};
        }

        [[nodiscard]] OperationStatus add(std::uint64_t extra) noexcept {
            if (!context_) {
                return OperationStatus::ok;
            }
            const auto status = context_->charge_allocation(extra);
            if (status == OperationStatus::ok) {
                bytes_ += extra;
            }
            return status;
        }

        [[nodiscard]] OperationStatus resize_to(std::uint64_t target) noexcept {
            if (!context_) {
                return OperationStatus::ok;
            }
            if (target > bytes_) {
                return add(target - bytes_);
            }
            if (target < bytes_) {
                context_->release_allocation(bytes_ - target);
                bytes_ = target;
            }
            return context_->checkpoint();
        }

        [[nodiscard]] std::uint64_t bytes() const noexcept { return bytes_; }

        void release() noexcept {
            if (context_ && bytes_ != 0) {
                context_->release_allocation(bytes_);
            }
            bytes_ = 0;
            context_.reset();
        }

    private:
        AllocationLease(std::shared_ptr<OperationContext> context, std::uint64_t bytes) noexcept
            : context_(std::move(context)), bytes_(bytes) {}

        std::shared_ptr<OperationContext> context_;
        std::uint64_t bytes_ = 0;
    };

    class RetainedLease {
    public:
        RetainedLease() = default;
        RetainedLease(RetainedLease&& other) noexcept
            : context_(std::move(other.context_)), bytes_(std::exchange(other.bytes_, 0)) {}
        RetainedLease& operator=(RetainedLease&& other) noexcept {
            if (this != &other) {
                release();
                context_ = std::move(other.context_);
                bytes_ = std::exchange(other.bytes_, 0);
            }
            return *this;
        }
        RetainedLease(const RetainedLease&) = delete;
        RetainedLease& operator=(const RetainedLease&) = delete;
        ~RetainedLease() { release(); }

        [[nodiscard]] static std::pair<OperationStatus, RetainedLease> acquire(
            std::shared_ptr<OperationContext> context, std::uint64_t bytes) noexcept {
            if (!context) {
                return {OperationStatus::ok, RetainedLease{}};
            }
            const auto status = context->charge_retained(bytes);
            if (status != OperationStatus::ok) {
                return {status, RetainedLease{}};
            }
            return {OperationStatus::ok, RetainedLease(std::move(context), bytes)};
        }

        [[nodiscard]] OperationStatus resize_to(std::uint64_t target) noexcept {
            if (!context_) {
                return OperationStatus::ok;
            }
            if (target > bytes_) {
                const auto status = context_->charge_retained(target - bytes_);
                if (status != OperationStatus::ok) {
                    return status;
                }
                bytes_ = target;
                return OperationStatus::ok;
            }
            if (target < bytes_) {
                context_->release_retained(bytes_ - target);
                bytes_ = target;
            }
            return context_->checkpoint();
        }

        [[nodiscard]] std::uint64_t bytes() const noexcept { return bytes_; }

        void release() noexcept {
            if (context_ && bytes_ != 0) {
                context_->release_retained(bytes_);
            }
            bytes_ = 0;
            context_.reset();
        }

    private:
        RetainedLease(std::shared_ptr<OperationContext> context, std::uint64_t bytes) noexcept
            : context_(std::move(context)), bytes_(bytes) {}

        std::shared_ptr<OperationContext> context_;
        std::uint64_t bytes_ = 0;
    };

    class TempStorageLease {
    public:
        TempStorageLease() = default;
        TempStorageLease(TempStorageLease&& other) noexcept
            : context_(std::move(other.context_)), bytes_(std::exchange(other.bytes_, 0)) {}
        TempStorageLease& operator=(TempStorageLease&& other) noexcept {
            if (this != &other) {
                release();
                context_ = std::move(other.context_);
                bytes_ = std::exchange(other.bytes_, 0);
            }
            return *this;
        }
        TempStorageLease(const TempStorageLease&) = delete;
        TempStorageLease& operator=(const TempStorageLease&) = delete;
        ~TempStorageLease() { release(); }

        [[nodiscard]] static std::pair<OperationStatus, TempStorageLease> acquire(
            std::shared_ptr<OperationContext> context, std::uint64_t bytes) noexcept {
            if (!context) {
                return {OperationStatus::ok, TempStorageLease{}};
            }
            const auto status = context->charge_temp_storage(bytes);
            if (status != OperationStatus::ok) {
                return {status, TempStorageLease{}};
            }
            return {OperationStatus::ok, TempStorageLease(std::move(context), bytes)};
        }

        [[nodiscard]] OperationStatus add(std::uint64_t extra) noexcept {
            if (!context_) {
                return OperationStatus::ok;
            }
            const auto status = context_->charge_temp_storage(extra);
            if (status == OperationStatus::ok) {
                bytes_ += extra;
            }
            return status;
        }

        [[nodiscard]] OperationStatus resize_to(std::uint64_t target) noexcept {
            if (!context_) {
                return OperationStatus::ok;
            }
            if (target > bytes_) {
                return add(target - bytes_);
            }
            if (target < bytes_) {
                context_->release_temp_storage(bytes_ - target);
                bytes_ = target;
            }
            return context_->checkpoint();
        }

        [[nodiscard]] std::uint64_t bytes() const noexcept { return bytes_; }

        void release() noexcept {
            if (context_ && bytes_ != 0) {
                context_->release_temp_storage(bytes_);
            }
            bytes_ = 0;
            context_.reset();
        }

    private:
        TempStorageLease(std::shared_ptr<OperationContext> context, std::uint64_t bytes) noexcept
            : context_(std::move(context)), bytes_(bytes) {}

        std::shared_ptr<OperationContext> context_;
        std::uint64_t bytes_ = 0;
    };

    explicit OperationContext(OperationLimits limits = {}, CancellationToken cancellation = {})
        : limits_(limits), cancellation_(std::move(cancellation)) {}

    [[nodiscard]] static std::shared_ptr<OperationContext> create(
        OperationLimits limits = {}, CancellationToken cancellation = {}) {
        return std::make_shared<OperationContext>(limits, std::move(cancellation));
    }

    [[nodiscard]] OperationStatus checkpoint() const noexcept {
        if (cancellation_.cancelled()) {
            return OperationStatus::cancelled;
        }
        if (limits_.deadline && std::chrono::steady_clock::now() >= *limits_.deadline) {
            return OperationStatus::cancelled;
        }
        return OperationStatus::ok;
    }

    void cancel() noexcept { cancellation_.cancel(); }
    [[nodiscard]] bool cancelled() const noexcept { return checkpoint() == OperationStatus::cancelled; }
    [[nodiscard]] OperationLimits limits() const noexcept { return limits_; }

    [[nodiscard]] OperationUsage usage() const noexcept {
        const std::lock_guard lock(mutex_);
        return usage_;
    }

    [[nodiscard]] OperationRemaining remaining() const noexcept {
        const std::lock_guard lock(mutex_);
        const auto diff = [](std::uint64_t limit, std::uint64_t used) noexcept -> std::uint64_t {
            return limit > used ? limit - used : 0;
        };
        return {
            diff(limits_.max_input_bytes, usage_.input_bytes),
            diff(limits_.max_output_bytes, usage_.output_bytes),
            diff(limits_.max_nodes, usage_.nodes),
            diff(limits_.max_allocated_bytes, usage_.allocated_bytes),
            diff(limits_.max_live_allocated_bytes, usage_.live_allocated_bytes),
            diff(limits_.max_materialized_bytes, usage_.materialized_bytes),
            diff(limits_.max_retained_bytes, usage_.retained_bytes),
            diff(limits_.max_work, usage_.work),
            diff(limits_.max_reference_steps, usage_.reference_steps),
            diff(limits_.max_decompressed_bytes, usage_.decompressed_bytes),
            diff(limits_.max_temp_storage_bytes, usage_.temp_storage_bytes),
        };
    }

    [[nodiscard]] OperationStatus charge_input(std::uint64_t bytes) noexcept {
        return charge_monotonic(usage_.input_bytes, limits_.max_input_bytes, bytes);
    }

    [[nodiscard]] OperationStatus charge_output(std::uint64_t bytes) noexcept {
        return charge_monotonic(usage_.output_bytes, limits_.max_output_bytes, bytes);
    }

    [[nodiscard]] OperationStatus charge_nodes(std::uint64_t count) noexcept {
        return charge_monotonic(usage_.nodes, limits_.max_nodes, count);
    }

    [[nodiscard]] OperationStatus charge_materialized(std::uint64_t bytes) noexcept {
        return charge_monotonic(usage_.materialized_bytes, limits_.max_materialized_bytes, bytes);
    }

    [[nodiscard]] OperationStatus charge_work(std::uint64_t units) noexcept {
        return charge_monotonic(usage_.work, limits_.max_work, units);
    }

    [[nodiscard]] OperationStatus charge_allocation(std::uint64_t bytes) noexcept {
        if (const auto status = checkpoint(); status != OperationStatus::ok) {
            return status;
        }
        const std::lock_guard lock(mutex_);
        if (usage_.allocated_bytes > limits_.max_allocated_bytes ||
            bytes > limits_.max_allocated_bytes - usage_.allocated_bytes ||
            usage_.live_allocated_bytes > limits_.max_live_allocated_bytes ||
            bytes > limits_.max_live_allocated_bytes - usage_.live_allocated_bytes) {
            return OperationStatus::resource_limit;
        }
        usage_.allocated_bytes += bytes;
        usage_.live_allocated_bytes += bytes;
        usage_.peak_allocated_bytes = std::max(usage_.peak_allocated_bytes, usage_.live_allocated_bytes);
        return OperationStatus::ok;
    }

    void release_allocation(std::uint64_t bytes) noexcept {
        const std::lock_guard lock(mutex_);
        usage_.live_allocated_bytes -= std::min(bytes, usage_.live_allocated_bytes);
    }

    [[nodiscard]] OperationStatus charge_retained(std::uint64_t bytes) noexcept {
        if (const auto status = checkpoint(); status != OperationStatus::ok) {
            return status;
        }
        const std::lock_guard lock(mutex_);
        if (usage_.retained_bytes > limits_.max_retained_bytes ||
            bytes > limits_.max_retained_bytes - usage_.retained_bytes) {
            return OperationStatus::resource_limit;
        }
        usage_.retained_bytes += bytes;
        usage_.peak_retained_bytes = std::max(usage_.peak_retained_bytes, usage_.retained_bytes);
        return OperationStatus::ok;
    }

    void release_retained(std::uint64_t bytes) noexcept {
        const std::lock_guard lock(mutex_);
        usage_.retained_bytes -= std::min(bytes, usage_.retained_bytes);
    }

    [[nodiscard]] OperationStatus charge_reference(std::uint64_t steps = 1) noexcept {
        if (const auto status = checkpoint(); status != OperationStatus::ok) {
            return status;
        }
        const std::lock_guard lock(mutex_);
        if (usage_.reference_steps > limits_.max_reference_steps ||
            steps > limits_.max_reference_steps - usage_.reference_steps ||
            usage_.work > limits_.max_work ||
            steps > limits_.max_work - usage_.work) {
            return OperationStatus::resource_limit;
        }
        usage_.reference_steps += steps;
        usage_.work += steps;
        return OperationStatus::ok;
    }

    [[nodiscard]] OperationStatus charge_decompression(
        std::uint64_t compressed_bytes, std::uint64_t logical_bytes) noexcept {
        if (const auto status = checkpoint(); status != OperationStatus::ok) {
            return status;
        }
        const std::lock_guard lock(mutex_);
        if (usage_.decompressed_bytes > limits_.max_decompressed_bytes ||
            logical_bytes > limits_.max_decompressed_bytes - usage_.decompressed_bytes ||
            compressed_bytes > std::numeric_limits<std::uint64_t>::max() - usage_.compressed_input_bytes) {
            return OperationStatus::resource_limit;
        }
        const auto next_compressed = usage_.compressed_input_bytes + compressed_bytes;
        const auto next_decompressed = usage_.decompressed_bytes + logical_bytes;
        if (limits_.max_decompression_ratio != 0) {
            if (logical_bytes != 0 &&
                (compressed_bytes == 0 ||
                 (logical_bytes - 1) / compressed_bytes >= limits_.max_decompression_ratio)) {
                return OperationStatus::resource_limit;
            }
            if (next_decompressed != 0 &&
                (next_compressed == 0 ||
                 (next_decompressed - 1) / next_compressed >= limits_.max_decompression_ratio)) {
                return OperationStatus::resource_limit;
            }
        }
        usage_.compressed_input_bytes = next_compressed;
        usage_.decompressed_bytes = next_decompressed;
        return OperationStatus::ok;
    }

    [[nodiscard]] OperationStatus charge_temp_storage(std::uint64_t bytes) noexcept {
        if (const auto status = checkpoint(); status != OperationStatus::ok) {
            return status;
        }
        const std::lock_guard lock(mutex_);
        if (usage_.temp_storage_bytes > limits_.max_temp_storage_bytes ||
            bytes > limits_.max_temp_storage_bytes - usage_.temp_storage_bytes) {
            return OperationStatus::resource_limit;
        }
        usage_.temp_storage_bytes += bytes;
        usage_.peak_temp_storage_bytes =
            std::max(usage_.peak_temp_storage_bytes, usage_.temp_storage_bytes);
        return OperationStatus::ok;
    }

    void release_temp_storage(std::uint64_t bytes) noexcept {
        const std::lock_guard lock(mutex_);
        usage_.temp_storage_bytes -= std::min(bytes, usage_.temp_storage_bytes);
    }

    [[nodiscard]] OperationStatus check_recursion(std::size_t depth) noexcept {
        if (const auto status = checkpoint(); status != OperationStatus::ok) {
            return status;
        }
        const std::lock_guard lock(mutex_);
        if (depth > limits_.max_recursion_depth) {
            return OperationStatus::resource_limit;
        }
        usage_.peak_recursion_depth = std::max(usage_.peak_recursion_depth, depth);
        return OperationStatus::ok;
    }

private:
    OperationStatus charge_monotonic(
        std::uint64_t& counter, std::uint64_t limit, std::uint64_t amount) noexcept {
        if (const auto status = checkpoint(); status != OperationStatus::ok) {
            return status;
        }
        const std::lock_guard lock(mutex_);
        if (counter > limit || amount > limit - counter) {
            return OperationStatus::resource_limit;
        }
        counter += amount;
        return OperationStatus::ok;
    }

    OperationLimits limits_;
    CancellationToken cancellation_;
    mutable std::mutex mutex_;
    OperationUsage usage_{};
};

}  // namespace ddm
