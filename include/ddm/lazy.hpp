// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/document.hpp"

namespace ddm {

enum class LazyCachePolicy { none, lru, clock, size_bounded };

struct LazyOptions {
    LazyCachePolicy policy = LazyCachePolicy::lru;
    // Budget for retained entries, including a fixed metadata charge and the
    // capacity of each cached byte buffer. The reader and returned values
    // retain their own storage.
    std::size_t cache_bytes = 1024 * 1024;
    // Synchronously read at most one extra item after two consecutive
    // successful list reads or reads of the same field across records.
    bool sequential_prefetch = false;
    std::shared_ptr<OperationContext> context{};
    // Opt in only when the key and authorization remain fixed throughout
    // this reader's lifetime. Hits then reuse verified plaintext.
    bool cache_authenticated_ranges = false;
};

struct LazyStats {
    // Hits and misses count requested reads. Prefetched counts insertions
    // caused by speculative reads.
    std::uint64_t hits;
    std::uint64_t misses;
    std::uint64_t evictions;
    std::uint64_t prefetched;
    std::size_t entries;
    std::size_t bytes;
};

// Copies share a thread-safe cache for the same immutable reader. Memory input
// still follows DocumentReader's lifetime contract. size_bounded evicts in
// insertion order. Policy none and a zero budget disable caching and prefetch.
class LazyReader {
public:
    explicit LazyReader(DocumentReader reader, LazyOptions options = {});

    // Access structural metadata, sections, references and full validation.
    // The reference borrows from this reader and its copies.
    [[nodiscard]] const DocumentReader& reader() const noexcept;
    [[nodiscard]] LazyStats stats() const;
    // Drop cached values, valid absences and prefetch history for every copy.
    // Counters are cumulative. Reads already in flight may return their result
    // but cannot repopulate this cache. The underlying source stays immutable.
    void clear_cache() const;

    // Resolve one hop only. Origin must belong to this exact container.
    [[nodiscard]] DocumentResult<std::optional<DocumentReader>> section(std::uint64_t id) const;
    [[nodiscard]] DocumentResult<DocumentReader>
    resolve_reference(const DocumentReader& origin, const FieldValue& value) const;

    // Select by registry ID in records, zero-based ordinal elsewhere.
    // Map slots alternate key and value. Only the final subtree is validated.
    [[nodiscard]] DocumentResult<std::optional<FieldValueView>>
    field_path_view(std::uint64_t id, std::span<const std::uint64_t> path) const;
    // Fixed-stride schema or packed records.
    [[nodiscard]] DocumentResult<std::optional<FieldValueView>>
    record_field_view(std::uint64_t index, std::uint64_t id) const;
    [[nodiscard]] DocumentResult<ByteView> blob_view(std::uint64_t offset, std::size_t length) const;

    [[nodiscard]] DocumentResult<std::optional<FieldValue>> field(std::uint64_t id) const;
    [[nodiscard]] DocumentResult<std::optional<FieldValue>> at(std::uint64_t index) const;
    [[nodiscard]] DocumentResult<std::optional<FieldValue>>
    record_field(std::uint64_t index, std::uint64_t id) const;
    [[nodiscard]] DocumentResult<std::optional<FieldValue>>
    resolved_record_field(std::uint64_t index, std::uint64_t id) const;
    [[nodiscard]] DocumentResult<std::vector<std::byte>>
    blob_range(std::uint64_t offset, std::size_t length) const;

private:
    struct State;
    std::shared_ptr<State> state_;
};

}  // namespace ddm
