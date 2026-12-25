// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/lazy.hpp"
#include "error_boundary.hpp"

#include <compare>
#include <iterator>
#include <list>
#include <map>
#include <mutex>
#include <type_traits>
#include <utility>

namespace ddm {
namespace {

enum class Operation { section, field, item, record_field, resolved_record_field, blob_range };

struct Key {
    Operation operation;
    std::uint64_t index;
    std::uint64_t argument = 0;

    auto operator<=>(const Key&) const = default;
};

using Value = std::optional<FieldValue>;
using Bytes = std::vector<std::byte>;

struct Section {
    std::optional<DocumentReader> child;
    std::size_t metadata;
};

// Hits copy a shared handle. Cache residency includes the child state and
// parser charges for directory, registry, indexes and schema descriptors.
std::size_t payload_size(const Section&) { return 0; }
std::size_t capacity(const Section& section) { return section.metadata; }

struct Entry {
    Key key;
    OperationContext::RetainedLease retained_lease{};
    OperationContext::AllocationLease allocation{};
    std::variant<Value, Bytes, Section> data;
    std::size_t bytes;
    bool referenced;
};

std::size_t payload_size(const Value& value) {
    return value ? value->bytes.size() : 0;
}

std::size_t payload_size(const Bytes& bytes) {
    return bytes.size();
}

std::size_t capacity(const Value& value) {
    return value ? value->bytes.capacity() : 0;
}

std::size_t capacity(const Bytes& bytes) {
    return bytes.capacity();
}

}  // namespace

struct LazyReader::State {
    using Entries = std::list<Entry>;
    using Index = std::map<Key, Entries::iterator>;
    static constexpr auto entry_charge =
        sizeof(Entry) + sizeof(Index::value_type) + 6 * sizeof(void*);

    const DocumentReader reader;
    const LazyOptions options;
    const std::shared_ptr<OperationContext> context;
    mutable std::mutex mutex;
    Entries entries;
    Index index;
    std::optional<Key> last_indexed_read;
    LazyStats stats{};
    std::uint64_t generation = 0;

    State(DocumentReader source, LazyOptions config)
        : reader(std::move(source)),
          options(std::move(config)),
          context(options.context ? options.context : reader.operation_context()) {}

    bool enabled() const {
        // Both item access and ranges can return authenticated plaintext.
        // A revocable resolver must run for every read, including retries.
        return options.policy != LazyCachePolicy::none && options.cache_bytes >= entry_charge &&
               (options.cache_authenticated_ranges || !reader.blob_identity());
    }

    void touch(Entries::iterator entry) {
        if (options.policy == LazyCachePolicy::lru) {
            entries.splice(entries.begin(), entries, entry);
        }
        entry->referenced = true;
    }

    void evict() {
        if (options.policy == LazyCachePolicy::clock) {
            while (entries.back().referenced) {
                entries.back().referenced = false;
                entries.splice(entries.begin(), entries, std::prev(entries.end()));
            }
        }
        stats.bytes -= entries.back().bytes;
        index.erase(entries.back().key);
        entries.pop_back();
        ++stats.evictions;
    }

    template<class T>
    OperationStatus remember(const Key& key, const T& data, bool speculative) {
        const auto size = std::is_same_v<T, Section> ? capacity(data) : payload_size(data);
        if (index.contains(key) || size > options.cache_bytes - entry_charge) {
            return OperationStatus::ok;
        }
        const auto estimate = entry_charge + size;
        while (estimate > options.cache_bytes - stats.bytes) {
            evict();
        }
        auto [status, lease] = OperationContext::RetainedLease::acquire(context, estimate);
        while (status == OperationStatus::resource_limit && !entries.empty()) {
            evict();
            std::tie(status, lease) = OperationContext::RetainedLease::acquire(context, estimate);
        }
        if (status != OperationStatus::ok) {
            return status;
        }
        auto [allocated, allocation] = OperationContext::AllocationLease::acquire(context, entry_charge + payload_size(data));
        if (allocated != OperationStatus::ok) {
            return allocated;
        }
        Entry entry{key, std::move(lease), std::move(allocation), data, estimate, !speculative};
        const auto retained = capacity(std::get<T>(entry.data));
        if (retained > options.cache_bytes - stats.bytes - entry_charge) {
            return OperationStatus::resource_limit;
        }
        entry.bytes = entry_charge + retained;
        if (entry.bytes != estimate) {
            if (const auto resized = entry.retained_lease.resize_to(entry.bytes); resized != OperationStatus::ok) {
                return resized;
            }
            if (const auto resized = entry.allocation.resize_to(entry.bytes); resized != OperationStatus::ok) {
                return resized;
            }
        }
        entries.push_front(std::move(entry));
        try {
            index.emplace(key, entries.begin());
        } catch (...) {
            entries.pop_front();
            throw;
        }
        stats.bytes += entries.front().bytes;
        if (speculative) {
            ++stats.prefetched;
        }
        return OperationStatus::ok;
    }

    template<class T, class Read>
    DocumentResult<T> load(const Key& key, Read&& read) {
        std::uint64_t observed = 0;
        return load<T>(key, read, observed, false);
    }

    void checkpoint() const {
        detail::context_checkpoint(context);
        const auto source = reader.operation_context();
        if (source != context) {
            detail::context_checkpoint(source);
        }
    }

    template<class T, class Read>
    DocumentResult<T> load(const Key& key, Read&& read, std::uint64_t& observed, bool speculative) {
        return detail::translate_document_result([&]() -> DocumentResult<T> {
            {
                const std::lock_guard lock(mutex);
                checkpoint();
                if (!speculative) {
                    observed = generation;
                } else if (observed != generation) {
                    return T{};
                }
                if (const auto found = index.find(key); found != index.end()) {
                    if (speculative) {
                        return T{};
                    }
                    const auto& cached = std::get<T>(found->second->data);
                    const auto size = payload_size(cached);
                    auto owner = reader.operation_context();
                    if (!owner) {
                        owner = context;
                    }
                    auto [status, allocation] = OperationContext::AllocationLease::acquire(owner, size);
                    detail::require_status(status);
                    if (owner) {
                        detail::require_status(owner->charge_materialized(size));
                    }
                    // A section only shares its reader. Construct the result directly
                    // to avoid moving a possibly disengaged optional through a temporary.
                    if constexpr (std::is_same_v<T, Section>) {
                        ++stats.hits;
                        touch(found->second);
                        return cached;
                    }
                    T copy = cached;
                    ++stats.hits;
                    touch(found->second);
                    return copy;
                }
                if (!speculative) {
                    ++stats.misses;
                }
            }
            auto result = read(key.index);
            if (enabled()) {
                if (const auto* value = std::get_if<T>(&result)) {
                    const std::lock_guard lock(mutex);
                    checkpoint();
                    // Cache admission is optional. A budget refusal leaves the read valid.
                    if (observed == generation &&
                        remember(key, *value, speculative) == OperationStatus::cancelled) {
                        return DocumentError{DocumentErrorCode::cancelled, 0, std::nullopt};
                    }
                }
            }
            return result;
        });
    }

    template<class Read>
    DocumentResult<Value> load_indexed(const Key& key, std::uint64_t count, Read&& read) {
        std::uint64_t observed = 0;
        auto result = load<Value>(key, read, observed, false);
        if (!enabled() || !options.sequential_prefetch) {
            return result;
        }
        const auto* value = std::get_if<Value>(&result);
        bool sequential = false;
        {
            const std::lock_guard lock(mutex);
            if (observed != generation) {
                return result;
            }
            sequential = value && *value && last_indexed_read && key.index != 0 &&
                         *last_indexed_read == Key{key.operation, key.index - 1, key.argument};
            last_indexed_read = value && *value ? std::optional{key} : std::nullopt;
        }
        if (sequential && count != 0 && key.index < count - 1) {
            auto next = key;
            ++next.index;
            static_cast<void>(load<Value>(next, read, observed, true));
        }
        return result;
    }
};

LazyReader::LazyReader(DocumentReader reader, LazyOptions options)
    : state_(std::make_shared<State>(std::move(reader), options)) {}

const DocumentReader& LazyReader::reader() const noexcept {
    return state_->reader;
}

void LazyReader::clear_cache() const {
    const std::lock_guard lock(state_->mutex);
    ++state_->generation;
    state_->index.clear();
    state_->entries.clear();
    state_->last_indexed_read.reset();
    state_->stats.bytes = 0;
}

LazyStats LazyReader::stats() const {
    const std::lock_guard lock(state_->mutex);
    auto result = state_->stats;
    result.entries = state_->entries.size();
    return result;
}

DocumentResult<std::optional<DocumentReader>> LazyReader::section(std::uint64_t id) const {
    using Result = DocumentResult<std::optional<DocumentReader>>;
    return detail::translate_document_result([&]() -> Result {
        state_->checkpoint();
        // Never reuse a decrypted child across key resolver calls.
        if (!reader().cacheable_section(id)) {
            return reader().section(id);
        }
        auto result = state_->load<Section>({Operation::section, id}, [&](auto key) -> DocumentResult<Section> {
            auto opened = reader().section(key);
            if (auto* error = std::get_if<DocumentError>(&opened)) {
                return *error;
            }
            auto child = std::get<std::optional<DocumentReader>>(std::move(opened));
            return Section{child, child ? child->metadata_charge() : 0};
        });
        if (auto* error = std::get_if<DocumentError>(&result)) {
            return *error;
        }
        return std::get<Section>(std::move(result)).child;
    });
}

DocumentResult<DocumentReader> LazyReader::resolve_reference(
    const DocumentReader& origin, const FieldValue& value) const {
    return detail::translate_document_result([&]() -> DocumentResult<DocumentReader> {
        state_->checkpoint();
        auto id = origin.reference_target(reader(), value);
        if (auto* error = std::get_if<DocumentError>(&id)) {
            return *error;
        }
        if (state_->context && state_->context != origin.operation_context()) {
            detail::require_status(state_->context->charge_reference());
        }
        auto target = section(std::get<std::uint64_t>(id));
        if (auto* error = std::get_if<DocumentError>(&target)) {
            return *error;
        }
        return *std::get<std::optional<DocumentReader>>(target);
    });
}

DocumentResult<std::optional<FieldValueView>> LazyReader::field_path_view(
    std::uint64_t id, std::span<const std::uint64_t> path) const {
    return detail::translate_document_result([&] {
        state_->checkpoint();
        return reader().field_path_view(id, path);
    });
}

DocumentResult<std::optional<FieldValueView>> LazyReader::record_field_view(
    std::uint64_t index, std::uint64_t id) const {
    return detail::translate_document_result([&] {
        state_->checkpoint();
        return reader().fixed_record_field_view(index, id);
    });
}

DocumentResult<ByteView> LazyReader::blob_view(std::uint64_t offset, std::size_t length) const {
    return detail::translate_document_result([&]() -> DocumentResult<ByteView> {
        state_->checkpoint();
        struct Buffer {
            OperationContext::RetainedLease retained;
            OperationContext::AllocationLease live;
            Bytes bytes;
        };
        auto [status, retained] = OperationContext::RetainedLease::acquire(state_->context, length);
        detail::require_status(status, offset);
        auto range = blob_range(offset, length);
        if (auto* error = std::get_if<DocumentError>(&range)) return *error;
        auto& bytes = std::get<Bytes>(range);
        detail::require_status(retained.resize_to(bytes.capacity()), offset);
        auto [allocated, live] = OperationContext::AllocationLease::acquire(state_->context, bytes.capacity());
        detail::require_status(allocated, offset);
        auto holder = std::make_shared<Buffer>(Buffer{std::move(retained), std::move(live), std::move(bytes)});
        return ByteView(holder, holder->bytes);
    });
}

DocumentResult<Value> LazyReader::field(std::uint64_t id) const {
    return state_->load<Value>({Operation::field, id},
                               [&](auto key) { return reader().field(key); });
}

DocumentResult<Value> LazyReader::at(std::uint64_t index) const {
    const auto info = reader().info();
    const auto count = info.root == RootKind::list ? info.entry_count : 0;
    return state_->load_indexed({Operation::item, index}, count,
                                [&](auto position) { return reader().at(position); });
}

DocumentResult<Value> LazyReader::record_field(std::uint64_t index, std::uint64_t id) const {
    return state_->load_indexed({Operation::record_field, index, id}, reader().info().entry_count,
                                [&](auto position) { return reader().record_field(position, id); });
}

DocumentResult<Value> LazyReader::resolved_record_field(std::uint64_t index, std::uint64_t id) const {
    return state_->load_indexed({Operation::resolved_record_field, index, id}, reader().info().entry_count,
                                [&](auto position) { return reader().resolved_record_field(position, id); });
}

DocumentResult<Bytes> LazyReader::blob_range(std::uint64_t offset, std::size_t length) const {
    return state_->load<Bytes>({Operation::blob_range, offset, length},
                               [&](auto position) { return reader().blob_range(position, length); });
}

}  // namespace ddm
