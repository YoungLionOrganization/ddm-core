// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/document.hpp"
#include "ddm/storage.hpp"
#include "ddm/binary.hpp"
#include "ddm/floating.hpp"
#include "ddm/transform.hpp"
#include "ddm/writer.hpp"
#include "section_transform.hpp"
#include "list_registry.hpp"
#include "list_scratch.hpp"
#include "blob_codec.hpp"
#include "stream_io.hpp"
#include "scalar_stream.hpp"
#include "header.hpp"
#include "error_boundary.hpp"

#include <algorithm>
#include <future>
#include <array>
#include <bit>
#include <fstream>
#include <limits>
#include <mutex>
#include <map>
#include <set>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>


#ifndef DDM_DISABLE_MMAP
#include "window_source.hpp"
#endif

namespace ddm {
namespace {

using Code = DocumentErrorCode;
using Byte = std::byte;

[[noreturn]] void fail(Code code, std::uint64_t offset) {
    throw DocumentError{code, offset, std::nullopt};
}

void validate_utf8(std::span<const Byte> bytes, std::uint64_t offset) {
    detail::Utf8State{}.consume(bytes, offset, bytes.size());
}

using detail::type_registry_feature;

bool custom_type_id(std::uint64_t id) noexcept {
    return id >= 0x100 && id <= 0xffff;
}

bool nonzero_identity(const StableTypeIdentity& id) {
    return std::ranges::any_of(id, [](auto byte) { return byte != Byte{0}; });
}

template<class Charge, class Accept>
TypeRegistryIdentity parse_type_registry(std::span<const Byte> payload, std::uint64_t base,
                                         std::uint64_t max_fields, Charge charge, Accept accept) {
    BinaryReader reader(payload, base);
    const auto offset = [&] { return reader.absolute_position(); };
    const auto number = [&](std::size_t width) {
        std::uint64_t result = 0;
        const auto start = offset();
        if (reader.read_uint_le(width, result) != BinaryError::none) {
            fail(Code::truncated_input, start);
        }
        return result;
    };
    const auto bytes = [&](std::size_t count) {
        const auto start = offset();
        std::span<const Byte> result;
        if (reader.read_bytes(count, result) != BinaryError::none) {
            fail(Code::truncated_input, start);
        }
        return result;
    };
    const auto identity = [&] {
        StableTypeIdentity id;
        std::ranges::copy(bytes(id.size()), id.begin());
        return id;
    };
    if (number(1) != 1) {
        fail(Code::unsupported_feature, base);
    }
    const auto registry = TypeRegistryIdentity{identity(), number(8)};
    const auto count = number(2);
    if (!nonzero_identity(registry.id) || registry.revision == 0 || count == 0) {
        fail(Code::invalid_structure, base);
    }
    if (count > max_fields) {
        fail(Code::resource_limit, base);
    }
    std::set<std::tuple<std::string_view, StableTypeIdentity, std::uint64_t>> identities;
    std::uint64_t previous = 0;
    for (std::uint64_t i = 0; i < count; ++i) {
        const auto start = offset();
        const auto id = number(2);
        const auto stable = identity();
        const auto revision = number(8);
        const auto type = number(1);
        const auto ns_length = static_cast<std::size_t>(number(1));
        const auto name_length = static_cast<std::size_t>(number(1));
        const auto text = [&](std::size_t length) {
            const auto begin = offset();
            const auto data = bytes(length);
            validate_utf8(data, begin);
            return std::string_view(reinterpret_cast<const char*>(data.data()), data.size());
        };
        if (!custom_type_id(id) || id <= previous || !nonzero_identity(stable) || revision == 0 ||
            ns_length == 0 || name_length == 0) {
            fail(Code::invalid_structure, start);
        }
        if (!((type >= 1 && type <= 9) || (type >= 0x10 && type <= 0x14) || type == 0x19)) {
            fail(Code::unsupported_feature, start);
        }
        const auto name_space = text(ns_length);
        const auto name = text(name_length);
        charge(start);
        if (!identities.emplace(name_space, stable, revision).second) {
            fail(Code::invalid_structure, start);
        }
        accept(TypeDefinition{static_cast<std::uint16_t>(id), stable, revision,
                              static_cast<ValueType>(type), name_space, name}, start);
        previous = id;
    }
    if (!reader.at_end()) {
        fail(Code::invalid_structure, offset());
    }
    return registry;
}

}  // namespace

std::optional<ByteView> ByteView::subview(std::size_t offset, std::size_t length) const noexcept {
    if (offset > size() || length > size() - offset) {
        return std::nullopt;
    }
    return ByteView(owner_, bytes_.subspan(offset, length));
}

std::optional<std::uint64_t> ByteView::read_uint_le(std::size_t offset, std::size_t width) const noexcept {
    if (offset > size()) {
        return std::nullopt;
    }
    BinaryReader cursor(bytes_.subspan(offset));
    std::uint64_t value = 0;
    if (cursor.read_uint_le(width, value) != BinaryError::none) {
        return std::nullopt;
    }
    return value;
}

std::optional<ByteView> FixedSequenceView::at(std::size_t index) const noexcept {
    return index < size() ? payload_.subview(index * width_, width_) : std::nullopt;
}

std::optional<std::uint64_t> FixedSequenceView::unsigned_at(std::size_t index) const noexcept {
    if (type_ != ValueType::unsigned_integer || index >= size()) {
        return std::nullopt;
    }
    return payload_.read_uint_le(index * width_, width_);
}

std::optional<std::int64_t> FixedSequenceView::signed_at(std::size_t index) const noexcept {
    if (type_ != ValueType::integer || index >= size()) {
        return std::nullopt;
    }
    const auto value = payload_.read_uint_le(index * width_, width_);
    if (!value) {
        return std::nullopt;
    }
    const auto sign = std::uint64_t{1} << (width_ * 8 - 1);
    const auto extended = (*value ^ sign) - sign;
    return static_cast<std::int64_t>(extended);
}

namespace {

template<class Float, class UInt>
std::optional<Float> read_float(ValueType type, std::size_t width, const ByteView& payload,
                                std::size_t index) noexcept {
    if constexpr (sizeof(Float) == sizeof(UInt) && std::numeric_limits<Float>::is_iec559 &&
                  (std::endian::native == std::endian::little || std::endian::native == std::endian::big)) {
        if (type == ValueType::floating && width == sizeof(UInt) && index < payload.size() / sizeof(UInt)) {
            const auto bits = payload.read_uint_le(index * sizeof(UInt), sizeof(UInt));
            return std::bit_cast<Float>(static_cast<UInt>(*bits));
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<float> FixedSequenceView::float32_at(std::size_t index) const noexcept {
    return read_float<float, std::uint32_t>(type_, width_, payload_, index);
}

std::optional<double> FixedSequenceView::float64_at(std::size_t index) const noexcept {
    return read_float<double, std::uint64_t>(type_, width_, payload_, index);
}

DocumentResult<FeatureEnvelope> encode_type_registry(
    TypeRegistryIdentity registry, std::span<const TypeDefinition> definitions, std::size_t max_payload_bytes) {
    OperationContext::AllocationLease lease;
    return detail::stage_type_registry(registry, definitions, max_payload_bytes, lease);
}

DocumentResult<FeatureEnvelope> detail::stage_type_registry(
    TypeRegistryIdentity registry, std::span<const TypeDefinition> definitions,
    std::size_t max_payload_bytes, OperationContext::AllocationLease& lease) {
    return detail::translate_document_result([&]() -> DocumentResult<FeatureEnvelope> {
        constexpr std::size_t prefix_bytes = 27;
        constexpr std::size_t entry_bytes = type_entry_bytes;
        const auto limit = std::min<std::size_t>(max_payload_bytes, std::numeric_limits<std::uint16_t>::max());
        if (limit < prefix_bytes || definitions.size() > (limit - prefix_bytes) / entry_bytes) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        auto size = prefix_bytes + definitions.size() * entry_bytes;
        for (const auto& entry : definitions) {
            if (entry.name_space.size() > 255 || entry.name.size() > 255 ||
                entry.name_space.size() + entry.name.size() > limit - size) {
                return DocumentError{Code::resource_limit, 0, entry.local_id};
            }
            size += entry.name_space.size() + entry.name.size();
        }
        detail::require_status(lease.add(size));
        FeatureEnvelope envelope{type_registry_feature, true, std::vector<Byte>(size)};
        BinaryWriter writer(envelope.payload);
        try {
            const auto put = [&](std::size_t width, std::uint64_t value) {
                if (writer.write_uint_le(width, value) != BinaryError::none) {
                    fail(Code::invalid_width, writer.position());
                }
            };
            const auto append = [&](std::span<const Byte> value) {
                if (writer.write_bytes(value) != BinaryError::none) {
                    fail(Code::resource_limit, writer.position());
                }
            };
            put(1, 1);
            append(registry.id);
            put(8, registry.revision);
            put(2, definitions.size());
            for (const auto& entry : definitions) {
                put(2, entry.local_id);
                append(entry.stable_id);
                put(8, entry.revision);
                put(1, static_cast<unsigned>(entry.base));
                put(1, entry.name_space.size());
                put(1, entry.name.size());
                append(std::as_bytes(std::span{entry.name_space}));
                append(std::as_bytes(std::span{entry.name}));
            }
            const auto retained = lease.bytes();
            static_cast<void>(parse_type_registry(envelope.payload, 0, definitions.size(),
                [&](auto offset) { detail::require_status(lease.add(128), offset); },
                [](const auto&, auto) {}));
            detail::require_status(lease.resize_to(retained));
            return envelope;
        } catch (const DocumentError& error) {
            return error;
        }
    });
}

struct DocumentReader::ValidationBudget {
    std::uint64_t bytes;
    std::uint64_t nodes;
    std::uint64_t allocations;
    std::shared_ptr<OperationContext> context{};
    OperationContext::AllocationLease* active_lease = nullptr;
    OperationContext::AllocationLease scratch_lease{};

    static ValidationBudget create(std::uint64_t max_bytes, std::uint64_t max_nodes,
                                   std::uint64_t max_allocs,
                                   std::shared_ptr<OperationContext> ctx,
                                   OperationContext::AllocationLease* lease = nullptr) {
        ValidationBudget budget{max_bytes, max_nodes, max_allocs, std::move(ctx), lease, {}};
        if (budget.context && !budget.active_lease) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(budget.context, 0);
            detail::require_status(status, 0);
            budget.scratch_lease = std::move(acquired);
        } else if (budget.context && budget.active_lease) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(budget.context, 0);
            detail::require_status(status, 0);
            *budget.active_lease = std::move(acquired);
        }
        return budget;
    }

    static ValidationBudget opening(const ReadLimits& limits,
                                    OperationContext::AllocationLease* lease = nullptr) {
        const auto unlimited = std::numeric_limits<std::uint64_t>::max();
        return create(unlimited, unlimited, limits.max_reader_allocation_bytes, limits.context, lease);
    }

    static void spend(std::uint64_t& remaining, std::uint64_t amount, std::uint64_t offset) {
        if (amount > remaining) {
            fail(Code::resource_limit, offset);
        }
        remaining -= amount;
    }

    void checkpoint(std::uint64_t offset) const {
        detail::context_checkpoint(context, offset);
    }

    void materialize(std::uint64_t amount, std::uint64_t offset) {
        spend(bytes, amount, offset);
        if (context) {
            detail::require_status(context->charge_materialized(amount), offset);
        }
    }

    void allocate(std::uint64_t amount, std::uint64_t offset) {
        spend(allocations, amount, offset);
        if (context) {
            auto& target = active_lease ? *active_lease : scratch_lease;
            detail::require_status(target.add(amount), offset);
        }
    }

    void index_entry(std::uint64_t offset) {
        // Allow for a node, allocator bookkeeping and amortized bucket growth.
        allocate(128, offset);
    }

    template<class T>
    void grow(std::vector<T>& values, std::uint64_t offset) {
        const auto capacity = values.capacity();
        if (values.size() < capacity) {
            return;
        }
        const auto next = capacity + std::min(values.max_size() - capacity, std::max<std::size_t>(1, capacity));
        if (next == capacity || next > allocations / sizeof(T)) {
            fail(Code::resource_limit, offset);
        }
        allocate(next * sizeof(T), offset);
        values.reserve(next);
    }

    void visit(std::uint64_t offset, std::uint64_t count = 1) {
        spend(nodes, count, offset);
        if (context) {
            detail::require_status(context->charge_nodes(count), offset);
            detail::require_status(context->charge_work(count), offset);
        }
    }
};

// Attached only to private direct children opened for this validation.
struct DocumentReader::ReferenceCollector {
    SectionGraph graph;
    std::size_t limit;

    void record(std::uint64_t section, std::uint64_t target, std::uint64_t offset) {
        auto& edges = graph.edges;
        if (edges.size() >= limit) throw DocumentError{Code::resource_limit, offset, std::nullopt};
        if (edges.size() == edges.capacity()) {
            const auto next = edges.empty() ? 1 : edges.size() + std::min(edges.size(), limit - edges.size());
            // Account for both buffers while reserve moves the edges.
            detail::require_status(graph.allocation.add(next * sizeof(SectionEdge)), offset);
            edges.reserve(next);
            detail::require_status(graph.allocation.resize_to(edges.capacity() * sizeof(SectionEdge)), offset);
        }
        edges.push_back({section, target});
    }
};

struct DocumentReader::State {
    ReferenceCollector* references = nullptr;
    std::uint64_t section_id = 0;
    explicit State(ReadLimits requested) : limits(std::move(requested)) {}

    ReadLimits limits;
    FormatVersion version{1, 0};
    bool header_parsed = false;
    bool schema_parsed = false;
    OperationContext::AllocationLease metadata_lease{};
    std::uint64_t metadata_bytes = 0;
    OperationContext::RetainedLease retained_backing_lease{};
    std::vector<FeatureEnvelope> features;
    std::shared_ptr<const State> parent;
    std::uint64_t parent_offset = 0;
    std::size_t depth = 0;
    std::vector<SectionInfo> sections;
    std::unordered_map<std::uint64_t, std::size_t> section_index;
    std::span<const Byte> memory;
    std::shared_ptr<const void> shared_memory;
    std::vector<Byte> authenticated_bytes;
#ifndef DDM_DISABLE_MMAP
    std::shared_ptr<detail::WindowSource> windows;
#endif
    mutable std::ifstream file;
    mutable std::mutex file_mutex;
    // Borrowed only inside read_streamed_* calls. Never escapes as a reader.
    detail::StreamReadCursor* forward = nullptr;
    struct ForwardRange {
        std::uint64_t start, end;
        std::ostream& output;
    };
    const ForwardRange* requested = nullptr;
    std::uint64_t size = 0;
    std::uint64_t header_size = 0;
    std::size_t id_width = 0;
    std::size_t length_width = 0;
    std::size_t type_width = 0;
    std::size_t ref_width = 0;
    std::size_t offset_width = 0;
    std::uint64_t bitmap = 0;
    std::uint64_t offsets = 0;
    bool nullable = false;
    struct Block {
        std::uint64_t first;
        std::uint64_t offset;
        std::uint64_t stride;
    };
    std::vector<Block> blocks;
    std::vector<std::uint64_t> list_checkpoints;
    std::vector<Block> runs;
    struct Extent {
        std::uint64_t offset;
        std::uint64_t length;
    };
    // A zero offset denotes a registered field absent from the body.
    std::vector<Extent> field_extents;
    struct BlobChunk {
        std::uint64_t first;
        std::uint64_t stored_offset;
        std::uint64_t stored_length;
        std::uint64_t logical_length;
        std::uint64_t checksum;
        CompressionCodec codec;
    };
    std::vector<BlobChunk> chunks;
    BlobIdentity blob_id{};
    std::uint64_t blob_key_id = 0;
    std::uint64_t logical_size = 0;
    std::vector<Extent> dictionary;
    struct DeltaExtent {
        std::uint64_t offset;
        std::uint64_t removed;
        Extent insertion;
    };
    DeltaInfo delta{};
    std::vector<DeltaExtent> edits;
    SchemaInfo schema_identity{};
    std::vector<SchemaFieldLayout> schema;
    bool variable_record = false;
    std::uint64_t variable_fields = 0;
    Profile profile = Profile::standard;
    RootKind root = RootKind::fields;
    std::uint64_t mode = 0;
    std::uint64_t common_type = 0;
    std::uint64_t stride = 0;
    std::uint64_t bit_width = 0;
    std::uint64_t body = 0;
    std::uint64_t field_count = 0;
    std::vector<Byte> registry_bytes;
    std::vector<FieldRegistryEntry> definitions;
    std::optional<TypeRegistryIdentity> type_catalog;
    std::vector<TypeDefinition> custom_types;
    std::unordered_map<std::uint64_t, std::size_t> field_index;
    std::optional<DocumentError> descriptor_error;

    void checkpoint(std::uint64_t offset = 0) const {
        detail::context_checkpoint(limits.context, offset);
    }

    void annotate_error(DocumentError& error,
                        std::optional<std::uint64_t> logical_index = std::nullopt) const noexcept {
        if (header_parsed) {
            if (!error.path.profile) {
                error.path.profile = profile;
            }
            if (!error.path.version) {
                error.path.version = version;
            }
        }
        if (schema_parsed && !error.path.schema) {
            error.path.schema = schema_identity;
        }
        if (error.field_id && !error.path.field_id) {
            error.path.field_id = error.field_id;
        } else if (error.path.field_id && !error.field_id) {
            error.field_id = error.path.field_id;
        }
        if (logical_index && !error.path.logical_index) {
            error.path.logical_index = logical_index;
        }
    }

    void check_range(std::uint64_t offset, std::uint64_t count) const {
        std::uint64_t end = 0;
        if (offset > size || checked_add(offset, count, end) != BinaryError::none || end > size) {
            fail(Code::truncated_input, offset);
        }
    }

    std::optional<std::span<const Byte>> direct_bytes(std::uint64_t offset, std::size_t count,
                                                            std::shared_ptr<const void>& owner) const {
        check_range(offset, count);
#ifndef DDM_DISABLE_MMAP
        if (windows) return windows->view(offset, count, limits, owner);
#endif
        if (shared_memory || !authenticated_bytes.empty()) {
            return memory.subspan(static_cast<std::size_t>(offset), count);
        }
        if (parent) {
            return parent->direct_bytes(parent_offset + offset, count, owner);
        }
        return std::nullopt;
    }

    void read(std::uint64_t offset, std::span<Byte> out) const {
        check_range(offset, out.size());
        if (out.empty()) {
            return;
        }
        if (forward) {
            if (offset != forward->position()) {
                fail(Code::invalid_structure, offset);
            }
            if (const auto error = forward->read_bytes(out)) {
                throw *error;
            }
            return;
        }
        if (parent && authenticated_bytes.empty()) {
            try {
                parent->read(parent_offset + offset, out);
            } catch (DocumentError& error) {
                error.offset = offset;
                throw;
            }
            return;
        }
#ifndef DDM_DISABLE_MMAP
        if (windows) return windows->read(offset, out, limits);
#endif
        if (limits.trace_read && !parent) limits.trace_read(offset, out.size());
        if (!file.is_open()) {
            std::ranges::copy(memory.subspan(static_cast<std::size_t>(offset), out.size()), out.begin());
            return;
        }
        const std::lock_guard guard(file_mutex);
        if (const auto error = detail::read_exact_at(file, offset, out)) {
            fail(error->code == Code::truncated_input ? Code::io_error : error->code, offset);
        }
    }

    void stream_extent(Extent entry, std::ostream* output, ValueType type = ValueType::bytes,
                       std::span<Byte> retained = {}) const {
        detail::ScalarState scalar;
        if (entry.length == 0) {
            return;
        }
        const auto chunk = static_cast<std::size_t>(std::min<std::uint64_t>({
            entry.length, 64 * 1024, limits.max_value_bytes, limits.max_reader_allocation_bytes}));
        if (chunk == 0) {
            fail(Code::resource_limit, entry.offset);
        }
        OperationContext::AllocationLease lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, chunk);
            detail::require_status(status, entry.offset);
            lease = std::move(acquired);
            if (output) {
                detail::require_status(limits.context->charge_output(entry.length), entry.offset);
            }
        }
        std::vector<Byte> buffer(chunk);
        for (std::uint64_t copied = 0; copied < entry.length;) {
            const auto offset = entry.offset + copied;
            checkpoint(offset);
            const auto amount = static_cast<std::size_t>(std::min<std::uint64_t>(chunk, entry.length - copied));
            auto bytes = std::span{buffer}.first(amount);
            read(offset, bytes);
            detail::validate_chunk(scalar, type, length_width, bytes, offset, entry.length - copied);
            if (!retained.empty()) {
                std::ranges::copy(bytes, retained.data() + static_cast<std::size_t>(copied));
            }
            if (output) {
                if (const auto error = detail::write_exact(*output, offset, bytes)) {
                    throw *error;
                }
            }
            copied += amount;
        }
    }

    std::uint64_t read_uint(std::uint64_t& offset, std::size_t width) const {
        std::array<Byte, 8> storage{};
        auto bytes = std::span{storage}.first(width);
        read(offset, bytes);
        BinaryReader cursor(bytes);
        std::uint64_t value = 0;
        if (cursor.read_uint_le(width, value) != BinaryError::none) {
            fail(Code::invalid_width, offset);
        }
        offset += width;
        return value;
    }

    const TypeDefinition* type_definition(std::uint64_t id) const noexcept {
        if (!custom_type_id(id)) {
            return nullptr;
        }
        const auto found = std::ranges::lower_bound(custom_types, id, {}, &TypeDefinition::local_id);
        return found != custom_types.end() && found->local_id == id ? &*found : nullptr;
    }

    bool admitted_type_number(std::uint64_t id) const noexcept {
        return id <= 0xff || type_definition(id);
    }

    ValueType base_type(ValueType type) const noexcept {
        const auto* definition = type_definition(static_cast<unsigned>(type));
        return definition ? definition->base : type;
    }

    struct ChildValue {
        std::uint64_t key;
        ValueType type;
        std::uint64_t offset;
        std::span<const Byte> bytes;
    };

    ChildValue unwrap_dynamic(ChildValue value) const {
        if (value.type != ValueType::dynamic) {
            return value;
        }
        if (version.minor == 0) {
            fail(Code::unsupported_feature, value.offset);
        }
        BinaryReader reader(value.bytes);
        std::uint64_t actual = 0;
        if (reader.read_uint_le(type_width, actual) != BinaryError::none) {
            fail(Code::truncated_input, value.offset);
        }
        if (!admitted_type_number(actual) || actual == static_cast<unsigned>(ValueType::dynamic)) {
            fail(Code::unsupported_feature, value.offset);
        }
        value.type = static_cast<ValueType>(actual);
        value.offset += type_width;
        value.bytes = value.bytes.subspan(type_width);
        return value;
    }

    static bool composite(ValueType type) noexcept {
        return type == ValueType::record || type == ValueType::list ||
               type == ValueType::tuple || type == ValueType::union_value ||
               type == ValueType::map || type == ValueType::set;
    }

    struct ScalarIdentity {
        ValueType type;
        std::span<const Byte> bytes;

        bool operator<(const ScalarIdentity& other) const {
            if (type != other.type) {
                return type < other.type;
            }
            return std::ranges::lexicographical_compare(bytes, other.bytes);
        }
    };

    static ScalarIdentity scalar_identity(const ChildValue& item) {
        return {item.type, detail::identity_bytes(item.type, item.bytes, item.offset)};
    }

    template<class Visitor>
    void visit_children(ValueType type, std::span<const Byte> bytes, std::uint64_t offset,
                        Visitor visit, ValidationBudget* budget = nullptr,
                        OperationContext::AllocationLease* local_lease = nullptr) const {
        checkpoint(offset);
        BinaryReader cursor(bytes, offset);
        const auto next = [&](std::size_t width) {
            const auto start = cursor.absolute_position();
            std::uint64_t value{};
            if (cursor.read_uint_le(width, value) != BinaryError::none) {
                fail(Code::truncated_input, start);
            }
            return value;
        };
        auto count = type == ValueType::union_value ? 1 : next(length_width);
        if (type == ValueType::map) {
            if (count > limits.max_fields / 2 ||
                checked_mul<std::uint64_t>(count, 2, count) != BinaryError::none) {
                fail(Code::resource_limit, offset);
            }
        }
        if (count > limits.max_fields) {
            fail(Code::resource_limit, offset);
        }
        std::unordered_set<std::uint64_t> seen;
        for (std::uint64_t i = 0; i < count; ++i) {
            const auto start = cursor.absolute_position();
            checkpoint(start);
            auto key = i;
            std::uint64_t raw_type;
            if (type == ValueType::record) {
                key = next(id_width);
                const auto entry = field_index.find(key);
                if (entry != field_index.end()) {
                    if (budget) {
                        budget->index_entry(start);
                    } else if (local_lease && limits.context) {
                        detail::require_status(local_lease->add(128), start);
                    }
                }
                if (entry == field_index.end() || !seen.insert(key).second) {
                    fail(Code::invalid_structure, start);
                }
                raw_type = definitions[entry->second].type_id;
            } else {
                raw_type = next(type_width);
            }
            const auto length = next(length_width);
            const auto payload_offset = cursor.absolute_position();
            BinaryReader payload_cursor(std::span<const Byte>{});
            if (cursor.read_subreader(length, payload_cursor) != BinaryError::none) {
                fail(Code::truncated_input, payload_offset);
            }
            if (!admitted_type_number(raw_type)) {
                fail(Code::unsupported_feature, payload_offset);
            }
            const auto child = ChildValue{key, static_cast<ValueType>(raw_type),
                                          payload_cursor.origin(), payload_cursor.bytes()};
            visit(unwrap_dynamic(child));
        }
        if (!cursor.at_end()) {
            fail(Code::invalid_structure, cursor.absolute_position());
        }
    }

    DecimalParts split_decimal(std::span<const Byte> bytes, std::uint64_t offset) const {
        BinaryReader reader(bytes, offset);
        const auto component = [&]() {
            const auto start = reader.absolute_position();
            std::uint64_t length = 0;
            if (reader.read_uint_le(length_width, length) != BinaryError::none) {
                fail(Code::truncated_input, start);
            }
            const auto payload = reader.absolute_position();
            if (length == 0) {
                fail(Code::invalid_structure, payload);
            }
            BinaryReader value_cursor(std::span<const Byte>{});
            if (reader.read_subreader(length, value_cursor) != BinaryError::none) {
                fail(Code::truncated_input, payload);
            }
            return value_cursor.bytes();
        };
        const auto coefficient = component();
        const auto exponent = component();
        if (!reader.at_end()) {
            fail(Code::invalid_structure, reader.absolute_position());
        }
        return {coefficient, exponent};
    }

    bool supported_type(ValueType type) const noexcept {
        switch (base_type(type)) {
            case ValueType::null:
            case ValueType::boolean:
            case ValueType::integer:
            case ValueType::unsigned_integer:
            case ValueType::string:
            case ValueType::bytes:
            case ValueType::reference:
                return true;
            case ValueType::floating:
            case ValueType::decimal:
            case ValueType::timestamp:
            case ValueType::duration:
            case ValueType::record:
            case ValueType::list:
            case ValueType::map:
            case ValueType::set:
            case ValueType::tuple:
            case ValueType::union_value:
            case ValueType::opaque:
            case ValueType::dynamic:
                return version.minor != 0;
        }
        return false;
    }

    void observe_descriptor(std::uint64_t raw_type, std::uint64_t offset,
                            std::optional<std::uint64_t> id = std::nullopt) {
        if (!descriptor_error && (!admitted_type_number(raw_type) || !supported_type(static_cast<ValueType>(raw_type)))) {
            descriptor_error = DocumentError{Code::unsupported_feature, offset, id};
        }
    }

    void validate_value(ValueType type, std::span<const Byte> bytes, std::uint64_t offset,
                        std::size_t depth, std::uint64_t& nodes, ValidationBudget* budget = nullptr) const {
        checkpoint(offset);
        if (limits.context) {
            detail::require_status(limits.context->check_recursion(depth), offset);
        }
        if (budget) {
            budget->visit(offset);
        } else if (limits.context) {
            detail::require_status(limits.context->charge_nodes(1), offset);
        }
        if (!supported_type(type)) {
            fail(Code::unsupported_feature, offset);
        }
        type = base_type(type);
        if (composite(type)) {
            if (depth >= std::min<std::size_t>(limits.max_value_depth, 256)) {
                fail(Code::resource_limit, offset);
            }
            OperationContext::AllocationLease index_lease;
            if (!budget && limits.context) {
                auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
                detail::require_status(status, offset);
                index_lease = std::move(acquired);
            }
            std::set<ScalarIdentity> identities;
            visit_children(type, bytes, offset, [&](const ChildValue& item) {
                if (nodes == limits.max_fields) {
                    fail(Code::resource_limit, item.offset);
                }
                ++nodes;
                validate_value(item.type, item.bytes, item.offset, depth + 1, nodes, budget);
                if (type == ValueType::set || (type == ValueType::map && item.key % 2 == 0)) {
                    checkpoint(item.offset);
                    if (limits.context) {
                        detail::require_status(limits.context->charge_work(1), item.offset);
                    }
                    const auto identity = scalar_identity(item);
                    if (budget) {
                        budget->index_entry(item.offset);
                    } else if (limits.context) {
                        detail::require_status(index_lease.add(128), item.offset);
                    }
                    if (!identities.insert(identity).second) {
                        fail(Code::invalid_structure, item.offset);
                    }
                }
            }, budget, !budget ? &index_lease : nullptr);
            return;
        }

        switch (type) {
            case ValueType::floating:
                if (bytes.size() != 4 && bytes.size() != 8) {
                    fail(Code::invalid_structure, offset);
                }
                return;
            case ValueType::decimal:
                static_cast<void>(split_decimal(bytes, offset));
                return;
            case ValueType::null:
                if (!bytes.empty()) {
                    fail(Code::invalid_structure, offset);
                }
                return;
            case ValueType::boolean:
                if (bytes.size() != 1 || bytes.front() > Byte{1}) {
                    fail(Code::invalid_structure, offset);
                }
                return;
            case ValueType::integer:
            case ValueType::unsigned_integer:
            case ValueType::timestamp:
            case ValueType::duration:
                if (bytes.empty()) {
                    fail(Code::invalid_structure, offset);
                }
                return;
            case ValueType::string:
                validate_utf8(bytes, offset);
                return;
            case ValueType::bytes:
            case ValueType::opaque:
                return;
            case ValueType::reference:
                static_cast<void>(reference_id(type, bytes, offset));
                return;
            default:
                fail(Code::unsupported_feature, offset);
        }
    }

    void check_value_size(std::uint64_t type, std::uint64_t offset, std::uint64_t length) const {
        if (!admitted_type_number(type)) {
            fail(Code::unsupported_feature, offset);
        }
        if (length > limits.max_value_bytes) {
            fail(Code::resource_limit, offset);
        }
    }

    FieldValue read_value(std::uint64_t type, std::uint64_t offset, std::uint64_t length,
                          ValidationBudget* budget = nullptr,
                          OperationContext::AllocationLease* owner = nullptr) const {
        checkpoint(offset);
        check_value_size(type, offset, length);
        OperationContext::AllocationLease transient_lease;
        if (budget) {
            budget->materialize(length, offset);
            budget->allocate(length, offset);
        } else if (limits.context) {
            detail::require_status(limits.context->charge_materialized(length), offset);
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, length);
            detail::require_status(status, offset);
            transient_lease = std::move(acquired);
        }
        FieldValue value{static_cast<ValueType>(type), {}};
        if (length > value.bytes.max_size()) {
            fail(Code::resource_limit, offset);
        }
        value.bytes.resize(static_cast<std::size_t>(length));
        read(offset, value.bytes);
        std::uint64_t nodes = 0;
        const auto actual = unwrap_dynamic({0, value.type, offset, value.bytes});
        validate_value(actual.type, actual.bytes, actual.offset, 0, nodes, budget);
        if (value.type == ValueType::dynamic) {
            value.type = actual.type;
            value.bytes.erase(value.bytes.begin(), value.bytes.begin() +
                              static_cast<std::ptrdiff_t>(type_width));
        }
        if (owner) *owner = std::move(transient_lease);
        return value;
    }

    void spend_work(std::uint64_t& work, std::uint64_t amount, std::uint64_t offset) const {
        checkpoint(offset);
        ValidationBudget::spend(work, amount, offset);
        if (limits.context) {
            detail::require_status(limits.context->charge_work(amount), offset);
        }
    }

    struct DecimalCanonicalParts {
        std::vector<Byte> coefficient;
        std::vector<Byte> exponent;
    };

    static std::uint64_t canonical_float_bits(std::span<const Byte> bytes, std::uint64_t offset) {
        const auto value = FloatValue::from_bytes(bytes);
        if (!value) {
            fail(Code::invalid_structure, offset);
        }
        return value->canonical_bits();
    }

    DecimalCanonicalParts canonical_decimal_parts(std::span<const Byte> bytes, std::uint64_t& work) const {
        spend_work(work, bytes.size(), 0);
        const auto [coefficient, exponent] = split_decimal(bytes, 0);
        const auto normalized = scalar_identity({0, ValueType::integer, 0, coefficient}).bytes;
        const bool negative = normalized.back() >= Byte{0x80};

        OperationContext::AllocationLease scratch_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(
                limits.context, normalized.size() + 1);
            detail::require_status(status, 0);
            scratch_lease = std::move(acquired);
        }
        std::vector<Byte> magnitude(normalized.begin(), normalized.end());
        if (negative) {
            negate(magnitude);
        }
        while (magnitude.size() > 1 && magnitude.back() == Byte{0}) {
            magnitude.pop_back();
        }

        auto removed = std::uint64_t{0};
        while (magnitude.size() != 1 || magnitude.front() != Byte{0}) {
            spend_work(work, magnitude.size(), 0);
            unsigned remainder = 0;
            for (auto i = magnitude.rbegin(); i != magnitude.rend(); ++i) {
                remainder = (remainder * 256 + std::to_integer<unsigned>(*i)) % 10;
            }
            if (remainder != 0) {
                break;
            }
            spend_work(work, magnitude.size(), 0);
            for (auto i = magnitude.rbegin(); i != magnitude.rend(); ++i) {
                const auto value = remainder * 256 + std::to_integer<unsigned>(*i);
                *i = static_cast<Byte>(value / 10);
                remainder = value % 10;
            }
            if (magnitude.size() > 1 && magnitude.back() == Byte{0}) {
                magnitude.pop_back();
            }
            ++removed;
        }

        if (magnitude.size() == 1 && magnitude.front() == Byte{0}) {
            return {{Byte{0}}, {Byte{0}}};
        }
        magnitude.push_back(Byte{0});
        if (negative) {
            negate(magnitude);
        }
        magnitude.resize(scalar_identity({0, ValueType::integer, 0, magnitude}).bytes.size());

        const auto normalized_exponent = scalar_identity({0, ValueType::integer, 0, exponent}).bytes;
        const auto extension = normalized_exponent.back() >= Byte{0x80} ? Byte{0xff} : Byte{0};
        const auto adjusted_size = std::max(normalized_exponent.size(), sizeof(removed)) + 1;
        spend_work(work, adjusted_size, 0);
        if (limits.context) {
            detail::require_status(scratch_lease.add(adjusted_size), 0);
        }
        std::vector<Byte> adjusted(adjusted_size, extension);
        std::ranges::copy(normalized_exponent, adjusted.begin());
        auto carry = removed;
        for (std::size_t i = 0; i < adjusted.size() && carry != 0; ++i) {
            const auto sum = std::to_integer<std::uint64_t>(adjusted[i]) + (carry & 0xffu);
            adjusted[i] = static_cast<Byte>(sum & 0xffu);
            carry = (carry >> 8) + (sum >> 8);
        }
        adjusted.resize(scalar_identity({0, ValueType::integer, 0, adjusted}).bytes.size());
        return {std::move(magnitude), std::move(adjusted)};
    }

    const FieldRegistryEntry* find_field_def(std::uint64_t id) const noexcept {
        const auto entry = field_index.find(id);
        return entry != field_index.end() ? &definitions[entry->second] : nullptr;
    }

    void validate_scalar_borrowed(ValueType type, std::span<const Byte> bytes, std::uint64_t offset) const {
        const auto logical = base_type(type);
        switch (logical) {
            case ValueType::floating:
                if (bytes.size() != 4 && bytes.size() != 8) {
                    fail(Code::invalid_structure, offset);
                }
                return;
            case ValueType::decimal:
                static_cast<void>(split_decimal(bytes, offset));
                return;
            case ValueType::null:
                if (!bytes.empty()) {
                    fail(Code::invalid_structure, offset);
                }
                return;
            case ValueType::boolean:
                if (bytes.size() != 1 || bytes.front() > Byte{1}) {
                    fail(Code::invalid_structure, offset);
                }
                return;
            case ValueType::integer:
            case ValueType::unsigned_integer:
            case ValueType::timestamp:
            case ValueType::duration:
                if (bytes.empty()) {
                    fail(Code::invalid_structure, offset);
                }
                return;
            case ValueType::string:
                validate_utf8(bytes, offset);
                return;
            case ValueType::bytes:
            case ValueType::opaque:
                return;
            case ValueType::reference:
                static_cast<void>(reference_id(type, bytes, offset));
                return;
            default:
                fail(Code::unsupported_feature, offset);
        }
    }

    static bool map_set_key_type(ValueType logical) noexcept {
        return logical == ValueType::null || logical == ValueType::boolean ||
               logical == ValueType::integer || logical == ValueType::unsigned_integer ||
               logical == ValueType::string || logical == ValueType::bytes ||
               logical == ValueType::timestamp || logical == ValueType::duration;
    }

    static std::span<const Byte> canonical_scalar_span(ValueType logical, std::span<const Byte> bytes) noexcept {
        if (logical == ValueType::unsigned_integer) {
            auto n = bytes.size();
            while (n > 1 && bytes[n - 1] == Byte{0}) {
                --n;
            }
            return bytes.first(n);
        }
        if (logical == ValueType::integer || logical == ValueType::timestamp || logical == ValueType::duration) {
            auto n = bytes.size();
            const bool negative = bytes[n - 1] >= Byte{0x80};
            while (n > 1) {
                if (negative) {
                    if (bytes[n - 1] == Byte{0xff} && bytes[n - 2] >= Byte{0x80}) {
                        --n;
                    } else {
                        break;
                    }
                } else if (bytes[n - 1] == Byte{0} && bytes[n - 2] < Byte{0x80}) {
                    --n;
                } else {
                    break;
                }
            }
            return bytes.first(n);
        }
        return bytes;
    }

    std::strong_ordering compare_canonical_scalar(
        ValueType a_type, std::span<const Byte> a_bytes,
        ValueType b_type, std::span<const Byte> b_bytes) const noexcept {
        const auto cmp_le_u64 = [](std::uint64_t x, std::uint64_t y) noexcept -> std::strong_ordering {
            for (unsigned i = 0; i < 8; ++i) {
                const auto xb = (x >> (i * 8u)) & 0xffu;
                const auto yb = (y >> (i * 8u)) & 0xffu;
                if (xb != yb) {
                    return xb <=> yb;
                }
            }
            return std::strong_ordering::equal;
        };
        const auto* ac = type_definition(static_cast<unsigned>(a_type));
        const auto* bc = type_definition(static_cast<unsigned>(b_type));
        const auto a_tag = ac ? 0xffu : static_cast<unsigned>(a_type);
        const auto b_tag = bc ? 0xffu : static_cast<unsigned>(b_type);
        if (a_tag != b_tag) {
            return a_tag <=> b_tag;
        }
        if (ac && bc) {
            const auto a_base = canonical_scalar_span(ac->base, a_bytes);
            const auto b_base = canonical_scalar_span(bc->base, b_bytes);
            const auto a_body = static_cast<std::uint64_t>(
                8 + ac->name_space.size() + ac->stable_id.size() + 8 + 9 + a_base.size());
            const auto b_body = static_cast<std::uint64_t>(
                8 + bc->name_space.size() + bc->stable_id.size() + 8 + 9 + b_base.size());
            if (const auto ord = cmp_le_u64(a_body, b_body); ord != 0) {
                return ord;
            }
            if (const auto ord = cmp_le_u64(ac->name_space.size(), bc->name_space.size()); ord != 0) {
                return ord;
            }
            if (const auto ord = std::lexicographical_compare_three_way(
                    ac->name_space.begin(), ac->name_space.end(),
                    bc->name_space.begin(), bc->name_space.end()); ord != 0) {
                return ord;
            }
            if (const auto ord = std::lexicographical_compare_three_way(
                    ac->stable_id.begin(), ac->stable_id.end(),
                    bc->stable_id.begin(), bc->stable_id.end()); ord != 0) {
                return ord;
            }
            if (const auto ord = cmp_le_u64(ac->revision, bc->revision); ord != 0) {
                return ord;
            }
            a_type = ac->base;
            b_type = bc->base;
        }
        const auto a_canon = canonical_scalar_span(a_type, a_bytes);
        const auto b_canon = canonical_scalar_span(b_type, b_bytes);
        if (const auto ord = cmp_le_u64(a_canon.size(), b_canon.size()); ord != 0) {
            return ord;
        }
        return std::lexicographical_compare_three_way(
            a_canon.begin(), a_canon.end(), b_canon.begin(), b_canon.end());
    }

    static std::uint64_t read_cursor_uint(BinaryReader& cursor, std::size_t width, Code on_trunc = Code::truncated_input) {
        std::uint64_t value = 0;
        if (cursor.read_uint_le(width, value) != BinaryError::none) {
            fail(on_trunc, cursor.absolute_position());
        }
        return value;
    }

    ChildValue unwrap_borrowed(ValueType type, std::span<const Byte> bytes, std::uint64_t offset,
                               std::uint64_t key = 0) const {
        if (!admitted_type_number(static_cast<unsigned>(type)) || !supported_type(type)) {
            fail(Code::unsupported_feature, offset);
        }
        const auto unwrapped = unwrap_dynamic({key, type, offset, bytes});
        if (!admitted_type_number(static_cast<unsigned>(unwrapped.type)) ||
            !supported_type(unwrapped.type)) {
            fail(Code::unsupported_feature, unwrapped.offset);
        }
        return unwrapped;
    }

    std::uint64_t parse_composite_count(ValueType logical, BinaryReader& cursor, std::uint64_t offset) const {
        const auto count = logical == ValueType::union_value ? std::uint64_t{1}
                                                             : read_cursor_uint(cursor, length_width);
        const auto cap = logical == ValueType::map ? limits.max_fields / 2 : limits.max_fields;
        if (count > cap) {
            fail(Code::resource_limit, offset);
        }
        return count;
    }

    ChildValue next_composite_child(ValueType container_logical, BinaryReader& cursor, std::uint64_t index) const {
        const auto entry_offset = cursor.absolute_position();
        std::uint64_t key = index;
        std::uint64_t declared_type = 0;
        if (container_logical == ValueType::record) {
            key = read_cursor_uint(cursor, id_width);
            const auto* def = find_field_def(key);
            if (!def) {
                fail(Code::invalid_structure, entry_offset);
            }
            declared_type = def->type_id;
        } else {
            declared_type = read_cursor_uint(cursor, type_width);
        }
        if (!admitted_type_number(declared_type)) {
            fail(Code::unsupported_feature, entry_offset);
        }
        const auto len = read_cursor_uint(cursor, length_width);
        if (len > limits.max_value_bytes) {
            fail(Code::resource_limit, entry_offset);
        }
        std::size_t len_size = 0;
        std::span<const Byte> payload;
        if (narrow_to_size(len, len_size) != BinaryError::none ||
            cursor.read_bytes(len_size, payload) != BinaryError::none) {
            fail(Code::truncated_input, entry_offset);
        }
        const auto payload_offset = cursor.absolute_position() - payload.size();
        return unwrap_borrowed(static_cast<ValueType>(declared_type), payload, payload_offset, key);
    }

    const FieldRegistryEntry* path_field(const NestedPathSegment& step, std::uint64_t& work) const {
        if (step.kind == PathSegmentKind::field_id) return find_field_def(step.id_or_index);
        if (step.kind != PathSegmentKind::field_name) fail(Code::invalid_structure, 0);
        const FieldRegistryEntry* match = nullptr;
        for (const auto& entry : definitions) {
            spend_work(work, 1 + entry.name.size(), 0);
            if (entry.name != step.field_name) continue;
            if (match) fail(Code::invalid_structure, 0);
            match = &entry;
        }
        return match;
    }

    // The whole document has already passed validation. Walk bounded frames
    // without materializing a new value at each level.
    std::optional<BorrowedFieldValue> path_child(BorrowedFieldValue parent, const NestedPathSegment& step,
                                                  bool& dynamic, std::uint64_t& work) const {
        const auto type = base_type(parent.type);
        const auto expected = [&](ValueType actual) {
            if (step.expected_type != ValueType::null && step.expected_type != actual)
                fail(Code::conflict, 0);
        };
        const bool was_dynamic = std::exchange(dynamic, false);
        std::uint64_t target = step.id_or_index;
        std::span<const Byte> identity;
        switch (step.kind) {
            case PathSegmentKind::field_id:
            case PathSegmentKind::field_name: {
                if (type != ValueType::record) fail(Code::invalid_structure, 0);
                const auto* field = path_field(step, work);
                if (!field) return std::nullopt;
                target = field->id;
                dynamic = field->type_id == static_cast<unsigned>(ValueType::dynamic);
                break;
            }
            case PathSegmentKind::index:
                if (type != ValueType::list && type != ValueType::tuple && type != ValueType::set)
                    fail(Code::invalid_structure, 0);
                break;
            case PathSegmentKind::map_key:
                if (type != ValueType::map) fail(Code::invalid_structure, 0);
                if (!map_set_key_type(step.key.type)) fail(Code::unsupported_feature, 0);
                check_value_size(static_cast<unsigned>(step.key.type), 0, step.key.bytes.size());
                spend_work(work, step.key.bytes.size(), 0);
                validate_scalar_borrowed(step.key.type, step.key.bytes, 0);
                identity = detail::identity_bytes(step.key.type, step.key.bytes, 0);
                break;
            case PathSegmentKind::union_branch:
                if (type != ValueType::union_value) fail(Code::invalid_structure, 0);
                target = 0;
                break;
            case PathSegmentKind::dynamic_inner:
                // field_view and next_composite_child resolve the tag on read.
                if (!was_dynamic) fail(Code::invalid_structure, 0);
                expected(parent.type);
                return parent;
            default:
                fail(Code::unsupported_feature, 0);
        }

        BinaryReader cursor(parent.bytes);
        const auto count = parse_composite_count(type, cursor, 0);
        for (std::uint64_t i = 0; i < count; ++i) {
            spend_work(work, 1, cursor.absolute_position());
            if (type == ValueType::map) {
                const auto key = next_composite_child(type, cursor, 2 * i);
                const auto value = next_composite_child(type, cursor, 2 * i + 1);
                spend_work(work, key.bytes.size(), key.offset);
                if (key.type == step.key.type && std::ranges::equal(identity, scalar_identity(key).bytes))
                    return BorrowedFieldValue{value.type, value.bytes};
            } else {
                const auto child = next_composite_child(type, cursor, i);
                if (child.key != target) continue;
                if (type == ValueType::union_value) expected(child.type);
                return BorrowedFieldValue{child.type, child.bytes};
            }
        }
        return std::nullopt;
    }

    std::optional<BorrowedFieldValue> nested_at_borrowed(BorrowedFieldValue value, std::uint64_t index) const {
        checkpoint(0);
        const auto actual = unwrap_borrowed(value.type, value.bytes, 0);
        check_value_size(static_cast<std::uint64_t>(actual.type), actual.offset, actual.bytes.size());
        const auto logical = base_type(actual.type);
        if (logical != ValueType::list && logical != ValueType::tuple &&
            logical != ValueType::set && logical != ValueType::union_value) {
            fail(Code::invalid_structure, 0);
        }
        BinaryReader cursor(actual.bytes);
        const auto count = parse_composite_count(logical, cursor, 0);
        auto work = limits.max_canonical_work;
        for (std::uint64_t i = 0; i < count; ++i) {
            spend_work(work, 1, cursor.absolute_position());
            const auto child = next_composite_child(logical, cursor, i);
            if (i == index) {
                if (logical == ValueType::union_value && !cursor.at_end()) {
                    fail(Code::invalid_structure, cursor.absolute_position());
                }
                const auto child_logical = base_type(child.type);
                if (!composite(child_logical)) {
                    validate_scalar_borrowed(child.type, child.bytes, child.offset);
                } else {
                    check_value_size(static_cast<std::uint64_t>(child.type), child.offset, child.bytes.size());
                }
                return BorrowedFieldValue{child.type, child.bytes};
            }
        }
        if (!cursor.at_end()) {
            fail(Code::invalid_structure, cursor.absolute_position());
        }
        return std::nullopt;
    }

    std::optional<BorrowedFieldValue> nested_field_borrowed(BorrowedFieldValue value, std::uint64_t id) const {
        checkpoint(0);
        const auto actual = unwrap_borrowed(value.type, value.bytes, 0);
        check_value_size(static_cast<std::uint64_t>(actual.type), actual.offset, actual.bytes.size());
        if (base_type(actual.type) != ValueType::record) {
            fail(Code::invalid_structure, 0);
        }
        BinaryReader cursor(actual.bytes);
        const auto count = read_cursor_uint(cursor, length_width);
        auto work = limits.max_canonical_work;
        for (std::uint64_t i = 0; i < count; ++i) {
            spend_work(work, 1, cursor.absolute_position());
            const auto child = next_composite_child(ValueType::record, cursor, i);
            if (child.key == id) {
                const auto child_logical = base_type(child.type);
                if (!composite(child_logical)) {
                    validate_scalar_borrowed(child.type, child.bytes, child.offset);
                } else {
                    check_value_size(static_cast<std::uint64_t>(child.type), child.offset, child.bytes.size());
                }
                return BorrowedFieldValue{child.type, child.bytes};
            }
        }
        if (!cursor.at_end()) {
            fail(Code::invalid_structure, cursor.absolute_position());
        }
        return std::nullopt;
    }

    std::optional<BorrowedMapEntry> map_entry_borrowed(BorrowedFieldValue value, std::uint64_t index,
                                                        const MapVisitor* visitor = nullptr) const {
        checkpoint(0);
        const auto actual = unwrap_borrowed(value.type, value.bytes, 0);
        check_value_size(static_cast<std::uint64_t>(actual.type), actual.offset, actual.bytes.size());
        if (base_type(actual.type) != ValueType::map) {
            fail(Code::invalid_structure, 0);
        }
        BinaryReader cursor(actual.bytes);
        const auto count = read_cursor_uint(cursor, length_width);
        auto work = limits.max_canonical_work;
        for (std::uint64_t i = 0; i < count; ++i) {
            if (visitor && i >= limits.max_fields) {
                fail(Code::resource_limit, cursor.absolute_position());
            }
            spend_work(work, 1, cursor.absolute_position());
            const auto key = next_composite_child(ValueType::map, cursor, i * 2);
            const auto val = next_composite_child(ValueType::map, cursor, i * 2 + 1);
            if (visitor || i == index) {
                if (!map_set_key_type(key.type)) {
                    fail(Code::unsupported_feature, key.offset);
                }
                validate_scalar_borrowed(key.type, key.bytes, key.offset);
                const auto val_logical = base_type(val.type);
                if (!composite(val_logical)) {
                    validate_scalar_borrowed(val.type, val.bytes, val.offset);
                } else {
                    check_value_size(static_cast<std::uint64_t>(val.type), val.offset, val.bytes.size());
                }
                const BorrowedMapEntry entry{{key.type, key.bytes}, {val.type, val.bytes}};
                if (!visitor) {
                    return entry;
                }
                if (!(*visitor)(i, entry)) {
                    return std::nullopt;
                }
            }
        }
        if (!cursor.at_end()) {
            fail(Code::invalid_structure, cursor.absolute_position());
        }
        return std::nullopt;
    }

    void visit_composite_borrowed(BorrowedFieldValue value,
                                  const std::function<bool(const CompositeNodeView&)>& visitor) const {
        checkpoint(0);
        const auto root = unwrap_borrowed(value.type, value.bytes, 0);
        check_value_size(static_cast<std::uint64_t>(root.type), root.offset, root.bytes.size());
        auto work = limits.max_canonical_work;
        std::uint64_t visited_nodes = 0;
        const auto count_node = [&](std::uint64_t offset) {
            if (visited_nodes == limits.max_fields) {
                fail(Code::resource_limit, offset);
            }
            ++visited_nodes;
            if (limits.context) {
                detail::require_status(limits.context->charge_nodes(1), offset);
            }
            spend_work(work, 1, offset);
        };

        const auto root_logical = base_type(root.type);
        count_node(root.offset);
        if (!composite(root_logical)) {
            validate_scalar_borrowed(root.type, root.bytes, root.offset);
            static_cast<void>(visitor(CompositeNodeView{
                0, root_logical, 0, std::nullopt, false, {root.type, root.bytes}}));
            return;
        }
        const auto depth_cap = std::min<std::size_t>(limits.max_value_depth, 256);
        if (0 >= depth_cap) {
            fail(Code::resource_limit, root.offset);
        }
        if (limits.context) {
            detail::require_status(limits.context->check_recursion(0), root.offset);
        }
        BinaryReader root_cursor(root.bytes);
        const auto root_count = parse_composite_count(root_logical, root_cursor, root.offset);
        std::uint64_t root_items = root_count;
        if (root_logical == ValueType::map &&
            checked_mul<std::uint64_t>(root_count, 2, root_items) != BinaryError::none) {
            fail(Code::resource_limit, root.offset);
        }
        if (!visitor(CompositeNodeView{
                0, root_logical, 0, std::nullopt, false, {root.type, root.bytes}})) {
            return;
        }

        struct IterativeFrame {
            std::size_t depth = 0;
            ValueType container_type = ValueType::null;
            std::uint64_t total_items = 0;
            std::uint64_t next_index = 0;
            BinaryReader cursor{std::span<const Byte>{}};
        };
        std::vector<IterativeFrame> stack;
        OperationContext::AllocationLease stack_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
            detail::require_status(status, root.offset);
            stack_lease = std::move(acquired);
        }
        const auto sync_stack_lease = [&](std::uint64_t offset) {
            if (limits.context) {
                detail::require_status(
                    stack_lease.resize_to(stack.capacity() * sizeof(IterativeFrame)), offset);
            }
        };
        stack.reserve(4);
        sync_stack_lease(root.offset);
        stack.push_back({1, root_logical, root_items, 0, root_cursor});

        while (!stack.empty()) {
            auto& top = stack.back();
            if (top.next_index >= top.total_items) {
                if (!top.cursor.at_end()) {
                    fail(Code::invalid_structure, top.cursor.absolute_position());
                }
                stack.pop_back();
                continue;
            }
            const auto child_index = top.next_index++;
            const auto child = next_composite_child(top.container_type, top.cursor, child_index);
            count_node(child.offset);
            const auto child_logical = base_type(child.type);
            if (!composite(child_logical)) {
                validate_scalar_borrowed(child.type, child.bytes, child.offset);
            }
            const auto node_index = top.container_type == ValueType::map ? child_index / 2 : child_index;
            const auto field_id = top.container_type == ValueType::record
                                      ? std::optional<std::uint64_t>{child.key}
                                      : std::nullopt;
            const bool is_map_key = top.container_type == ValueType::map && (child_index % 2 == 0);
            if (is_map_key && !map_set_key_type(child.type)) {
                fail(Code::unsupported_feature, child.offset);
            }
            if (top.container_type == ValueType::set && !map_set_key_type(child.type)) {
                fail(Code::unsupported_feature, child.offset);
            }
            if (!visitor(CompositeNodeView{
                    top.depth, top.container_type, node_index, field_id, is_map_key,
                    {child.type, child.bytes}})) {
                return;
            }
            if (composite(child_logical)) {
                if (top.depth >= depth_cap) {
                    fail(Code::resource_limit, child.offset);
                }
                if (limits.context) {
                    detail::require_status(limits.context->check_recursion(top.depth), child.offset);
                }
                BinaryReader child_cursor(child.bytes);
                const auto count = parse_composite_count(child_logical, child_cursor, child.offset);
                auto items = count;
                if (child_logical == ValueType::map &&
                    checked_mul<std::uint64_t>(count, 2, items) != BinaryError::none) {
                    fail(Code::resource_limit, child.offset);
                }
                const auto next_depth = top.depth + 1;
                stack.push_back({next_depth, child_logical, items, 0, child_cursor});
                sync_stack_lease(child.offset);
            }
        }
    }

    struct SizeFrame {
        std::size_t depth = 0;
        ValueType container_type = ValueType::null;
        std::span<const Byte> raw_payload{};
        std::uint64_t total_items = 0;
        std::uint64_t next_index = 0;
        BinaryReader cursor{std::span<const Byte>{}};
        std::uint64_t body_bytes = 8;
        bool sorted_so_far = true;
        bool has_prev = false;
        std::uint64_t prev_id = 0;
        ValueType prev_key_type = ValueType::null;
        std::span<const Byte> prev_key_bytes{};
    };

    static std::uint64_t add_checked_len(std::uint64_t a, std::uint64_t b, std::uint64_t offset) {
        std::uint64_t sum = 0;
        if (checked_add<std::uint64_t>(a, b, sum) != BinaryError::none) {
            fail(Code::resource_limit, offset);
        }
        return sum;
    }

    void verify_unique_keys_batched(ValueType container_type, std::span<const Byte> raw_payload,
                                    std::uint64_t item_count, std::uint64_t& work) const {
        struct KeySlot {
            std::uint64_t id = 0;
            ValueType logical = ValueType::null;
            std::span<const Byte> bytes{};
        };
        const auto cmp_slot = [&](const KeySlot& a, const KeySlot& b) -> std::strong_ordering {
            if (container_type == ValueType::record) {
                return a.id <=> b.id;
            }
            return compare_canonical_scalar(a.logical, a.bytes, b.logical, b.bytes);
        };
        std::array<KeySlot, 8> batch{};
        bool has_prev = false;
        KeySlot prev{};
        std::uint64_t checked = 0;
        while (checked < item_count) {
            std::size_t count = 0;
            BinaryReader cursor(raw_payload);
            const auto count_hdr = read_cursor_uint(cursor, length_width);
            static_cast<void>(count_hdr);
            for (std::uint64_t i = 0; i < item_count; ++i) {
                spend_work(work, 1, cursor.absolute_position());
                KeySlot candidate{};
                if (container_type == ValueType::record) {
                    const auto child = next_composite_child(ValueType::record, cursor, i);
                    candidate.id = child.key;
                } else if (container_type == ValueType::set) {
                    const auto child = next_composite_child(ValueType::set, cursor, i);
                    candidate.logical = child.type;
                    candidate.bytes = child.bytes;
                } else {
                    const auto k = next_composite_child(ValueType::map, cursor, i * 2);
                    const auto v = next_composite_child(ValueType::map, cursor, i * 2 + 1);
                    static_cast<void>(v);
                    candidate.logical = k.type;
                    candidate.bytes = k.bytes;
                }
                if (has_prev) {
                    const auto order = cmp_slot(candidate, prev);
                    if (order <= 0) {
                        continue;
                    }
                }
                std::size_t insert_pos = count;
                for (std::size_t j = 0; j < count; ++j) {
                    const auto order = cmp_slot(candidate, batch[j]);
                    if (order == 0) {
                        fail(Code::invalid_structure, cursor.absolute_position());
                    }
                    if (order < 0) {
                        insert_pos = j;
                        break;
                    }
                }
                if (count < batch.size()) {
                    for (std::size_t j = count; j > insert_pos; --j) {
                        batch[j] = batch[j - 1];
                    }
                    batch[insert_pos] = candidate;
                    ++count;
                } else if (insert_pos < batch.size()) {
                    for (std::size_t j = batch.size() - 1; j > insert_pos; --j) {
                        batch[j] = batch[j - 1];
                    }
                    batch[insert_pos] = candidate;
                }
            }
            if (count == 0) {
                break;
            }
            has_prev = true;
            prev = batch[count - 1];
            checked += count;
        }
    }

    std::uint64_t canonical_scalar_size(ValueType type, std::span<const Byte> bytes, std::uint64_t offset,
                                        std::uint64_t& work, bool validate) const {
        if (const auto* custom = type_definition(static_cast<unsigned>(type))) {
            if (composite(custom->base)) {
                fail(Code::unsupported_feature, offset);
            }
            const auto base_total = canonical_scalar_size(custom->base, bytes, offset, work, validate);
            const auto header = add_checked_len(
                8 + static_cast<std::uint64_t>(custom->name_space.size()) + custom->stable_id.size(),
                8, offset);
            return add_checked_len(9, add_checked_len(header, base_total, offset), offset);
        }
        if (type == ValueType::opaque || type == ValueType::reference ||
            static_cast<unsigned>(type) > 0xff) {
            fail(Code::unsupported_feature, offset);
        }
        if (type == ValueType::floating) {
            if (validate) {
                validate_scalar_borrowed(type, bytes, offset);
            }
            return 17;
        }
        if (type == ValueType::decimal) {
            const auto parts = canonical_decimal_parts(bytes, work);
            return add_checked_len(9, 16 + parts.coefficient.size() + parts.exponent.size(), offset);
        }
        if (!map_set_key_type(type)) {
            fail(Code::unsupported_feature, offset);
        }
        if (validate) {
            validate_scalar_borrowed(type, bytes, offset);
        }
        return add_checked_len(9, canonical_scalar_span(type, bytes).size(), offset);
    }

    std::uint64_t canonical_size_iterative(
        const ChildValue& root, std::uint64_t& work, std::vector<SizeFrame>& stack,
        OperationContext::AllocationLease* stack_lease, bool already_validated,
        std::uint64_t* visited_nodes) const {
        const auto root_logical = base_type(root.type);
        if (!composite(root_logical)) {
            if (visited_nodes) {
                if (*visited_nodes == limits.max_fields) {
                    fail(Code::resource_limit, root.offset);
                }
                ++(*visited_nodes);
                if (limits.context) {
                    detail::require_status(limits.context->charge_nodes(1), root.offset);
                }
            }
            return canonical_scalar_size(root.type, root.bytes, root.offset, work, !already_validated);
        }
        if (type_definition(static_cast<unsigned>(root.type))) {
            fail(Code::unsupported_feature, root.offset);
        }

        const auto depth_cap = std::min<std::size_t>(limits.max_value_depth, 256);
        if (0 >= depth_cap) {
            fail(Code::resource_limit, root.offset);
        }
        if (limits.context) {
            detail::require_status(limits.context->check_recursion(0), root.offset);
        }
        if (visited_nodes) {
            if (*visited_nodes == limits.max_fields) {
                fail(Code::resource_limit, root.offset);
            }
            ++(*visited_nodes);
            if (limits.context) {
                detail::require_status(limits.context->charge_nodes(1), root.offset);
            }
        }
        stack.clear();
        if (stack.capacity() < 4) {
            stack.reserve(4);
            if (stack_lease && limits.context) {
                detail::require_status(
                    stack_lease->resize_to(stack.capacity() * sizeof(SizeFrame)), root.offset);
            }
        }
        BinaryReader root_cursor(root.bytes);
        const auto root_count = parse_composite_count(root_logical, root_cursor, root.offset);
        stack.push_back({1, root_logical, root.bytes, root_count, 0, root_cursor, 8});

        while (!stack.empty()) {
            auto& top = stack.back();
            if (top.next_index >= top.total_items) {
                if (!top.cursor.at_end()) {
                    fail(Code::invalid_structure, top.cursor.absolute_position());
                }
                if (!already_validated && !top.sorted_so_far &&
                    (top.container_type == ValueType::record ||
                     top.container_type == ValueType::map ||
                     top.container_type == ValueType::set)) {
                    verify_unique_keys_batched(top.container_type, top.raw_payload, top.total_items, work);
                }
                const auto total = add_checked_len(9, top.body_bytes, top.cursor.absolute_position());
                stack.pop_back();
                if (stack.empty()) {
                    return total;
                }
                auto& parent = stack.back();
                const auto prefix = parent.container_type == ValueType::record ? std::uint64_t{8} : std::uint64_t{0};
                parent.body_bytes = add_checked_len(parent.body_bytes, prefix + total, 0);
                continue;
            }

            const auto idx = top.next_index++;
            spend_work(work, 1, top.cursor.absolute_position());
            if (top.container_type == ValueType::map) {
                const auto key = next_composite_child(ValueType::map, top.cursor, idx * 2);
                const auto val = next_composite_child(ValueType::map, top.cursor, idx * 2 + 1);
                if (visited_nodes) {
                    for (int n = 0; n < 2; ++n) {
                        if (*visited_nodes == limits.max_fields) {
                            fail(Code::resource_limit, key.offset);
                        }
                        ++(*visited_nodes);
                        if (limits.context) {
                            detail::require_status(limits.context->charge_nodes(1), key.offset);
                        }
                    }
                }
                if (!map_set_key_type(key.type)) {
                    fail(Code::unsupported_feature, key.offset);
                }
                const auto key_size = canonical_scalar_size(
                    key.type, key.bytes, key.offset, work, !already_validated);
                if (!already_validated) {
                    if (!top.has_prev) {
                        top.has_prev = true;
                        top.prev_key_type = key.type;
                        top.prev_key_bytes = key.bytes;
                    } else {
                        const auto order = compare_canonical_scalar(
                            top.prev_key_type, top.prev_key_bytes, key.type, key.bytes);
                        if (order == 0) {
                            fail(Code::invalid_structure, key.offset);
                        }
                        if (order > 0) {
                            top.sorted_so_far = false;
                        }
                        top.prev_key_type = key.type;
                        top.prev_key_bytes = key.bytes;
                    }
                }
                top.body_bytes = add_checked_len(top.body_bytes, key_size, key.offset);
                const auto val_logical = base_type(val.type);
                if (!composite(val_logical)) {
                    const auto val_size = canonical_scalar_size(
                        val.type, val.bytes, val.offset, work, !already_validated);
                    top.body_bytes = add_checked_len(top.body_bytes, val_size, val.offset);
                } else {
                    if (type_definition(static_cast<unsigned>(val.type))) {
                        fail(Code::unsupported_feature, val.offset);
                    }
                    if (top.depth >= depth_cap) {
                        fail(Code::resource_limit, val.offset);
                    }
                    if (limits.context) {
                        detail::require_status(limits.context->check_recursion(top.depth), val.offset);
                    }
                    BinaryReader val_cursor(val.bytes);
                    const auto sub_count = parse_composite_count(val_logical, val_cursor, val.offset);
                    const auto next_depth = top.depth + 1;
                    stack.push_back({next_depth, val_logical, val.bytes, sub_count, 0, val_cursor, 8});
                    if (stack_lease && limits.context) {
                        detail::require_status(
                            stack_lease->resize_to(stack.capacity() * sizeof(SizeFrame)), val.offset);
                    }
                }
                continue;
            }

            const auto child = next_composite_child(top.container_type, top.cursor, idx);
            if (visited_nodes) {
                if (*visited_nodes == limits.max_fields) {
                    fail(Code::resource_limit, child.offset);
                }
                ++(*visited_nodes);
                if (limits.context) {
                    detail::require_status(limits.context->charge_nodes(1), child.offset);
                }
            }
            const auto child_logical = base_type(child.type);
            if (!already_validated && top.container_type == ValueType::record) {
                if (!top.has_prev) {
                    top.has_prev = true;
                    top.prev_id = child.key;
                } else if (child.key == top.prev_id) {
                    fail(Code::invalid_structure, child.offset);
                } else {
                    if (child.key < top.prev_id) {
                        top.sorted_so_far = false;
                    }
                    top.prev_id = child.key;
                }
            } else if (top.container_type == ValueType::set) {
                if (!map_set_key_type(child.type)) {
                    fail(Code::unsupported_feature, child.offset);
                }
                if (!already_validated) {
                    if (!top.has_prev) {
                        top.has_prev = true;
                        top.prev_key_type = child.type;
                        top.prev_key_bytes = child.bytes;
                    } else {
                        const auto order = compare_canonical_scalar(
                            top.prev_key_type, top.prev_key_bytes, child.type, child.bytes);
                        if (order == 0) {
                            fail(Code::invalid_structure, child.offset);
                        }
                        if (order > 0) {
                            top.sorted_so_far = false;
                        }
                        top.prev_key_type = child.type;
                        top.prev_key_bytes = child.bytes;
                    }
                }
            }

            if (!composite(child_logical)) {
                const auto child_size = canonical_scalar_size(
                    child.type, child.bytes, child.offset, work, !already_validated);
                const auto prefix = top.container_type == ValueType::record ? std::uint64_t{8} : std::uint64_t{0};
                top.body_bytes = add_checked_len(top.body_bytes, prefix + child_size, child.offset);
            } else {
                if (type_definition(static_cast<unsigned>(child.type))) {
                    fail(Code::unsupported_feature, child.offset);
                }
                if (top.depth >= depth_cap) {
                    fail(Code::resource_limit, child.offset);
                }
                if (limits.context) {
                    detail::require_status(limits.context->check_recursion(top.depth), child.offset);
                }
                BinaryReader child_cursor(child.bytes);
                const auto sub_count = parse_composite_count(child_logical, child_cursor, child.offset);
                const auto next_depth = top.depth + 1;
                stack.push_back({next_depth, child_logical, child.bytes, sub_count, 0, child_cursor, 8});
                if (stack_lease && limits.context) {
                    detail::require_status(
                        stack_lease->resize_to(stack.capacity() * sizeof(SizeFrame)), child.offset);
                }
            }
        }
        return 0;
    }

    void stream_canonical_borrowed(
        BorrowedFieldValue value,
        const std::function<bool(std::span<const Byte>)>& sink) const {
        checkpoint(0);
        const auto root = unwrap_borrowed(value.type, value.bytes, 0);
        check_value_size(static_cast<std::uint64_t>(root.type), root.offset, root.bytes.size());
        auto work = limits.max_canonical_work;
        std::uint64_t visited_nodes = 0;

        OperationContext::AllocationLease stack_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
            detail::require_status(status, root.offset);
            stack_lease = std::move(acquired);
        }
        std::vector<SizeFrame> size_scratch;
        const auto root_total = canonical_size_iterative(
            root, work, size_scratch, &stack_lease, false, &visited_nodes);

        struct StreamWriter {
            const std::function<bool(std::span<const Byte>)>& sink;
            const State& state;
            std::uint64_t& work;
            std::array<Byte, 4096> buffer{};
            std::size_t used = 0;
            bool stopped = false;

            bool flush() {
                if (stopped || used == 0) {
                    return !stopped;
                }
                state.spend_work(work, used, 0);
                const bool keep_going = sink(std::span<const Byte>(buffer).first(used));
                used = 0;
                if (!keep_going) {
                    stopped = true;
                    return false;
                }
                return true;
            }

            bool write(std::span<const Byte> data) {
                if (stopped || data.empty()) {
                    return !stopped;
                }
                if (data.size() <= buffer.size() - used) {
                    std::ranges::copy(data, buffer.begin() + static_cast<std::ptrdiff_t>(used));
                    used += data.size();
                    return true;
                }
                if (!flush()) {
                    return false;
                }
                while (!data.empty()) {
                    const auto chunk = data.first(std::min<std::size_t>(data.size(), 4096));
                    state.spend_work(work, chunk.size(), 0);
                    if (!sink(chunk)) {
                        stopped = true;
                        return false;
                    }
                    data = data.subspan(chunk.size());
                }
                return true;
            }

            bool write_byte(Byte b) {
                return write(std::span<const Byte>(&b, 1));
            }

            bool write_u64(std::uint64_t v) {
                std::array<Byte, 8> encoded{};
                BinaryWriter w(encoded);
                if (w.write_uint_le(8, v) != BinaryError::none) {
                    fail(Code::invalid_width, 0);
                }
                return write(encoded);
            }
        } out{sink, *this, work};

        const auto emit_scalar = [&](ValueType type, std::span<const Byte> bytes) -> bool {
            if (const auto* custom = type_definition(static_cast<unsigned>(type))) {
                if (composite(custom->base)) {
                    fail(Code::unsupported_feature, 0);
                }
                const auto base_total = canonical_scalar_size(custom->base, bytes, 0, work, false);
                const auto body_len = static_cast<std::uint64_t>(
                    8 + custom->name_space.size() + custom->stable_id.size() + 8 + base_total);
                if (!out.write_byte(Byte{0xff}) || !out.write_u64(body_len) ||
                    !out.write_u64(custom->name_space.size()) ||
                    !out.write(std::as_bytes(std::span{custom->name_space})) ||
                    !out.write(custom->stable_id) ||
                    !out.write_u64(custom->revision)) {
                    return false;
                }
                type = custom->base;
            }
            const auto logical = type;
            if (!out.write_byte(static_cast<Byte>(logical))) {
                return false;
            }
            if (logical == ValueType::floating) {
                return out.write_u64(8) && out.write_u64(canonical_float_bits(bytes, 0));
            }
            if (logical == ValueType::decimal) {
                const auto parts = canonical_decimal_parts(bytes, work);
                const auto body_size = static_cast<std::uint64_t>(
                    16 + parts.coefficient.size() + parts.exponent.size());
                return out.write_u64(body_size) &&
                       out.write_u64(parts.coefficient.size()) && out.write(parts.coefficient) &&
                       out.write_u64(parts.exponent.size()) && out.write(parts.exponent);
            }
            const auto span = canonical_scalar_span(logical, bytes);
            return out.write_u64(span.size()) && out.write(span);
        };

        const auto root_logical = base_type(root.type);
        if (!composite(root_logical)) {
            if (emit_scalar(root.type, root.bytes)) {
                static_cast<void>(out.flush());
            }
            return;
        }

        struct BatchItem {
            std::uint64_t id = 0;
            ValueType key_logical = ValueType::null;
            std::span<const Byte> key_bytes{};
            ValueType val_type = ValueType::null;
            std::span<const Byte> val_bytes{};
            std::uint64_t val_offset = 0;
        };

        struct EmitFrame {
            ValueType container_type = ValueType::null;
            std::span<const Byte> raw_payload{};
            std::uint64_t total_items = 0;
            std::uint64_t emitted = 0;
            BinaryReader cursor{std::span<const Byte>{}};
            bool use_batched_sort = false;
            bool has_prev = false;
            std::uint64_t prev_id = 0;
            ValueType prev_key_logical = ValueType::null;
            std::span<const Byte> prev_key_bytes{};
            std::vector<BatchItem> batch{};
            std::size_t batch_pos = 0;
            bool expecting_map_value = false;
            BorrowedFieldValue pending_map_value{ValueType::null, {}};
            std::uint64_t pending_map_offset = 0;
        };

        std::vector<EmitFrame> emit_stack;
        OperationContext::AllocationLease emit_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
            detail::require_status(status, root.offset);
            emit_lease = std::move(acquired);
        }
        const auto update_emit_lease = [&](std::uint64_t offset) {
            if (!limits.context) {
                return;
            }
            std::uint64_t total_bytes = emit_stack.capacity() * sizeof(EmitFrame);
            for (const auto& f : emit_stack) {
                total_bytes += f.batch.capacity() * sizeof(BatchItem);
            }
            detail::require_status(emit_lease.resize_to(total_bytes), offset);
        };

        const auto is_already_sorted = [&](ValueType container_type, std::span<const Byte> raw_payload,
                                           std::uint64_t count) -> bool {
            if (container_type != ValueType::record && container_type != ValueType::map &&
                container_type != ValueType::set) {
                return true;
            }
            if (count <= 1) {
                return true;
            }
            BinaryReader cursor(raw_payload);
            static_cast<void>(read_cursor_uint(cursor, length_width));
            std::uint64_t prev_id = 0;
            ValueType prev_kt = ValueType::null;
            std::span<const Byte> prev_kb{};
            for (std::uint64_t i = 0; i < count; ++i) {
                if (container_type == ValueType::record) {
                    const auto child = next_composite_child(ValueType::record, cursor, i);
                    if (i > 0 && child.key < prev_id) {
                        return false;
                    }
                    prev_id = child.key;
                } else if (container_type == ValueType::set) {
                    const auto child = next_composite_child(ValueType::set, cursor, i);
                    const auto kt = child.type;
                    if (i > 0 && compare_canonical_scalar(prev_kt, prev_kb, kt, child.bytes) > 0) {
                        return false;
                    }
                    prev_kt = kt;
                    prev_kb = child.bytes;
                } else {
                    const auto k = next_composite_child(ValueType::map, cursor, i * 2);
                    const auto v = next_composite_child(ValueType::map, cursor, i * 2 + 1);
                    static_cast<void>(v);
                    const auto kt = k.type;
                    if (i > 0 && compare_canonical_scalar(prev_kt, prev_kb, kt, k.bytes) > 0) {
                        return false;
                    }
                    prev_kt = kt;
                    prev_kb = k.bytes;
                }
            }
            return true;
        };

        const auto fill_batch = [&](EmitFrame& frame) {
            frame.batch.clear();
            frame.batch_pos = 0;
            const auto cap = static_cast<std::size_t>(std::min<std::uint64_t>(frame.total_items - frame.emitted, 8));
            if (frame.batch.capacity() < cap) {
                frame.batch.reserve(cap);
                update_emit_lease(0);
            }
            const auto cmp_items = [&](const BatchItem& a, const BatchItem& b) -> std::strong_ordering {
                if (frame.container_type == ValueType::record) {
                    return a.id <=> b.id;
                }
                return compare_canonical_scalar(a.key_logical, a.key_bytes, b.key_logical, b.key_bytes);
            };
            const auto after_prev = [&](const BatchItem& item) -> bool {
                if (!frame.has_prev) {
                    return true;
                }
                if (frame.container_type == ValueType::record) {
                    return item.id > frame.prev_id;
                }
                return compare_canonical_scalar(
                    item.key_logical, item.key_bytes, frame.prev_key_logical, frame.prev_key_bytes) > 0;
            };
            BinaryReader cursor(frame.raw_payload);
            static_cast<void>(read_cursor_uint(cursor, length_width));
            for (std::uint64_t i = 0; i < frame.total_items; ++i) {
                spend_work(work, 1, cursor.absolute_position());
                BatchItem item{};
                if (frame.container_type == ValueType::record) {
                    const auto child = next_composite_child(ValueType::record, cursor, i);
                    item.id = child.key;
                    item.val_type = child.type;
                    item.val_bytes = child.bytes;
                    item.val_offset = child.offset;
                } else if (frame.container_type == ValueType::set) {
                    const auto child = next_composite_child(ValueType::set, cursor, i);
                    item.key_logical = child.type;
                    item.key_bytes = child.bytes;
                } else {
                    const auto k = next_composite_child(ValueType::map, cursor, i * 2);
                    const auto v = next_composite_child(ValueType::map, cursor, i * 2 + 1);
                    item.key_logical = k.type;
                    item.key_bytes = k.bytes;
                    item.val_type = v.type;
                    item.val_bytes = v.bytes;
                    item.val_offset = v.offset;
                }
                if (!after_prev(item)) {
                    continue;
                }
                const auto it = std::lower_bound(frame.batch.begin(), frame.batch.end(), item,
                                                 [&](const BatchItem& lhs, const BatchItem& rhs) {
                                                     return cmp_items(lhs, rhs) < 0;
                                                 });
                const auto pos = static_cast<std::size_t>(it - frame.batch.begin());
                if (frame.batch.size() < cap) {
                    frame.batch.insert(it, item);
                } else if (pos < cap) {
                    frame.batch.pop_back();
                    frame.batch.insert(frame.batch.begin() + static_cast<std::ptrdiff_t>(pos), item);
                }
            }
        };

        const auto push_composite_frame = [&](ValueType logical, std::span<const Byte> raw_bytes,
                                              std::uint64_t body_len, std::uint64_t offset) -> bool {
            BinaryReader c(raw_bytes);
            const auto cnt = parse_composite_count(logical, c, offset);
            if (!out.write_byte(static_cast<Byte>(logical)) ||
                !out.write_u64(body_len) ||
                !out.write_u64(cnt)) {
                return false;
            }
            const bool sorted = is_already_sorted(logical, raw_bytes, cnt);
            EmitFrame frame{};
            frame.container_type = logical;
            frame.raw_payload = raw_bytes;
            frame.total_items = cnt;
            frame.cursor = c;
            frame.use_batched_sort = !sorted;
            emit_stack.push_back(std::move(frame));
            update_emit_lease(offset);
            if (emit_stack.back().use_batched_sort) {
                fill_batch(emit_stack.back());
            }
            return true;
        };

        emit_stack.reserve(4);
        update_emit_lease(root.offset);
        if (!push_composite_frame(root_logical, root.bytes, root_total - 9, root.offset)) {
            return;
        }

        while (!emit_stack.empty()) {
            auto& top = emit_stack.back();
            if (top.expecting_map_value) {
                top.expecting_map_value = false;
                const auto val = top.pending_map_value;
                const auto val_offset = top.pending_map_offset;
                const auto val_logical = base_type(val.type);
                if (!composite(val_logical)) {
                    if (!emit_scalar(val.type, val.bytes)) {
                        return;
                    }
                } else {
                    const auto sub_total = canonical_size_iterative(
                        {0, val.type, val_offset, val.bytes}, work, size_scratch, &stack_lease, true, nullptr);
                    if (!push_composite_frame(val_logical, val.bytes, sub_total - 9, val_offset)) {
                        return;
                    }
                }
                continue;
            }
            if (top.emitted >= top.total_items) {
                top.batch = {};
                emit_stack.pop_back();
                update_emit_lease(0);
                continue;
            }

            if (top.use_batched_sort) {
                if (top.batch_pos >= top.batch.size()) {
                    top.has_prev = true;
                    top.prev_id = top.batch.back().id;
                    top.prev_key_logical = top.batch.back().key_logical;
                    top.prev_key_bytes = top.batch.back().key_bytes;
                    fill_batch(top);
                }
                const auto item = top.batch[top.batch_pos++];
                ++top.emitted;
                if (top.container_type == ValueType::set) {
                    if (!emit_scalar(item.key_logical, item.key_bytes)) {
                        return;
                    }
                    continue;
                }
                if (top.container_type == ValueType::map) {
                    if (!emit_scalar(item.key_logical, item.key_bytes)) {
                        return;
                    }
                    top.pending_map_value = {item.val_type, item.val_bytes};
                    top.pending_map_offset = item.val_offset;
                    top.expecting_map_value = true;
                    continue;
                }
                // RECORD
                if (!out.write_u64(item.id)) {
                    return;
                }
                const auto val_logical = base_type(item.val_type);
                if (!composite(val_logical)) {
                    if (!emit_scalar(item.val_type, item.val_bytes)) {
                        return;
                    }
                } else {
                    const auto sub_total = canonical_size_iterative(
                        {0, item.val_type, item.val_offset, item.val_bytes},
                        work, size_scratch, &stack_lease, true, nullptr);
                    if (!push_composite_frame(val_logical, item.val_bytes, sub_total - 9, item.val_offset)) {
                        return;
                    }
                }
                continue;
            }

            const auto idx = top.emitted++;
            if (top.container_type == ValueType::map) {
                const auto k = next_composite_child(ValueType::map, top.cursor, idx * 2);
                const auto v = next_composite_child(ValueType::map, top.cursor, idx * 2 + 1);
                if (!emit_scalar(k.type, k.bytes)) {
                    return;
                }
                top.pending_map_value = {v.type, v.bytes};
                top.pending_map_offset = v.offset;
                top.expecting_map_value = true;
                continue;
            }

            const auto child = next_composite_child(top.container_type, top.cursor, idx);
            if (top.container_type == ValueType::record && !out.write_u64(child.key)) {
                return;
            }
            const auto child_logical = base_type(child.type);
            if (!composite(child_logical)) {
                if (!emit_scalar(child.type, child.bytes)) {
                    return;
                }
            } else {
                const auto sub_total = canonical_size_iterative(
                    child, work, size_scratch, &stack_lease, true, nullptr);
                if (!push_composite_frame(child_logical, child.bytes, sub_total - 9, child.offset)) {
                    return;
                }
            }
        }

        static_cast<void>(out.flush());
    }

    void canonical_append(std::vector<Byte>& output, std::span<const Byte> bytes,
                          std::uint64_t& work,
                          OperationContext::AllocationLease* alloc_lease) const {
        if (bytes.size() > limits.max_value_bytes - output.size() ||
            bytes.size() > output.max_size() - output.size()) {
            fail(Code::resource_limit, 0);
        }
        spend_work(work, bytes.size(), 0);
        if (limits.context) {
            detail::require_status(limits.context->charge_materialized(bytes.size()), 0);
            if (alloc_lease) {
                detail::require_status(alloc_lease->add(bytes.size()), 0);
            }
        }
        output.insert(output.end(), bytes.begin(), bytes.end());
    }

    void canonical_number(std::vector<Byte>& output, std::uint64_t value,
                          std::uint64_t& work,
                          OperationContext::AllocationLease* alloc_lease) const {
        std::array<Byte, 8> bytes{};
        BinaryWriter writer(bytes);
        if (writer.write_uint_le(8, value) != BinaryError::none) {
            fail(Code::invalid_width, 0);
        }
        canonical_append(output, bytes, work, alloc_lease);
    }

    static void negate(std::span<Byte> little_endian) {
        unsigned carry = 1;
        for (auto& byte : little_endian) {
            const auto wide = (std::to_integer<unsigned>(byte) ^ 0xffu) + carry;
            byte = static_cast<Byte>(wide & 0xffu);
            carry = wide >> 8;
        }
    }

    void canonical_decimal(std::vector<Byte>& output, std::span<const Byte> bytes,
                           std::uint64_t& work,
                           OperationContext::AllocationLease* alloc_lease) const {
        const auto parts = canonical_decimal_parts(bytes, work);
        canonical_number(output, parts.coefficient.size(), work, alloc_lease);
        canonical_append(output, parts.coefficient, work, alloc_lease);
        canonical_number(output, parts.exponent.size(), work, alloc_lease);
        canonical_append(output, parts.exponent, work, alloc_lease);
    }

    void canonical_children(std::vector<Byte>& output, ValueType type,
                            std::span<const Byte> bytes, std::uint64_t& work,
                            OperationContext::AllocationLease* alloc_lease,
                            std::size_t depth) const {
        struct Item {
            std::uint64_t ordinal;
            std::vector<Byte> key;
            std::vector<Byte> value;
        };
        std::vector<Item> items;
        std::size_t payload_size = 0;
        OperationContext::AllocationLease items_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
            detail::require_status(status, 0);
            items_lease = std::move(acquired);
        }
        visit_children(type, bytes, 0, [&](const ChildValue& child) {
            spend_work(work, 1, child.offset);
            auto encoded = canonical_node(child.type, child.bytes, work, alloc_lease, depth + 1);
            if (encoded.size() > limits.max_value_bytes - payload_size) {
                fail(Code::resource_limit, child.offset);
            }
            payload_size += encoded.size();
            if (type == ValueType::map && child.key % 2 != 0) {
                if (limits.context) {
                    detail::require_status(items_lease.add(encoded.size()), child.offset);
                }
                items.back().value = std::move(encoded);
            } else {
                if (limits.context) {
                    detail::require_status(items_lease.add(sizeof(Item) + encoded.size()), child.offset);
                }
                items.push_back(Item{child.key, std::move(encoded), {}});
            }
        });
        if (type == ValueType::record) {
            std::ranges::sort(items, {}, &Item::ordinal);
        } else if (type == ValueType::map || type == ValueType::set) {
            std::ranges::sort(items, [&](const Item& a, const Item& b) {
                spend_work(work, std::min(a.key.size(), b.key.size()), 0);
                return std::ranges::lexicographical_compare(a.key, b.key);
            });
        }
        canonical_number(output, items.size(), work, alloc_lease);
        for (const auto& item : items) {
            checkpoint(0);
            if (type == ValueType::record) {
                canonical_number(output, item.ordinal, work, alloc_lease);
            }
            canonical_append(output, item.key, work, alloc_lease);
            canonical_append(output, item.value, work, alloc_lease);
        }
    }

    std::vector<Byte> canonical_node(ValueType type, std::span<const Byte> bytes,
                                     std::uint64_t& work,
                                     OperationContext::AllocationLease* alloc_lease,
                                     std::size_t depth = 0) const {
        checkpoint(0);
        if (limits.context) {
            detail::require_status(limits.context->check_recursion(depth), 0);
        }
        if (const auto* custom = type_definition(static_cast<unsigned>(type))) {
            if (composite(custom->base)) {
                fail(Code::unsupported_feature, 0);
            }
            OperationContext::AllocationLease body_lease;
            if (limits.context) {
                auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
                detail::require_status(status, 0);
                body_lease = std::move(acquired);
            }
            std::vector<Byte> body;
            canonical_number(body, custom->name_space.size(), work, &body_lease);
            canonical_append(body, std::as_bytes(std::span{custom->name_space}), work, &body_lease);
            canonical_append(body, custom->stable_id, work, &body_lease);
            canonical_number(body, custom->revision, work, &body_lease);
            canonical_append(body, canonical_node(custom->base, bytes, work, alloc_lease, depth), work, &body_lease);
            std::vector<Byte> output;
            canonical_append(output, std::array{Byte{0xff}}, work, alloc_lease);
            canonical_number(output, body.size(), work, alloc_lease);
            canonical_append(output, body, work, alloc_lease);
            return output;
        }
        if (type == ValueType::reference) {
            fail(Code::unsupported_feature, 0);
        }
        OperationContext::AllocationLease body_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
            detail::require_status(status, 0);
            body_lease = std::move(acquired);
        }
        std::vector<Byte> body_bytes;
        if (composite(type)) {
            canonical_children(body_bytes, type, bytes, work, &body_lease, depth);
        } else if (type == ValueType::decimal) {
            canonical_decimal(body_bytes, bytes, work, &body_lease);
        } else if (type == ValueType::floating) {
            canonical_number(body_bytes, canonical_float_bits(bytes, 0), work, &body_lease);
        } else {
            canonical_append(body_bytes, scalar_identity({0, type, 0, bytes}).bytes, work, &body_lease);
        }
        std::vector<Byte> output;
        const std::array type_byte{static_cast<Byte>(type)};
        canonical_append(output, type_byte, work, alloc_lease);
        canonical_number(output, body_bytes.size(), work, alloc_lease);
        canonical_append(output, body_bytes, work, alloc_lease);
        return output;
    }

    std::vector<Byte> canonical(const FieldValue& value, std::uint64_t& work,
                                OperationContext::AllocationLease* alloc_lease) const {
        if (value.bytes.size() > limits.max_value_bytes) {
            fail(Code::resource_limit, 0);
        }
        spend_work(work, value.bytes.size(), 0);
        std::uint64_t nodes = 0;
        validate_value(value.type, value.bytes, 0, 0, nodes);
        return canonical_node(value.type, value.bytes, work, alloc_lease, 0);
    }

    std::optional<FieldValue> nested_lookup(const FieldValue& value, std::uint64_t key,
                                            bool field) const {
        const auto base = base_type(value.type);
        if (!composite(base) || base == ValueType::map || field != (base == ValueType::record)) {
            fail(Code::invalid_structure, 0);
        }
        if (value.bytes.size() > limits.max_value_bytes) {
            fail(Code::resource_limit, 0);
        }
        std::uint64_t nodes = 0;
        validate_value(value.type, value.bytes, 0, 0, nodes);
        std::optional<FieldValue> result;
        visit_children(base, value.bytes, 0, [&](const ChildValue& item) {
            if (item.key == key) {
                result = FieldValue{item.type, {item.bytes.begin(), item.bytes.end()}};
            }
        });
        return result;
    }

    void read_blocks(ValidationBudget& budget) {
        const auto block_count = read_uint(body, length_width);
        if (block_count > limits.max_fields) {
            fail(Code::resource_limit, body - length_width);
        }
        std::uint64_t first = 0;
        for (std::uint64_t i = 0; i < block_count; ++i) {
            const auto descriptor = body;
            checkpoint(descriptor);
            const auto count = read_uint(body, length_width);
            const auto width = read_uint(body, length_width);
            if (count == 0 || width == 0 || count > field_count - first) {
                fail(Code::invalid_structure, descriptor);
            }
            std::uint64_t block_bytes = 0;
            if (checked_mul<std::uint64_t>(count, width, block_bytes) != BinaryError::none ||
                block_bytes > size - body) {
                fail(Code::truncated_input, body);
            }
            budget.grow(blocks, descriptor);
            blocks.push_back(Block{first, body, width});
            first += count;
            body += block_bytes;
        }
        if (first != field_count || body != size) {
            fail(Code::invalid_structure, body);
        }
    }

    bool record_mode() const noexcept {
        return mode == 5 || (profile == Profile::schema && ((mode >= 6 && mode <= 9) || mode == 12));
    }

    bool uses_presence() const noexcept { return mode == 6 || mode == 7 || mode == 12; }
    bool uses_capacity() const noexcept { return mode == 9 || mode == 12; }

    void read_runs(ValidationBudget& budget) {
        const auto count = read_uint(body, length_width);
        if (count > limits.max_fields) {
            fail(Code::resource_limit, body - length_width);
        }
        std::uint64_t first = 0;
        for (std::uint64_t i = 0; i < count; ++i) {
            const auto descriptor = body;
            checkpoint(descriptor);
            const auto repeated = read_uint(body, length_width);
            const auto length = read_uint(body, length_width);
            if (repeated == 0 || repeated > field_count - first) {
                fail(Code::invalid_structure, descriptor);
            }
            check_range(body, length);
            budget.grow(runs, descriptor);
            runs.push_back(Block{first, body, length});
            first += repeated;
            body += length;
        }
        if (first != field_count || body != size) {
            fail(Code::invalid_structure, body);
        }
    }

    // Logical traversal only. Full validation separately checks unused
    // dictionary entries. A run owns one value until its last callback.
    void visit_compressed(ValidationBudget& budget, const ListVisitor& visitor) const {
        std::uint64_t ordinal = 0;
        std::size_t run_index = 0;
        while (ordinal < field_count) {
            try {
                auto end = ordinal + 1;
                auto offset = body;
                const auto value = [&]() -> FieldValue {
                    if (mode == 7) {
                        const auto& run = runs[run_index++];
                        end = run_index == runs.size() ? field_count : runs[run_index].first;
                        offset = run.offset;
                        return read_value(common_type, offset, run.stride, &budget);
                    }
                    if (mode == 8) {
                        offset += ordinal * bit_width / 8;
                        budget.visit(offset);
                        auto item = bit_value(ordinal, static_cast<std::size_t>(
                            std::min<std::uint64_t>(budget.bytes, limits.max_value_bytes)), &budget);
                        budget.materialize(item.bytes.size(), offset);
                        return item;
                    }
                    checkpoint(body + ordinal * id_width);
                    const auto& entry = dictionary[dictionary_index(ordinal)];
                    offset = entry.offset;
                    return read_value(common_type, offset, entry.length, &budget);
                }();
                for (;;) {
                    checkpoint(offset);
                    if (!visitor(ordinal, value)) return;
                    if (++ordinal == end) break;
                    // read_value charged the first ordinal and any nested
                    // validation. Repeats consume a node but no new payload.
                    budget.visit(offset);
                }
                detail::require_status(budget.scratch_lease.resize_to(0), offset);
            } catch (DocumentError& error) {
                if (!error.path.logical_index) error.path.logical_index = ordinal;
                throw;
            }
        }
    }

    std::optional<FieldValue> scan_runs(std::optional<std::uint64_t> index,
                                         ValidationBudget* budget = nullptr) const {
        if (index) {
            checkpoint(body);
            const auto next = std::ranges::upper_bound(runs, *index, {}, &Block::first);
            const auto& run = *std::prev(next);
            try {
                return read_value(common_type, run.offset, run.stride);
            } catch (DocumentError& error) {
                if (!error.path.logical_index) {
                    error.path.logical_index = *index;
                }
                throw;
            }
        }
        for (const auto& run : runs) {
            checkpoint(run.offset);
            try {
                static_cast<void>(read_value(common_type, run.offset, run.stride, budget));
            } catch (DocumentError& error) {
                if (!error.path.logical_index) {
                    error.path.logical_index = run.first;
                }
                throw;
            }
        }
        return std::nullopt;
    }

    Extent block_extent(std::uint64_t index) const {
        const auto next = std::ranges::upper_bound(blocks, index, {}, &Block::first);
        const auto& block = *std::prev(next);
        return {block.offset + (index - block.first) * block.stride, block.stride};
    }

    std::optional<FieldValue> scan_blocks(std::optional<std::uint64_t> index,
                                         ValidationBudget* budget = nullptr, const ListVisitor* visitor = nullptr) const {
        if (index) {
            checkpoint(body);
            const auto extent = block_extent(*index);
            try {
                return read_value(common_type, extent.offset, extent.length);
            } catch (DocumentError& error) {
                if (!error.path.logical_index) {
                    error.path.logical_index = *index;
                }
                throw;
            }
        }
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            const auto& block = blocks[i];
            const auto end = i + 1 == blocks.size() ? field_count : blocks[i + 1].first;
            auto offset = block.offset;
            for (auto ordinal = block.first; ordinal < end; ++ordinal) {
                checkpoint(offset);
                try {
                    const auto value = read_value(common_type, offset, block.stride, budget);
                    if (visitor && !(*visitor)(ordinal, value)) {
                        return std::nullopt;
                    }
                } catch (DocumentError& error) {
                    if (!error.path.logical_index) {
                        error.path.logical_index = ordinal;
                    }
                    throw;
                }
                offset += block.stride;
            }
        }
        return std::nullopt;
    }

    void read_offset_table() {
        const auto flag = read_uint(body, 1);
        if (flag > 1) {
            fail(Code::unsupported_feature, body - 1);
        }
        nullable = flag == 1;
        bitmap = body;
        if (nullable) {
            std::uint64_t length = 0;
            if (checked_ceil_div<std::uint64_t>(field_count, 8, length) != BinaryError::none) {
                fail(Code::resource_limit, body);
            }
            check_range(body, length);
            body += length;
        }
        offsets = body;
        std::uint64_t offset_count = 0;
        std::uint64_t table_bytes = 0;
        if (checked_add<std::uint64_t>(field_count, 1, offset_count) != BinaryError::none ||
            checked_mul<std::uint64_t>(offset_count, offset_width, table_bytes) != BinaryError::none ||
            table_bytes > size - offsets) {
            fail(Code::truncated_input, offsets);
        }
        body += table_bytes;
        auto cursor = offsets;
        auto previous = read_uint(cursor, offset_width);
        if (previous != 0) {
            fail(Code::invalid_structure, offsets);
        }
        for (std::uint64_t i = 0; i < field_count; ++i) {
            const auto start = cursor;
            checkpoint(start);
            const auto next = read_uint(cursor, offset_width);
            if (next < previous || next > size - body) {
                fail(Code::invalid_structure, start);
            }
            previous = next;
        }
        if (previous != size - body) {
            fail(Code::invalid_structure, cursor - offset_width);
        }
    }

    std::pair<Extent, bool> offset_extent(std::uint64_t index) const {
        auto entry = offsets + index * offset_width;
        const auto first = read_uint(entry, offset_width);
        const auto last = read_uint(entry, offset_width);
        if (nullable) {
            auto flags_offset = bitmap + index / 8;
            const auto flags = read_uint(flags_offset, 1);
            if ((flags & (std::uint64_t{1} << (index % 8))) == 0) {
                if (first != last) {
                    fail(Code::invalid_structure, body + first);
                }
                return {{body + first, 0}, true};
            }
        }
        return {{body + first, last - first}, false};
    }

    FieldValue read_offset_element(std::uint64_t index,
                                   std::size_t budget = std::numeric_limits<std::size_t>::max(),
                                   ValidationBudget* validation = nullptr) const {
        const auto [extent, is_null] = offset_extent(index);
        if (is_null) {
            if (validation) {
                validation->visit(extent.offset);
            } else if (limits.context) {
                detail::require_status(limits.context->charge_nodes(1), extent.offset);
            }
            return FieldValue{ValueType::null, {}};
        }
        if (extent.length > budget) fail(Code::resource_limit, extent.offset);
        return read_value(common_type, extent.offset, extent.length, validation);
    }

    static bool known_profile(std::uint64_t profile) noexcept {
        return detail::known_profile(profile);
    }

    std::uint64_t reference_id(ValueType type, std::span<const Byte> bytes,
                               std::uint64_t offset) const {
        if (type != ValueType::reference || !parent || parent->profile != Profile::container || bytes.size() != ref_width) {
            fail(Code::invalid_structure, offset);
        }
        BinaryReader cursor(bytes);
        std::uint64_t id = 0;
        if (cursor.read_uint_le(ref_width, id) != BinaryError::none) {
            fail(Code::invalid_structure, offset);
        }
        const auto target = parent->section_index.find(id);
        if (target == parent->section_index.end()) {
            fail(Code::invalid_structure, offset);
        }
        if (!known_profile(parent->sections[target->second].profile)) {
            fail(Code::unsupported_feature, offset);
        }
        if (references) {
            if (limits.context) detail::require_status(limits.context->charge_reference(), offset);
            references->record(section_id, id, offset);
        }
        return id;
    }

    void read_sections(ValidationBudget& budget) {
        for (std::uint64_t i = 0; i < field_count; ++i) {
            const auto start = body;
            checkpoint(start);
            const auto id = read_uint(body, id_width);
            const auto kind = read_uint(body, 1);
            const auto flag = read_uint(body, 1);
            const auto offset = read_uint(body, offset_width);
            const auto length = read_uint(body, length_width);
            const auto max_flags = profile == Profile::container && version.minor == 1 ? 3u : 1u;
            const bool encrypted = (flag & 2) != 0;
            budget.index_entry(start);
            if (length == 0 || flag > max_flags ||
                (encrypted && length <= detail::encrypted_section_overhead) ||
                !section_index.emplace(id, sections.size()).second) {
                fail(Code::invalid_structure, start);
            }
            check_range(offset, length);
            budget.grow(sections, start);
            sections.push_back(SectionInfo{id, kind, (flag & 1) != 0, encrypted, offset, length});
        }
        if (root == RootKind::mixed &&
            (sections.size() != 2 || sections[0].id != 0 || sections[1].id != 1 ||
             std::ranges::any_of(sections, [](const SectionInfo& section) {
                 return section.profile != 1 || !section.required;
             }))) {
            fail(Code::invalid_structure, body);
        }
        auto next = body;
        for (const auto& section : sections) {
            if (next != section.offset) {
                fail(Code::invalid_structure, next);
            }
            next += section.length;
        }
        if (next != size) {
            fail(Code::invalid_structure, next);
        }
    }

    std::vector<Byte> decrypt_section(const SectionInfo& item) const {
        checkpoint(item.offset);
        if (!aes_gcm_available()) {
            fail(Code::provider_unavailable, item.offset);
        }
        const auto ciphertext_size = item.length - detail::encrypted_section_overhead;
        if (ciphertext_size > limits.max_value_bytes) {
            fail(Code::resource_limit, item.offset);
        }
        AesGcmBlock block;
        if (ciphertext_size > block.ciphertext.max_size()) {
            fail(Code::resource_limit, item.offset);
        }
        auto cursor = item.offset;
        const auto key_id = read_uint(cursor, 8);
        const auto key = limits.section_key ? limits.section_key(key_id) : std::nullopt;
        if (!key) {
            fail(Code::key_unavailable, item.offset);
        }
        read(cursor, block.nonce);
        cursor += block.nonce.size();
        read(cursor, block.tag);
        cursor += block.tag.size();
        block.ciphertext.resize(static_cast<std::size_t>(ciphertext_size));
        read(cursor, block.ciphertext);
        const auto aad = detail::section_aad(item.id, static_cast<std::uint8_t>(item.profile),
                                             item.required, key_id);
        auto result = decrypt_aes256_gcm(block, *key, aad, limits.max_value_bytes);
        if (const auto* error = std::get_if<TransformError>(&result)) {
            fail(*error == TransformError::resource_limit ? Code::resource_limit : Code::integrity_failure,
                 item.offset);
        }
        return std::get<std::vector<Byte>>(std::move(result));
    }

    void check_fixed_extent() const {
        const auto remaining = size - body;
        std::uint64_t payload = 0;
        if (checked_mul<std::uint64_t>(field_count, stride, payload) != BinaryError::none ||
            payload > remaining) {
            fail(Code::truncated_input, body);
        }
        if (payload != remaining) {
            fail(Code::invalid_structure, body + payload);
        }
    }

    void read_schema(ValidationBudget& budget) {
        checkpoint(body);
        schema_identity.id = read_uint(body, id_width);
        schema_identity.revision = read_uint(body, length_width);
        schema_parsed = true;
        const auto count = read_uint(body, length_width);
        if (count == 0) {
            fail(Code::invalid_structure, body - length_width);
        }
        std::uint64_t total_cells = 0;
        if (count > limits.max_fields ||
            checked_mul<std::uint64_t>(field_count, count, total_cells) != BinaryError::none ||
            total_cells > limits.max_fields) {
            fail(Code::resource_limit, body - length_width);
        }
        variable_record = uses_presence() || mode == 8 || uses_capacity();
        std::unordered_set<std::uint64_t> ids;
        for (std::uint64_t i = 0; i < count; ++i) {
            const auto start = body;
            checkpoint(start);
            const auto id = read_uint(body, id_width);
            const auto type_offset = body;
            const auto type = read_uint(body, type_width);
            observe_descriptor(type, type_offset, id);
            const auto width = read_uint(body, length_width);
            budget.index_entry(start);
            if (!ids.insert(id).second || (width == 0 && profile == Profile::packed)) {
                fail(Code::invalid_structure, start);
            }
            const auto overhead = uses_capacity() ? 1 + length_width + offset_width : 0;
            std::uint64_t next_stride = 0;
            if (checked_add<std::uint64_t>(stride, width, next_stride) != BinaryError::none ||
                checked_add<std::uint64_t>(next_stride, overhead, next_stride) != BinaryError::none) {
                fail(Code::invalid_structure, start);
            }
            const auto flags = uses_presence() || uses_capacity() ? read_uint(body, 1) : 0;
            const auto max_flags = mode == 12 ? 15u : mode == 9 ? 1u : mode == 7 ? 7u : 3u;
            if (flags > max_flags) {
                fail(Code::unsupported_feature, body - 1);
            }
            std::optional<FieldValue> fallback;
            if (uses_presence() && (flags & 4) != 0) {
                if ((flags & 1) == 0) {
                    fail(Code::invalid_structure, body - 1);
                }
                const auto length = read_uint(body, length_width);
                check_range(body, length);
                fallback = read_value(type, body, length, &budget);
                body += length;
            }
            budget.grow(schema, start);
            schema.push_back(SchemaFieldLayout{id, type, width, flags, std::move(fallback)});
            stride = next_stride;
            variable_record |= width == 0;
            variable_fields += width == 0;
        }
        if (mode == 8 && variable_fields == 0) {
            fail(Code::invalid_structure, body);
        }
        if (!variable_record) {
            check_fixed_extent();
        }
    }

    std::optional<FieldValue> read_offset_record(std::uint64_t first, std::uint64_t end,
                                                  std::optional<std::uint64_t> id,
                                                  ValidationBudget* budget, std::span<RecordFieldExtent> extents) const {
        if (stride > end - first) {
            fail(Code::truncated_input, first);
        }
        auto table = first + stride;
        std::uint64_t offset_count = 0;
        std::uint64_t table_bytes = 0;
        if (checked_add<std::uint64_t>(variable_fields, 1, offset_count) != BinaryError::none ||
            checked_mul<std::uint64_t>(offset_count, offset_width, table_bytes) != BinaryError::none ||
            table_bytes > end - table) {
            fail(Code::truncated_input, table);
        }
        const auto data = table + table_bytes;
        auto previous = read_uint(table, offset_width);
        if (previous != 0) {
            fail(Code::invalid_structure, table - offset_width);
        }
        std::optional<FieldValue> selected;
        for (std::size_t i = 0; i < schema.size(); ++i) {
            const auto& field = schema[i];
            checkpoint(first);
            auto offset = first;
            auto length = field.width;
            try {
                if (field.width != 0) {
                    first += length;
                } else {
                    const auto next = read_uint(table, offset_width);
                    if (next < previous || next > end - data) {
                        fail(Code::invalid_structure, table - offset_width);
                    }
                    offset = data + previous;
                    length = next - previous;
                    previous = next;
                }
                if (!id || *id == field.id) {
                    selected = read_value(field.type_id, offset, length, budget);
                    if (!extents.empty()) {
                        extents[i] = {RecordStorage::payload, offset, length};
                    }
                }
            } catch (DocumentError& error) {
                error.field_id = field.id;
                error.path.field_id = field.id;
                throw;
            }
        }
        if (previous != end - data) {
            fail(Code::invalid_structure, table - offset_width);
        }
        return selected;
    }

    void check_zeroes(std::uint64_t offset, std::uint64_t remaining, ValidationBudget* budget) const {
        if (remaining > limits.max_validation_bytes) {
            fail(Code::resource_limit, offset);
        }
        if (budget) {
            budget->materialize(remaining, offset);
        } else if (limits.context) {
            detail::require_status(limits.context->charge_materialized(remaining), offset);
        }
        std::array<Byte, 256> buffer{};
        while (remaining != 0) {
            checkpoint(offset);
            const auto count = static_cast<std::size_t>(
                std::min<std::uint64_t>(remaining, buffer.size()));
            const auto bytes = std::span{buffer}.first(count);
            read(offset, bytes);
            const auto bad = std::ranges::find_if(bytes, [](Byte byte) { return byte != Byte{0}; });
            if (bad != bytes.end()) {
                fail(Code::invalid_structure, offset + static_cast<std::uint64_t>(bad - bytes.begin()));
            }
            offset += count;
            remaining -= count;
        }
    }

    std::optional<FieldValue> read_capacity_record(std::uint64_t first, std::uint64_t end,
                                                    std::optional<std::uint64_t> id, bool resolve_defaults,
                                                    std::span<const Byte> presence, std::span<const Byte> validity,
                                                    ValidationBudget* budget, std::span<RecordFieldExtent> extents) const {
        if (stride > end - first) {
            fail(Code::truncated_input, first);
        }
        const auto tail = first + stride;
        std::uint64_t overflow_bytes = 0;
        std::optional<FieldValue> selected;
        for (std::size_t i = 0; i < schema.size(); ++i) {
            const auto& field = schema[i];
            try {
                const auto start = first;
                checkpoint(start);
                const auto kind = read_uint(first, 1);
                const auto length = read_uint(first, length_width);
                const auto relative = read_uint(first, offset_width);
                const bool selected_field = !id || *id == field.id;
                if (mode == 12) {
                    const auto mask = 1u << (i % 8);
                    const bool present = (std::to_integer<unsigned>(presence[i / 8]) & mask) != 0;
                    const bool valid = (std::to_integer<unsigned>(validity[i / 8]) & mask) != 0;
                    if (!present || !valid) {
                        if ((!present && (valid || (field.flags & 1) == 0)) ||
                            (present && (field.flags & 2) == 0) || kind != 0 || length != 0 || relative != 0) {
                            fail(Code::invalid_structure, start);
                        }
                        if (budget) {
                            budget->visit(start);
                        } else if (limits.context) {
                            detail::require_status(limits.context->charge_nodes(1), start);
                        }
                        if (selected_field) {
                            check_zeroes(first, field.width, budget);
                            if (present) {
                                if (!extents.empty()) {
                                    extents[i].storage = RecordStorage::null_value;
                                }
                                selected = FieldValue{ValueType::null, {}};
                            } else if (resolve_defaults) {
                                selected = field.default_value;
                            }
                        }
                        first += field.width;
                        continue;
                    }
                }
                auto payload = first;
                if (kind == 0) {
                    if (relative != 0 || length > field.width) {
                        fail(Code::invalid_structure, start);
                    }
                    if (selected_field) {
                        check_zeroes(first + length, field.width - length, budget);
                    }
                } else {
                    if (kind != 1 || (field.flags & (mode == 12 ? 8u : 1u)) == 0 || length <= field.width ||
                        relative != overflow_bytes || length > end - tail - overflow_bytes) {
                        fail(Code::invalid_structure, start);
                    }
                    if (selected_field) {
                        check_zeroes(first, field.width, budget);
                    }
                    payload = tail + overflow_bytes;
                    overflow_bytes += length;
                }
                if (selected_field) {
                    selected = read_value(field.type_id, payload, length, budget);
                    if (!extents.empty()) {
                        extents[i] = {RecordStorage::payload, payload, length};
                    }
                }
                first += field.width;
            } catch (DocumentError& error) {
                error.field_id = field.id;
                error.path.field_id = field.id;
                throw;
            }
        }
        if (tail + overflow_bytes != end) {
            fail(Code::invalid_structure, tail + overflow_bytes);
        }
        return selected;
    }

    std::pair<std::uint64_t, std::uint64_t> frame_start(std::uint64_t index) const {
        const auto interval = limits.list_checkpoint_interval;
        if (interval == 0 || index < interval) {
            return {0, body};
        }
        const auto slot = index / interval;
        return {slot * interval, list_checkpoints[static_cast<std::size_t>(slot - 1)]};
    }

    std::optional<FieldValue> scan_records(std::optional<std::uint64_t> index,
                                           std::optional<std::uint64_t> id,
                                           bool resolve_defaults = false,
                                           ValidationBudget* budget = nullptr,
                                           std::span<RecordFieldExtent> extents = {},
                                           const RecordVisitor* visitor = nullptr) const {
        if (index && *index >= field_count) {
            return std::nullopt;
        }
        auto offset = body;
        auto ordinal = std::uint64_t{0};
        if (index && !variable_record) {
            ordinal = *index;
            offset += ordinal * stride;
        } else if (index) {
            std::tie(ordinal, offset) = frame_start(*index);
            if (limits.context) {
                detail::require_status(limits.context->charge_work(*index - ordinal), offset);
            }
        }
        const auto retained = visitor ? budget->scratch_lease.bytes() : 0;
        for (; ordinal < field_count; ++ordinal) {
            if (visitor) {
                // The previous row and its temporary bitmaps are gone.
                detail::require_status(budget->scratch_lease.resize_to(retained), offset);
                budget->visit(offset);
                std::ranges::fill(extents, RecordFieldExtent{});
            }
            checkpoint(offset);
            const auto length = variable_record ? read_uint(offset, length_width) : stride;
            check_range(offset, length);
            const auto end = offset + length;
            if (index && *index != ordinal) {
                offset = end;
                continue;
            }
            try {
                if (mode == 8) {
                    auto selected = read_offset_record(offset, end, id, budget, extents);
                    offset = end;
                    if (visitor && !(*visitor)(ordinal, extents)) {
                        return std::nullopt;
                    }
                    if (index) {
                        return selected;
                    }
                    continue;
                }
                std::optional<FieldValue> selected;
                std::vector<Byte> presence;
                std::vector<Byte> validity;
                OperationContext::AllocationLease bitmap_lease;
                if (uses_presence()) {
                    std::size_t bitmap_size = 0;
                    if (checked_ceil_div<std::size_t>(schema.size(), 8, bitmap_size) != BinaryError::none ||
                        bitmap_size > (end - offset) / 2) {
                        fail(Code::truncated_input, offset);
                    }
                    if (budget) {
                        budget->materialize(bitmap_size * 2, offset);
                        budget->allocate(bitmap_size * 2, offset);
                    } else if (limits.context) {
                        detail::require_status(limits.context->charge_materialized(bitmap_size * 2), offset);
                        auto [status, acquired] = OperationContext::AllocationLease::acquire(
                            limits.context, bitmap_size * 2);
                        detail::require_status(status, offset);
                        bitmap_lease = std::move(acquired);
                    }
                    presence.resize(bitmap_size);
                    validity.resize(bitmap_size);
                    read(offset, presence);
                    offset += bitmap_size;
                    read(offset, validity);
                    offset += bitmap_size;
                    if (mode == 12 && schema.size() % 8 != 0) {
                        const auto used = (1u << (schema.size() % 8)) - 1;
                        if ((std::to_integer<unsigned>(presence.back() | validity.back()) & ~used) != 0) {
                            fail(Code::invalid_structure, offset - 1);
                        }
                    }
                }
                if (uses_capacity()) {
                    auto value = read_capacity_record(offset, end, id, resolve_defaults, presence, validity, budget, extents);
                    offset = end;
                    if (visitor && !(*visitor)(ordinal, extents)) {
                        return std::nullopt;
                    }
                    if (index) {
                        return value;
                    }
                    continue;
                }
                for (std::size_t i = 0; i < schema.size(); ++i) {
                    const auto& field = schema[i];
                    try {
                        checkpoint(offset);
                        if (uses_presence()) {
                            const auto mask = 1u << (i % 8);
                            const bool present = (std::to_integer<unsigned>(presence[i / 8]) & mask) != 0;
                            const bool valid = (std::to_integer<unsigned>(validity[i / 8]) & mask) != 0;
                            if (!present) {
                                if (budget) {
                                    budget->visit(offset);
                                } else if (limits.context) {
                                    detail::require_status(limits.context->charge_nodes(1), offset);
                                }
                                if (valid || (field.flags & 1) == 0) {
                                    fail(Code::invalid_structure, offset);
                                }
                                if (resolve_defaults && id && *id == field.id) {
                                    selected = field.default_value;
                                }
                                continue;
                            }
                            if (!valid) {
                                if (budget) {
                                    budget->visit(offset);
                                } else if (limits.context) {
                                    detail::require_status(limits.context->charge_nodes(1), offset);
                                }
                                if ((field.flags & 2) == 0) {
                                    fail(Code::invalid_structure, offset);
                                }
                                if (!extents.empty()) {
                                    extents[i].storage = RecordStorage::null_value;
                                }
                                if (id && *id == field.id) {
                                    selected = FieldValue{ValueType::null, {}};
                                }
                                continue;
                            }
                        }
                        auto width = field.width;
                        if (width == 0) {
                            if (length_width > end - offset) {
                                fail(Code::truncated_input, offset);
                            }
                            width = read_uint(offset, length_width);
                        }
                        if (width > end - offset) {
                            fail(Code::truncated_input, offset);
                        }
                        if (!id || *id == field.id) {
                            selected = read_value(field.type_id, offset, width, budget);
                            if (!extents.empty()) {
                                extents[i] = {RecordStorage::payload, offset, width};
                            }
                        }
                        offset += width;
                    } catch (DocumentError& error) {
                        error.field_id = field.id;
                        error.path.field_id = field.id;
                        throw;
                    }
                }
                if (offset != end) {
                    fail(Code::invalid_structure, offset);
                }
                if (visitor && !(*visitor)(ordinal, extents)) {
                    return std::nullopt;
                }
                if (index) {
                    return selected;
                }
            } catch (DocumentError& error) {
                if (!error.path.logical_index) {
                    error.path.logical_index = ordinal;
                }
                throw;
            }
        }
        if (offset != size) {
            fail(Code::invalid_structure, offset);
        }
        return std::nullopt;
    }

    void read_bit_descriptor() {
        if (common_type != static_cast<unsigned>(ValueType::unsigned_integer)) {
            fail(Code::invalid_structure, body - type_width);
        }
        bit_width = read_uint(body, 1);
        if (bit_width == 0 || bit_width > 64) {
            fail(Code::invalid_width, body - 1);
        }
        std::uint64_t bits = 0;
        std::uint64_t length = 0;
        if (checked_mul<std::uint64_t>(field_count, bit_width, bits) != BinaryError::none ||
            checked_ceil_div<std::uint64_t>(bits, 8, length) != BinaryError::none) {
            fail(Code::resource_limit, body);
        }
        const auto extra = bits % 8;
        check_range(body, length);
        if (length != size - body) {
            fail(Code::invalid_structure, body + length);
        }
        if (extra != 0) {
            auto last = size - 1;
            if ((read_uint(last, 1) >> extra) != 0) {
                fail(Code::invalid_structure, size - 1);
            }
        }
    }

    FieldValue bit_value(std::uint64_t index,
                         std::size_t budget = std::numeric_limits<std::size_t>::max(),
                         ValidationBudget* validation = nullptr) const {
        const auto start = index * bit_width;
        checkpoint(body + start / 8);
        const auto shift = start % 8;
        std::uint64_t width_u64 = 0;
        static_cast<void>(checked_ceil_div<std::uint64_t>(shift + bit_width, 8, width_u64));
        const auto width = static_cast<std::size_t>(width_u64);
        std::array<Byte, 9> input{};
        read(body + start / 8, std::span{input}.first(width));
        std::uint64_t value{};
        for (std::uint64_t i = 0; i < bit_width; ++i) {
            const auto bit = shift + i;
            const auto byte = std::to_integer<std::uint64_t>(input[static_cast<std::size_t>(bit / 8)]);
            value |= ((byte >> (bit % 8)) & 1) << i;
        }
        const auto count = min_uint_width(value);
        if (count > std::min(budget, limits.max_value_bytes)) {
            fail(Code::resource_limit, body + start / 8);
        }
        OperationContext::AllocationLease transient_lease;
        if (validation) {
            validation->allocate(count, body + start / 8);
        } else if (limits.context) {
            detail::require_status(limits.context->charge_nodes(1), body + start / 8);
            detail::require_status(limits.context->charge_materialized(count), body + start / 8);
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, count);
            detail::require_status(status, body + start / 8);
            transient_lease = std::move(acquired);
        }
        FieldValue result{ValueType::unsigned_integer, std::vector<Byte>(count)};
        for (auto& byte : result.bytes) {
            byte = static_cast<Byte>(value & 0xff);
            value >>= 8;
        }
        return result;
    }

    void read_dictionary(ValidationBudget& budget) {
        const auto count = read_uint(body, length_width);
        if (count > limits.max_fields) {
            fail(Code::resource_limit, body - length_width);
        }
        for (std::uint64_t i = 0; i < count; ++i) {
            checkpoint(body);
            const auto length = read_uint(body, length_width);
            check_range(body, length);
            budget.grow(dictionary, body);
            dictionary.push_back({body, length});
            body += length;
        }
        const auto remaining = size - body;
        std::uint64_t index_bytes = 0;
        if (checked_mul<std::uint64_t>(field_count, id_width, index_bytes) != BinaryError::none ||
            index_bytes > remaining) {
            fail(Code::truncated_input, body);
        }
        if (index_bytes != remaining) {
            fail(Code::invalid_structure, body + index_bytes);
        }
    }

    std::size_t dictionary_index(std::uint64_t ordinal) const {
        const auto start = body + ordinal * id_width;
        auto offset = start;
        const auto index = read_uint(offset, id_width);
        if (index >= dictionary.size()) {
            fail(Code::invalid_structure, start);
        }
        return static_cast<std::size_t>(index);
    }

    std::optional<FieldValue> scan_dictionary(std::optional<std::uint64_t> index,
                                         ValidationBudget* budget = nullptr) const {
        if (index) {
            checkpoint(body);
            try {
                const auto entry = dictionary[dictionary_index(*index)];
                return read_value(common_type, entry.offset, entry.length);
            } catch (DocumentError& error) {
                if (!error.path.logical_index) {
                    error.path.logical_index = *index;
                }
                throw;
            }
        }
        for (std::size_t i = 0; i < dictionary.size(); ++i) {
            const auto& entry = dictionary[i];
            checkpoint(entry.offset);
            try {
                static_cast<void>(read_value(common_type, entry.offset, entry.length, budget));
            } catch (DocumentError& error) {
                if (!error.path.logical_index) {
                    error.path.logical_index = i;
                }
                throw;
            }
        }
        if (budget) {
            budget->visit(body, field_count);
        } else if (limits.context) {
            detail::require_status(limits.context->charge_nodes(field_count), body);
        }
        for (std::uint64_t i = 0; i < field_count; ++i) {
            checkpoint(body + i * id_width);
            try {
                static_cast<void>(dictionary_index(i));
            } catch (DocumentError& error) {
                if (!error.path.logical_index) {
                    error.path.logical_index = i;
                }
                throw;
            }
        }
        return std::nullopt;
    }

    void read_delta(ValidationBudget& budget) {
        delta.base_bytes = read_uint(body, offset_width);
        delta.target_bytes = read_uint(body, offset_width);
        read(body, delta.base_digest);
        body += delta.base_digest.size();
        read(body, delta.target_digest);
        body += delta.target_digest.size();

        std::uint64_t previous = 0;
        std::uint64_t removed = 0;
        std::uint64_t inserted = 0;
        for (std::uint64_t i = 0; i < field_count; ++i) {
            const auto start = body;
            checkpoint(start);
            const auto offset = read_uint(body, offset_width);
            const auto removal = read_uint(body, offset_width);
            const auto length = read_uint(body, length_width);
            if (offset < previous || offset > delta.base_bytes ||
                removal > delta.base_bytes - offset || length > delta.target_bytes - inserted) {
                fail(Code::invalid_structure, start);
            }
            if (length > limits.max_value_bytes) {
                fail(Code::resource_limit, body);
            }
            check_range(body, length);
            budget.grow(edits, start);
            edits.push_back(DeltaExtent{offset, removal, Extent{body, length}});
            previous = offset + removal;
            removed += removal;
            inserted += length;
            body += length;
        }
        if (body != size || delta.base_bytes - removed != delta.target_bytes - inserted) {
            fail(Code::invalid_structure, body);
        }
    }

    void forward_chunk(const BlobChunk& c, std::uint64_t index) const {
        const auto first = std::max(c.first, requested->start);
        const auto last = std::min(c.first + c.logical_length, requested->end);
        if (first >= last) {
            std::array<Byte, 8192> scratch{};
            const auto end = c.stored_offset + c.stored_length;
            while (forward->position() < end) {
                const auto at = forward->position();
                checkpoint(at);
                const auto n = std::min<std::uint64_t>(scratch.size(), end - at);
                read(at, std::span{scratch}.first(static_cast<std::size_t>(n)));
            }
            return;
        }
        if (limits.context) detail::require_status(limits.context->charge_work(1), c.stored_offset);
        OperationContext::AllocationLease lease;
        const auto value = read_blob_chunk(c, nullptr, index, &lease);
        if (limits.blob_verified) limits.blob_verified(index);
        checkpoint(first);
        if (limits.context) detail::require_status(limits.context->charge_output(last-first), first);
        const auto slice = std::span{value.bytes}.subspan(static_cast<std::size_t>(first-c.first),
                                                         static_cast<std::size_t>(last-first));
        if (auto error = detail::write_exact(requested->output, first, slice)) throw *error;
    }

    void read_blob_chunks(ValidationBudget& budget) {
        if (mode == 13) {
            if (field_count == 0) {
                fail(Code::invalid_structure, body);
            }
            read(body, blob_id);
            body += blob_id.size();
            blob_key_id = read_uint(body, 8);
        }
        for (std::uint64_t i = 0; i < field_count; ++i) {
            const auto start = body;
            checkpoint(start);
            // One bounded read per descriptor. Preserve the first incomplete
            // field's physical offset even when multiple fields are missing.
            const auto width = 5 + 2 * length_width;
            if (body > size || size - body < width) {
                auto field = body;
                for (auto n : {std::size_t{1}, length_width, length_width, std::size_t{4}}) {
                    check_range(field, n);
                    field += n;
                }
            }
            std::array<Byte, 21> storage{};
            auto descriptor = std::span{storage}.first(width);
            read(body, descriptor);
            BinaryReader cursor(descriptor, body);
            const auto codec = read_cursor_uint(cursor, 1);
            const auto stored = read_cursor_uint(cursor, length_width);
            const auto logical = read_cursor_uint(cursor, length_width);
            const auto checksum = read_cursor_uint(cursor, 4);
            body += width;
            if (codec >= detail::blob_codecs.size()) {
                fail(Code::unsupported_feature, start);
            }
            if (stored == 0 || logical == 0 || (codec == 0 && stored != logical) ||
                logical > std::numeric_limits<std::uint64_t>::max() - logical_size) {
                fail(Code::invalid_structure, start);
            }
            if (mode == 13) {
                check_range(body, detail::blob_auth_overhead);
                body += detail::blob_auth_overhead;
            }
            check_range(body, stored);
            const BlobChunk chunk{
                logical_size, body, stored, logical, checksum, detail::blob_codecs[static_cast<std::size_t>(codec)],
            };
            if (requested) {
                forward_chunk(chunk, i);
            } else {
                budget.grow(chunks, start);
                chunks.push_back(chunk);
            }
            body += stored;
            logical_size += logical;
        }
        if (body != size) {
            fail(Code::invalid_structure, body);
        }
    }

    FieldValue read_blob_chunk(const BlobChunk& chunk, ValidationBudget* budget = nullptr,
                               std::optional<std::uint64_t> chunk_index = std::nullopt,
                               OperationContext::AllocationLease* owner = nullptr) const {
        try {
            checkpoint(chunk.stored_offset);
            if (chunk.logical_length > limits.max_value_bytes) {
                fail(Code::resource_limit, chunk.stored_offset);
            }
            if (chunk.codec != CompressionCodec::none) {
                if (chunk.logical_length > limits.max_decompressed_chunk_bytes) {
                    fail(Code::resource_limit, chunk.stored_offset);
                }
                const auto ratio = limits.max_decompression_ratio;
                if (ratio != 0 && (chunk.logical_length - 1) / chunk.stored_length >= ratio) {
                    fail(Code::resource_limit, chunk.stored_offset);
                }
            }
            OperationContext::AllocationLease local;
            if (!owner) owner = &local;
            AesGcmBlock block;
            const auto read_auth = [&] {
                const auto descriptor = chunk.stored_offset - detail::blob_auth_overhead;
                read(descriptor, block.nonce);
                read(descriptor + block.nonce.size(), block.tag);
            };
            if (forward && mode == 13) read_auth();
            auto stored = read_value(static_cast<unsigned>(ValueType::bytes),
                                     chunk.stored_offset, chunk.stored_length, budget, owner);
            if (crc32c(stored.bytes) != chunk.checksum) {
                fail(Code::integrity_failure, chunk.stored_offset);
            }
            if (mode == 13) {
                if (!aes_gcm_available()) {
                    fail(Code::provider_unavailable, chunk.stored_offset);
                }
                const auto key = limits.blob_key ? limits.blob_key(blob_key_id) : std::nullopt;
                if (!key) {
                    fail(Code::key_unavailable, chunk.stored_offset);
                }
                OperationContext::AllocationLease decrypt_lease;
                if (budget) {
                    budget->materialize(chunk.stored_length, chunk.stored_offset);
                    budget->allocate(chunk.stored_length, chunk.stored_offset);
                } else if (limits.context) {
                    detail::require_status(limits.context->charge_materialized(chunk.stored_length),
                                           chunk.stored_offset);
                    auto [status, acquired] = OperationContext::AllocationLease::acquire(
                        limits.context, chunk.stored_length);
                    detail::require_status(status, chunk.stored_offset);
                    decrypt_lease = std::move(acquired);
                }
                if (!forward) read_auth();
                block.ciphertext = std::move(stored.bytes);
                const auto aad = detail::blob_aad(blob_id, *detail::blob_codec_id(chunk.codec), blob_key_id,
                                                  field_count, chunk.first, chunk.stored_length, chunk.logical_length);
                auto decoded = decrypt_aes256_gcm(block, *key, aad, limits.max_value_bytes);
                if (const auto* error = std::get_if<TransformError>(&decoded)) {
                    fail(*error == TransformError::resource_limit ? Code::resource_limit : Code::integrity_failure,
                         chunk.stored_offset);
                }
                std::vector<Byte>{}.swap(block.ciphertext); // release before dropping its charge
                *owner = std::move(decrypt_lease);
                stored.bytes = std::get<std::vector<Byte>>(std::move(decoded));
            }
            if (chunk.codec == CompressionCodec::none) {
                return stored;
            }
            OperationContext::AllocationLease decomp_lease;
            if (limits.context) {
                detail::require_status(
                    limits.context->charge_decompression(chunk.stored_length, chunk.logical_length),
                    chunk.stored_offset);
            }
            if (budget) {
                budget->materialize(chunk.logical_length, chunk.stored_offset);
                budget->allocate(chunk.logical_length, chunk.stored_offset);
            } else if (limits.context) {
                detail::require_status(limits.context->charge_materialized(chunk.logical_length),
                                       chunk.stored_offset);
                auto [status, acquired] = OperationContext::AllocationLease::acquire(
                    limits.context, chunk.logical_length);
                detail::require_status(status, chunk.stored_offset);
                decomp_lease = std::move(acquired);
            }
            auto decoded = decompress(chunk.codec, stored.bytes, static_cast<std::size_t>(chunk.logical_length),
                                      limits.max_value_bytes);
            if (const auto* problem = std::get_if<TransformError>(&decoded)) {
                const auto code = *problem == TransformError::provider_unavailable ? Code::provider_unavailable
                    : *problem == TransformError::resource_limit ? Code::resource_limit : Code::integrity_failure;
                fail(code, chunk.stored_offset);
            }
            std::vector<Byte>{}.swap(stored.bytes);
            *owner = std::move(decomp_lease);
            return FieldValue{ValueType::bytes, std::get<std::vector<Byte>>(std::move(decoded))};
        } catch (DocumentError& error) {
            if (chunk_index && !error.path.logical_index) {
                error.path.logical_index = *chunk_index;
            }
            throw;
        }
    }

    void check_blob_range(std::uint64_t offset, std::uint64_t length) const {
        if (offset > logical_size || length > logical_size - offset) {
            fail(Code::invalid_structure, offset);
        }
    }

    static constexpr std::size_t worker_limit = 8;

    std::size_t blob_batch(std::size_t first, std::uint64_t end) const {
        if (forward || parent || limits.blob_workers < 2) return 1;
#ifndef DDM_DISABLE_MMAP
        if (windows) return 1; // mapping leases compete for live storage
#endif
        auto bytes = limits.blob_parallel_bytes;
        auto tasks = std::min({worker_limit, limits.blob_workers, chunks.size() - first});
        if (limits.context) {
            const auto left = limits.context->remaining();
            if (limits.context->limits().max_decompression_ratio || left.nodes < tasks || left.work < tasks) return 1;
            bytes = std::min({bytes, left.live_allocated_bytes, left.allocated_bytes,
                              left.materialized_bytes, left.decompressed_bytes});
        }
        std::size_t n = 0;
        for (; n < tasks; ++n) {
            const auto& c = chunks[first+n];
            if (c.first >= end || c.stored_length > bytes) break;
            bytes -= c.stored_length;
            if (mode == 13) {
                if (c.stored_length > bytes) break;
                bytes -= c.stored_length;
            }
            if (c.codec != CompressionCodec::none) {
                if (c.logical_length > bytes) break;
                bytes -= c.logical_length;
            }
        }
        return std::max<std::size_t>(1, n);
    }

    template<class Consume>
    void visit_blob_range(std::uint64_t offset, std::uint64_t length, Consume consume,
                          bool stream = false) const {
        if (!length) return;
        const auto end = offset + length; // already checked by check_blob_range
        const auto next = std::ranges::upper_bound(chunks, offset, {}, &BlobChunk::first);
        auto index = static_cast<std::size_t>(std::prev(next) - chunks.begin());
        struct Result {
            OperationContext::AllocationLease lease;
            FieldValue value{};
        };
        auto decode = [this](std::size_t i) {
            Result result;
            if (limits.context) detail::require_status(limits.context->charge_work(1), chunks[i].stored_offset);
            result.value = read_blob_chunk(chunks[i], nullptr, i, &result.lease);
            if (limits.blob_verified) limits.blob_verified(i);
            return result;
        };
        auto emit = [&](const Result& result) {
            checkpoint(offset);
            const auto within = static_cast<std::size_t>(offset - chunks[index].first);
            auto bytes = std::span{result.value.bytes}.subspan(within);
            if (bytes.size() > end-offset) bytes = bytes.first(static_cast<std::size_t>(end-offset));
            if (stream && limits.context) {
                detail::require_status(limits.context->charge_output(bytes.size()), offset);
            }
            consume(bytes, offset);
            offset += bytes.size();
            ++index;
        };
        while (offset < end) {
            checkpoint(offset);
            const auto count = stream ? blob_batch(index, end) : 1;
            if (count == 1) {
                emit(decode(index));
                continue;
            }
            // Futures from launch::async join on destruction, including when
            // a preceding result or the sink failed. Only this thread emits.
            std::array<std::future<Result>, worker_limit> pending;
            std::size_t launched = 0;
            try {
                for (; launched < count; ++launched) {
                    pending[launched] = std::async(std::launch::async, decode, index+launched);
                }
            } catch (const std::system_error&) {
                // Drain outstanding work before retrying unscheduled chunks.
                if (!launched) emit(decode(index));
            }
            for (std::size_t i = 0; i < launched; ++i) {
                checkpoint(offset);
                emit(pending[i].get());
            }
        }
    }

    std::vector<Byte> blob_part(std::uint64_t offset, std::size_t length) const {
        check_blob_range(offset, length);
        std::vector<Byte> result;
        if (length > limits.max_value_bytes || length > result.max_size()) {
            fail(Code::resource_limit, offset);
        }
        OperationContext::AllocationLease result_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, length);
            detail::require_status(status, offset);
            result_lease = std::move(acquired);
        }
        result.reserve(length);
        visit_blob_range(offset, length, [&](auto bytes, auto) {
            result.insert(result.end(), bytes.begin(), bytes.end());
        });
        return result;
    }

    std::optional<FieldValue> scan_list(std::optional<std::uint64_t> index,
                                         ValidationBudget* budget = nullptr, const ListVisitor* visitor = nullptr) const {
        checkpoint(body);
        if (index && *index >= field_count) {
            return std::nullopt;
        }
        if (mode == 4) {
            if (index) {
                try {
                    return read_offset_element(*index);
                } catch (DocumentError& error) {
                    if (!error.path.logical_index) {
                        error.path.logical_index = *index;
                    }
                    throw;
                }
            }
            for (std::uint64_t i = 0; i < field_count; ++i) {
                checkpoint(body);
                try {
                    const auto value = read_offset_element(i, limits.max_value_bytes, budget);
                    if (visitor && !(*visitor)(i, value)) {
                        return std::nullopt;
                    }
                } catch (DocumentError& error) {
                    if (!error.path.logical_index) {
                        error.path.logical_index = i;
                    }
                    throw;
                }
            }
            return std::nullopt;
        }
        if (mode == 3) {
            return scan_blocks(index, budget, visitor);
        }
        if (mode == 7) {
            return scan_runs(index, budget);
        }
        if (mode == 8) {
            if (index) {
                try {
                    return bit_value(*index);
                } catch (DocumentError& error) {
                    if (!error.path.logical_index) {
                        error.path.logical_index = *index;
                    }
                    throw;
                }
            }
            if (budget) {
                budget->visit(body, field_count);
            } else if (limits.context) {
                detail::require_status(limits.context->charge_nodes(field_count), body);
            }
            if (limits.max_value_bytes < (bit_width + 7) / 8) {
                for (std::uint64_t i = 0; i < field_count; ++i) {
                    try {
                        const auto max_bytes = budget ? std::min<std::uint64_t>(budget->bytes, limits.max_value_bytes)
                                                      : limits.max_value_bytes;
                        const auto value = bit_value(i, static_cast<std::size_t>(max_bytes), budget);
                        if (budget) {
                            budget->materialize(value.bytes.size(), body + i * bit_width / 8);
                        }
                    } catch (DocumentError& error) {
                        if (!error.path.logical_index) {
                            error.path.logical_index = i;
                        }
                        throw;
                    }
                }
            }
            return std::nullopt;
        }
        if (mode == 9) {
            return scan_dictionary(index, budget);
        }
        if (profile == Profile::blob) {
            if (index) {
                return read_blob_chunk(chunks[static_cast<std::size_t>(*index)], nullptr, *index);
            }
            for (std::size_t i = 0; i < chunks.size(); ++i) {
                // The returned value dies after the call. Release only its
                // live scratch charge, retaining all cumulative counters and
                // any enclosing container's still-live validation storage.
                const auto before = budget ? budget->scratch_lease.bytes() : 0;
                if (visitor) {
                    if (!(*visitor)(i, read_blob_chunk(chunks[i], budget, i))) {
                        return std::nullopt;
                    }
                } else {
                    static_cast<void>(read_blob_chunk(chunks[i], budget, i));
                }
                if (budget) {
                    detail::require_status(budget->scratch_lease.resize_to(before), chunks[i].stored_offset);
                }
            }
            return std::nullopt;
        }
        if (index && mode == 2) {
            // Opening the descriptor already checked count times stride.
            try {
                return read_value(common_type, body + *index * stride, stride);
            } catch (DocumentError& error) {
                if (!error.path.logical_index) {
                    error.path.logical_index = *index;
                }
                throw;
            }
        }

        std::optional<FieldValue> selected;
        visit_sized_list(index, [&](auto ordinal, auto, auto type, auto offset, auto length) {
            auto value = read_value(type, offset, length, budget);
            if (index) {
                selected = std::move(value);
            }
            return !visitor || (*visitor)(ordinal, value);
        });
        return selected;
    }

    template<class Visit>
    void visit_sized_list(std::optional<std::uint64_t> index, Visit visit) const {
        auto offset = body;
        std::uint64_t first = 0;
        if (index && !list_checkpoints.empty()) {
            std::tie(first, offset) = frame_start(*index);
        }
        for (auto i = first; i < field_count; ++i) {
            const auto frame = offset;
            checkpoint(offset);
            try {
                const auto type = mode == 0 ? read_uint(offset, type_width) : common_type;
                const auto length = mode == 2 ? stride : read_uint(offset, length_width);
                check_range(offset, length);
                if (!index || *index == i) {
                    if (!visit(i, frame, type, offset, length) || index) {
                        return;
                    }
                }
                offset += length;
            } catch (DocumentError& error) {
                if (!error.path.logical_index) {
                    error.path.logical_index = i;
                }
                throw;
            }
        }
        if (offset != size) {
            fail(Code::invalid_structure, offset);
        }
    }

    void index_list_frames(ValidationBudget& budget) {
        const auto interval = limits.list_checkpoint_interval;
        if (interval == 0 || root != RootKind::list || (mode > 1 && !variable_record)) {
            return;
        }
        // The first frame is always at body. Only store later boundaries.
        const auto count = field_count == 0 ? 0 : (field_count - 1) / interval;
        if (count > list_checkpoints.max_size()) {
            fail(Code::resource_limit, body);
        }
        budget.allocate(count * sizeof(std::uint64_t), body);
        list_checkpoints.reserve(static_cast<std::size_t>(count));
        // Variable records have the same outer length framing as mode 1.
        // The callback needs the boundary only, never a field descriptor.
        if (variable_record && limits.context) {
            detail::require_status(limits.context->charge_work(field_count), body);
        }
        visit_sized_list(std::nullopt, [&](auto ordinal, auto frame, auto, auto, auto) {
            if (ordinal != 0 && ordinal % interval == 0) {
                list_checkpoints.push_back(frame);
            }
            return true;
        });
    }

    std::vector<FieldValue> collect_list(std::size_t budget, detail::ListScratch& scratch,
                                         const std::shared_ptr<OperationContext>& writer) const {
        checkpoint(body);
        std::vector<FieldValue> output;
        if (field_count > budget / sizeof(FieldValue) || field_count > output.max_size()) {
            fail(Code::resource_limit, body);
        }
        const auto acquire = [&](const auto& context) {
            auto [status, lease] = OperationContext::AllocationLease::acquire(
                context, field_count * sizeof(FieldValue));
            detail::require_status(status, body);
            return std::move(lease);
        };
        scratch.source_lease = acquire(limits.context);
        if (writer && writer != limits.context) scratch.writer_lease = acquire(writer);
        output.reserve(static_cast<std::size_t>(field_count));
        budget -= static_cast<std::size_t>(field_count) * sizeof(FieldValue);
        const auto append = [&](FieldValue value) {
            if (value.bytes.capacity() > budget) {
                fail(Code::resource_limit, body);
            }
            if (limits.context) {
                detail::require_status(scratch.source_lease.add(value.bytes.capacity()), body);
            }
            if (writer && writer != limits.context) {
                detail::require_status(scratch.writer_lease.add(value.bytes.capacity()), body);
            }
            budget -= value.bytes.capacity();
            output.push_back(std::move(value));
        };
        const auto bounded_value = [&](auto type, auto offset, auto length) {
            if (length > budget) {
                fail(Code::resource_limit, offset);
            }
            return read_value(type, offset, length);
        };
        if (mode <= 2) {
            visit_sized_list(std::nullopt, [&](auto, auto, auto type, auto offset, auto length) {
                append(bounded_value(type, offset, length));
                return true;
            });
        } else if (mode == 3 || mode == 7) {
            const auto& entries = mode == 3 ? blocks : runs;
            for (std::size_t index = 0; index < entries.size(); ++index) {
                const auto& entry = entries[index];
                checkpoint(entry.offset);
                const auto end = index + 1 == entries.size() ? field_count : entries[index + 1].first;
                const auto count = end - entry.first;
                if (entry.stride != 0 && count > budget / entry.stride) {
                    fail(Code::resource_limit, entry.offset);
                }
                if (mode == 3) {
                    auto offset = entry.offset;
                    for (std::uint64_t i = 0; i < count; ++i, offset += entry.stride) {
                        checkpoint(offset);
                        append(bounded_value(common_type, offset, entry.stride));
                    }
                } else {
                    const auto value = bounded_value(common_type, entry.offset, entry.stride);
                    for (std::uint64_t i = 0; i < count; ++i) {
                        checkpoint(entry.offset);
                        append(value);
                    }
                }
            }
        } else if (mode == 4 || mode == 8) {
            for (std::uint64_t i = 0; i < field_count; ++i) {
                checkpoint(body);
                append(mode == 4 ? read_offset_element(i, budget) : bit_value(i, budget));
            }
        } else if (mode == 9) {
            // Unused dictionary entries must also be valid within the scratch budget.
            for (const auto& entry : dictionary) {
                checkpoint(entry.offset);
                static_cast<void>(bounded_value(common_type, entry.offset, entry.length));
            }
            for (std::uint64_t i = 0; i < field_count; ++i) {
                checkpoint(body + i * id_width);
                const auto entry = dictionary[dictionary_index(i)];
                append(bounded_value(common_type, entry.offset, entry.length));
            }
        }
        return output;
    }

    template<class Load>
    auto scan(std::optional<std::uint64_t> target, Load load, ValidationBudget* budget = nullptr,
              std::vector<Extent>* building = nullptr) const
        -> std::optional<decltype(load(std::uint64_t{}, std::uint64_t{}, std::uint64_t{}, std::uint64_t{}))> {
        if (target && !field_extents.empty()) {
            const auto entry = field_index.find(*target);
            if (entry == field_index.end() || field_extents[entry->second].offset == 0) {
                return std::nullopt;
            }
            const auto extent = field_extents[entry->second];
            try {
                return load(*target, definitions[entry->second].type_id, extent.offset, extent.length);
            } catch (DocumentError& error) {
                error.field_id = *target;
                error.path.field_id = *target;
                throw;
            }
        }
        OperationContext::AllocationLease seen_lease;
        if (!budget && limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
            detail::require_status(status, body);
            seen_lease = std::move(acquired);
        }
        std::optional<decltype(load(std::uint64_t{}, std::uint64_t{}, std::uint64_t{}, std::uint64_t{}))> selected;
        std::unordered_set<std::uint64_t> seen;
        auto offset = body;
        for (std::uint64_t i = 0; i < field_count; ++i) {
            const auto entry = offset;
            checkpoint(entry);
            const auto id = read_uint(offset, id_width);
            try {
                const auto type = field_index.find(id);
                if (type == field_index.end()) {
                    fail(Code::invalid_structure, entry);
                }
                if (building) {
                    if ((*building)[type->second].offset != 0) {
                        fail(Code::invalid_structure, entry);
                    }
                } else {
                    if (budget) {
                        budget->index_entry(entry);
                    } else if (limits.context) {
                        detail::require_status(seen_lease.add(128), entry);
                    }
                    if (!seen.insert(id).second) {
                        fail(Code::invalid_structure, entry);
                    }
                }
                const auto length = read_uint(offset, length_width);
                check_range(offset, length);
                if (building) {
                    (*building)[type->second] = {offset, length};
                } else if (!target || *target == id) {
                    auto value = load(id, definitions[type->second].type_id, offset, length);
                    // Boolean callbacks may end a full scan after this field.
                    if constexpr (std::is_same_v<decltype(value), bool>) {
                        if (!target && !value) {
                            return false;
                        }
                    }
                    if (target) {
                        if (!forward) {
                            return value;
                        }
                        selected = std::move(value);
                    }
                } else if (forward) {
                    stream_extent({offset, length}, nullptr);
                }
                offset += length;
            } catch (DocumentError& error) {
                error.field_id = id;
                error.path.field_id = id;
                throw;
            }
        }
        if (offset != size) {
            fail(Code::invalid_structure, offset);
        }
        return selected;
    }

    // The caller keeps the cursor alive for the entire operation.
    static DocumentResult<DocumentReader> open_forward(
        detail::StreamReadCursor& cursor, std::uint64_t file_bytes, ReadLimits limits) {
        detail::context_checkpoint(limits.context);
        limits.index_fields = false;
        auto state = std::make_shared<State>(std::move(limits));
        state->forward = &cursor;
        state->size = file_bytes;
        return DocumentReader::open(std::move(state));
    }

    // Each key span refers to its mapped vector's stable allocation. Retain
    // the original bytes only for the lifetime of this collection.
    using IdentityIndex = std::map<ScalarIdentity, std::vector<Byte>>;

    void remember_identity(IdentityIndex& index, ValidationBudget& budget,
                           ValueType type, Extent extent, std::ostream* output) const {
        const auto [offset, length] = extent;
        budget.index_entry(offset);
        budget.allocate(length, offset);
        if (limits.context) {
            detail::require_status(limits.context->charge_materialized(length), offset);
            detail::require_status(limits.context->charge_work(length), offset);
        }
        if (length > std::vector<Byte>{}.max_size()) fail(Code::resource_limit, offset);
        std::vector<Byte> bytes(static_cast<std::size_t>(length));
        stream_extent(extent, output, type, bytes);
        checkpoint(offset);
        const auto identity = scalar_identity({0, type, offset, bytes});
        if (!index.emplace(identity, std::move(bytes)).second) fail(Code::invalid_structure, offset);
    }

    ValueType resolve_stream_type(std::uint64_t raw, std::uint64_t& cursor, std::uint64_t end) const {
        const auto start = cursor;
        if (raw == static_cast<unsigned>(ValueType::dynamic)) {
            if (!version.minor) fail(Code::unsupported_feature, start);
            if (type_width > end - cursor) fail(Code::truncated_input, start);
            raw = read_uint(cursor,type_width);
            if (raw == static_cast<unsigned>(ValueType::dynamic))
                fail(Code::unsupported_feature, start);
        }
        if (!admitted_type_number(raw) || !supported_type(static_cast<ValueType>(raw)))
            fail(Code::unsupported_feature, start);
        return static_cast<ValueType>(raw);
    }

    ScalarFieldInfo stream_direct(std::uint64_t raw, Extent extent, std::ostream* output) const {
        auto cursor = extent.offset;
        const auto end = cursor + extent.length;
        const auto type = resolve_stream_type(raw,cursor,end);
        const auto length = end - cursor;
        const auto scalar = detail::scalar_type(base_type(type),length,cursor);
        stream_extent({cursor,length},output,scalar);
        return {type,length};
    }

    // The parent scanner already checked the extent. Bound every child
    // header and payload to that extent, even when more file bytes follow.
    std::optional<ScalarFieldInfo> walk_field(
        std::uint64_t raw, Extent extent, std::span<const std::uint64_t> path,
        std::ostream* output, std::size_t depth, std::uint64_t& work,
        std::uint64_t& index_bytes, ValidationBudget* full = nullptr,
        IdentityIndex* identities = nullptr) const {
        auto cursor = extent.offset;
        const auto end = cursor + extent.length;
        auto next = [&](std::size_t width) {
            if (width > end - cursor) fail(Code::truncated_input, cursor);
            return read_uint(cursor, width);
        };
        checkpoint(cursor);
        if (limits.context) {
            detail::require_status(limits.context->check_recursion(depth), cursor);
            if (!full) detail::require_status(limits.context->charge_nodes(1), cursor);
        }
        if (full) full->visit(cursor);
        // The base governs framing only. Preserve the selected local ID
        // and never admit a custom identity by reducing it to its base.
        const auto declared = resolve_stream_type(raw,cursor,end);
        if (identities && custom_type_id(static_cast<unsigned>(declared)))
            fail(Code::unsupported_feature, cursor);
        const auto type = base_type(declared);
        const auto payload_size = end - cursor;
        if (output && !path.empty() && (identities || !composite(type)))
            fail(Code::invalid_structure, cursor);
        if (identities && full) {
            remember_identity(*identities, *full, detail::identity_type(type, payload_size, cursor),
                              {cursor, payload_size}, output);
            return ScalarFieldInfo{declared, payload_size};
        }
        if (output ? path.empty() : !composite(type)) {
            const auto scalar = identities ? detail::identity_type(type, payload_size, cursor)
                                           : detail::scalar_type(type, payload_size, cursor);
            if (limits.context) detail::require_status(limits.context->charge_work(payload_size), cursor);
            stream_extent({cursor, payload_size}, output, scalar);
            return ScalarFieldInfo{declared, payload_size};
        }
        if (depth >= std::min<std::size_t>(limits.max_value_depth, 256))
            fail(Code::resource_limit, cursor);
        const bool record = type == ValueType::record;
        if (!composite(type)) fail(Code::invalid_structure, cursor);
        const bool pairs = type == ValueType::map;
        auto count = type == ValueType::union_value ? 1 : next(length_width);
        if (count > limits.max_fields / (pairs ? 2 : 1)) fail(Code::resource_limit, cursor);
        if (pairs) count *= 2;
        IdentityIndex members;
        OperationContext::AllocationLease lease;
        if (record && limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
            detail::require_status(status, cursor);
            lease = std::move(acquired);
        }
        std::unordered_set<std::uint64_t> seen;
        std::optional<ScalarFieldInfo> result;
        for (std::uint64_t i = 0; i < count; ++i) {
            const auto entry = cursor;
            spend_work(work, 1, entry);
            auto key = i;
            std::uint64_t child;
            if (record) {
                key = next(id_width);
                const auto* def = find_field_def(key);
                if (!def) fail(Code::invalid_structure, entry);
                ValidationBudget::spend(index_bytes, 128, entry);
                if (limits.context) detail::require_status(lease.add(128), entry);
                if (!seen.insert(key).second) fail(Code::invalid_structure, entry);
                child = def->type_id;
            } else {
                child = next(type_width);
            }
            const auto length = next(length_width);
            if (length > end - cursor) fail(Code::truncated_input, cursor);
            if (!admitted_type_number(child)) fail(Code::unsupported_feature, cursor);
            // Only the matching branch inherits the sink. Full validation
            // still traverses all siblings without replacing the selection.
            const bool selected = output && key == path.front();
            if (full || selected) {
                const bool identity = type == ValueType::set || (pairs && i % 2 == 0);
                auto info = walk_field(child, {cursor, length}, selected ? path.subspan(1) : path,
                                       selected ? output : nullptr, depth + 1, work, index_bytes,
                                       full, identity ? &members : nullptr);
                if (selected) result = info;
            } else if (forward) {
                stream_extent({cursor, length}, nullptr);
            }
            cursor += length;
        }
        if (cursor != end) fail(Code::invalid_structure, cursor);
        return result;
    }

    std::optional<FieldValue> scan(std::optional<std::uint64_t> target) const {
        return scan(target, [&](auto, auto type, auto offset, auto length) { return read_value(type, offset, length); });
    }
};

DocumentReader::DocumentReader(std::shared_ptr<const State> state) : state_(std::move(state)) {}

std::shared_ptr<OperationContext> DocumentReader::operation_context() const noexcept {
    return state_->limits.context;
}

DocumentResult<DocumentReader> DocumentReader::open(std::shared_ptr<State> state, ValidationBudget* shared_budget) {
    auto result = detail::translate_document_result([&]() -> DocumentResult<DocumentReader> {
        state->checkpoint(0);
        if (!state->parent && state->limits.context) {
            detail::require_status(state->limits.context->charge_input(state->size), 0);
        }
        std::optional<ValidationBudget> opening_budget;
        if (!shared_budget) {
            opening_budget.emplace(ValidationBudget::opening(state->limits, &state->metadata_lease));
        }
        auto& budget = shared_budget ? *shared_budget : *opening_budget;
        if (state->size > state->limits.max_file_bytes) {
            fail(Code::resource_limit, 0);
        }
        std::array<Byte, detail::bootstrap_size> prefix{};
        state->read(0, prefix);
        const auto parsed = detail::parse_bootstrap(prefix);
        if (const auto* problem = std::get_if<DocumentError>(&parsed)) {
            fail(problem->code, problem->offset);
        }
        const auto& boot = std::get<detail::ParsedBootstrap>(parsed);
        state->version = boot.version;
        state->profile = boot.profile;
        const bool container = state->profile == Profile::container;
        state->id_width = boot.widths.id;
        state->type_width = boot.widths.type;
        state->length_width = boot.widths.length;
        state->ref_width = boot.widths.reference;
        state->offset_width = boot.widths.offset;
        state->root = boot.root;
        if (state->forward && (state->requested
                ? boot.root != RootKind::list || boot.profile != Profile::blob
                : boot.root != RootKind::fields || boot.profile != Profile::standard)) {
            fail(Code::invalid_structure, 13);
        }
        state->header_parsed = true;
        const auto header = boot.header_bytes;
        if (header > state->limits.max_header_bytes) {
            fail(Code::resource_limit, 14);
        }
        state->check_range(0, header);
        budget.materialize(header, 0);
        budget.allocate(sizeof(State) + 64, 0);
        budget.allocate(header - prefix.size(), prefix.size());
        auto& registry = state->registry_bytes;
        registry.resize(header - prefix.size());
        state->read(prefix.size(), registry);
        BinaryReader cursor(registry, prefix.size());
        const auto number = [](BinaryReader& source, std::size_t width) {
            const auto start = source.absolute_position();
            std::uint64_t value = 0;
            if (source.read_uint_le(width, value) != BinaryError::none) {
                fail(Code::truncated_input, start);
            }
            return value;
        };
        const auto next = [&](std::size_t width) { return number(cursor, width); };
        const auto declarations = [&](BinaryReader& source, std::uint64_t entries) {
            if (entries > state->limits.max_fields) {
                fail(Code::resource_limit, source.origin());
            }
            for (std::uint64_t i = 0; i < entries; ++i) {
                const auto entry = source.absolute_position();
                state->checkpoint(entry);
                const auto id = number(source, state->id_width);
                const auto type_offset = source.absolute_position();
                const auto type = number(source, state->type_width);
                if (!custom_type_id(type)) {
                    state->observe_descriptor(type, type_offset, id);
                }
                const auto name_length = number(source, state->length_width);
                const auto name_offset = source.absolute_position();
                std::size_t name_size = 0;
                std::span<const Byte> name;
                if (narrow_to_size(name_length, name_size) != BinaryError::none ||
                    source.read_bytes(name_size, name) != BinaryError::none) {
                    fail(Code::truncated_input, name_offset);
                }
                validate_utf8(name, name_offset);
                budget.index_entry(entry);
                if (!state->field_index.emplace(id, state->definitions.size()).second) {
                    fail(Code::invalid_structure, entry);
                }
                budget.grow(state->definitions, entry);
                budget.allocate(name.size() + 1, name_offset);
                state->definitions.push_back({id, type, {
                    reinterpret_cast<const char*>(name.data()), name.size(),
                }});
            }
        };
        const auto entries = next(state->length_width);
        if (entries > state->limits.max_fields) {
            fail(Code::resource_limit, prefix.size());
        }
        if (state->root != RootKind::fields && entries != 0) {
            fail(Code::invalid_structure, prefix.size());
        }
        declarations(cursor, entries);
        if (state->version.minor == 1) {
            std::unordered_set<std::uint64_t> ids;
            while (!cursor.at_end()) {
                const auto start = cursor.absolute_position();
                state->checkpoint(start);
                const auto id = next(2);
                const auto flags = next(1);
                const auto length = next(4);
                const auto payload_offset = cursor.absolute_position();
                BinaryReader payload_cursor(std::span<const Byte>{});
                if (cursor.read_subreader(length, payload_cursor) != BinaryError::none) {
                    fail(Code::truncated_input, payload_offset);
                }
                const auto payload = payload_cursor.bytes();
                budget.index_entry(start);
                if (id == 0 || !ids.insert(id).second) {
                    fail(Code::invalid_structure, start);
                }
                if (flags == 1 && id == type_registry_feature) {
                    if (state->profile != Profile::standard ||
                        (state->root != RootKind::fields && state->root != RootKind::list)) {
                        fail(Code::unsupported_feature, start);
                    }
                    state->type_catalog = parse_type_registry(payload, payload_cursor.origin(), state->limits.max_fields,
                        [&](auto entry) { budget.index_entry(entry); }, [&](const auto& definition, auto entry) {
                            if (state->type_width < 2) {
                                fail(Code::invalid_width, entry);
                            }
                            budget.grow(state->custom_types, entry);
                            state->custom_types.push_back(definition);
                        });
                } else if (flags == 1 && id == detail::list_registry_feature) {
                    if (state->root != RootKind::list ||
                        (state->profile != Profile::standard && state->profile != Profile::packed)) {
                        fail(Code::invalid_structure, start);
                    }
                    BinaryReader descriptor = payload_cursor;
                    if (number(descriptor, 1) != detail::list_registry_version) {
                        fail(Code::unsupported_feature, descriptor.origin());
                    }
                    const auto count = number(descriptor, state->length_width);
                    if (count == 0) {
                        fail(Code::invalid_structure, descriptor.origin() + 1);
                    }
                    declarations(descriptor, count);
                    if (!descriptor.at_end()) {
                        fail(Code::invalid_structure, descriptor.absolute_position());
                    }
                } else if (flags != 0) {
                    fail(Code::unsupported_feature, start);
                }
                budget.grow(state->features, start);
                budget.allocate(payload.size(), payload_offset);
                state->features.push_back(FeatureEnvelope{
                    static_cast<std::uint16_t>(id), flags == 1, {payload.begin(), payload.end()}});
            }
        }
        if (!cursor.at_end()) {
            fail(Code::invalid_structure, cursor.absolute_position());
        }
        for (const auto& field : state->definitions) {
            if (custom_type_id(field.type_id) && !state->type_definition(field.type_id)) {
                state->observe_descriptor(field.type_id, prefix.size(), field.id);
            }
        }
        state->header_size = header;
        state->body = header;
        if (state->root == RootKind::list) {
            state->mode = state->read_uint(state->body, 1);
            const bool supported = state->profile == Profile::standard
                ? state->mode <= 2 || state->mode == 4 ||
                  (state->version.minor == 1 && (state->mode == 3 || state->mode == 5))
                : state->profile == Profile::schema
                    ? state->mode == 5 || state->mode == 6 ||
                      (state->version.minor == 1 && ((state->mode >= 7 && state->mode <= 9) || state->mode == 12))
                    : state->profile == Profile::blob ? state->mode == 10 || state->mode == 13
                    : state->profile == Profile::delta ? state->mode == 11
                    : (state->mode >= 1 && state->mode <= 3) || state->mode == 5 ||
                      (state->version.minor == 1 && (state->mode >= 7 && state->mode <= 9));
            if (!supported) {
                fail(Code::unsupported_feature, header);
            }
        }
        state->field_count = state->read_uint(state->body, state->length_width);
        if (state->field_count > state->limits.max_fields) {
            fail(Code::resource_limit, header);
        }
        if (container || state->root == RootKind::mixed) {
            if (state->root == RootKind::mixed && state->field_count != 2) {
                fail(Code::invalid_structure, header);
            }
            state->read_sections(budget);
            return DocumentReader(std::move(state));
        }
        if (state->mode != 0 && state->mode < 10 && !state->record_mode()) {
            const auto type_offset = state->body;
            state->common_type = state->read_uint(state->body, state->type_width);
            state->observe_descriptor(state->common_type, type_offset);
        }
        if (state->limits.index_fields && state->root == RootKind::fields) {
            const auto slots = state->definitions.size();
            if (slots > state->field_extents.max_size()) {
                fail(Code::resource_limit, state->body);
            }
            budget.allocate(slots * sizeof(State::Extent), state->body);
            state->field_extents.resize(slots);
            static_cast<void>(state->scan(std::nullopt, [](auto, auto, auto, auto) { return true; },
                                          &budget, &state->field_extents));
        }
        if (state->mode == 2) {
            const auto stride_offset = state->body;
            state->stride = state->read_uint(state->body, state->length_width);
            if (state->stride == 0) {
                fail(Code::invalid_structure, stride_offset);
            }
            state->check_fixed_extent();
        }
        if (state->mode == 3) {
            state->read_blocks(budget);
        }
        if (state->mode == 4) {
            state->read_offset_table();
        }
        if (state->profile == Profile::packed && state->mode == 7) {
            state->read_runs(budget);
        }
        if (state->profile == Profile::packed && state->mode == 8) {
            state->read_bit_descriptor();
        }
        if (state->profile == Profile::packed && state->mode == 9) {
            state->read_dictionary(budget);
        }
        if (state->profile == Profile::blob) {
            state->read_blob_chunks(budget);
        }
        if (state->mode == 11) {
            state->read_delta(budget);
        }
        if (state->record_mode()) {
            state->read_schema(budget);
        }
        state->index_list_frames(budget);
        return DocumentReader(std::move(state));
    });
    if (auto* error = std::get_if<DocumentError>(&result); error && state) {
        state->annotate_error(*error);
    }
    return result;
}

DocumentResult<DocumentReader> DocumentReader::open_memory(std::span<const Byte> bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<DocumentReader> {
        auto state = std::make_shared<State>(std::move(limits));
        state->memory = bytes;
        state->size = bytes.size();
        return open(std::move(state));
    });
}

DocumentResult<DocumentReader>
DocumentReader::open_shared_memory(std::shared_ptr<const std::vector<Byte>> bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<DocumentReader> {
        detail::context_checkpoint(limits.context);
        if (!bytes) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        const std::span<const Byte> data{*bytes};
        return open_retained(ByteView(std::move(bytes), data), std::move(limits));
    });
}

DocumentResult<DocumentReader> DocumentReader::open_source(const MemorySource& source, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<DocumentReader> {
        detail::context_checkpoint(limits.context);
        return open_retained(source.view_, std::move(limits));
    });
}

DocumentResult<DocumentReader> DocumentReader::open_retained(ByteView view, ReadLimits limits) {
    auto [status, lease] = OperationContext::RetainedLease::acquire(limits.context, view.size());
    detail::require_status(status);
    auto state = std::make_shared<State>(std::move(limits));
    state->memory = view.bytes();
    state->size = view.size();
    state->shared_memory = std::move(view.owner_);
    state->retained_backing_lease = std::move(lease);
    return open(std::move(state));
}

DocumentResult<DocumentReader> DocumentReader::open_file(const std::filesystem::path& path, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<DocumentReader> {
        detail::context_checkpoint(limits.context);
        auto state = std::make_shared<State>(std::move(limits));
        state->file.open(path, std::ios::binary | std::ios::ate);
        const auto end = state->file.tellg();
        if (end < 0) {
            return DocumentError{Code::io_error, 0, std::nullopt};
        }
        state->size = static_cast<std::uint64_t>(end);
        return open(std::move(state));
    });
}

DocumentResult<DocumentReader>
DocumentReader::open_mapped(const std::filesystem::path& path, ReadLimits limits) {
#ifdef DDM_DISABLE_MMAP
    return open_file(path, std::move(limits));
#else
    return detail::translate_document_result([&]() -> DocumentResult<DocumentReader> {
        detail::context_checkpoint(limits.context);
        auto state = std::make_shared<State>(limits);
        state->windows = std::make_shared<detail::WindowSource>();
        if (!state->windows->open(path, limits.mapping_window_bytes)) {
            return open_file(path, std::move(limits));
        }
        state->size = state->windows->size();
        return open(std::move(state));
    });
#endif
}

bool DocumentReader::is_mapped() const noexcept {
    for (auto* state = state_.get(); state != nullptr; state = state->parent.get()) {
        if (!state->authenticated_bytes.empty()) {
            return false;
        }
#ifndef DDM_DISABLE_MMAP
        if (state->windows) return state->windows->mapped();
#endif
    }
    return false;
}

std::span<const SectionInfo> DocumentReader::sections() const noexcept {
    return state_->sections;
}

DocumentResult<bool> DocumentReader::stream_section_bytes(std::uint64_t id, std::ostream& output) const {
    const auto state = state_;
    auto result = detail::translate_document_result([&]() -> DocumentResult<bool> {
        state->checkpoint();
        if (state->root != RootKind::sections && state->root != RootKind::mixed) {
            fail(Code::invalid_structure, 13);
        }
        const auto found = state->section_index.find(id);
        if (found == state->section_index.end()) {
            return false;
        }
        const auto& entry = state->sections[found->second];
        state->stream_extent({entry.offset, entry.length}, &output);
        return true;
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state->annotate_error(*error);
    }
    return result;
}

DocumentResult<std::optional<ByteView>> DocumentReader::section_bytes(std::uint64_t id) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<ByteView>> {
        state_->checkpoint(0);
        if (state_->root != RootKind::sections && state_->root != RootKind::mixed) {
            return DocumentError{Code::invalid_structure, 13, std::nullopt};
        }
        const auto found = state_->section_index.find(id);
        if (found == state_->section_index.end()) {
            return std::optional<ByteView>{};
        }
        const auto& entry = state_->sections[found->second];
        if (entry.length > state_->limits.max_value_bytes) {
            return DocumentError{Code::resource_limit, entry.offset, std::nullopt};
        }
        auto bytes = byte_view(entry.offset, static_cast<std::size_t>(entry.length));
        if (const auto* error = std::get_if<DocumentError>(&bytes)) {
            return *error;
        }
        return std::optional{std::get<ByteView>(std::move(bytes))};
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

std::span<const FieldRegistryEntry> DocumentReader::field_registry() const noexcept {
    return state_->definitions;
}

const FieldRegistryEntry* DocumentReader::field_definition(std::uint64_t id) const noexcept {
    const auto entry = state_->field_index.find(id);
    return entry == state_->field_index.end() ? nullptr : &state_->definitions[entry->second];
}

std::uint64_t DocumentReader::FieldBinding::id() const noexcept {
    return entry_ ? entry_->id : column_->id;
}

ValueType DocumentReader::FieldBinding::declared_type() const noexcept {
    return static_cast<ValueType>(entry_ ? entry_->type_id : column_->type_id);
}

std::optional<ValueType> DocumentReader::FieldBinding::storage_type() const noexcept {
    if (declared_type() == ValueType::dynamic) return std::nullopt;
    return scope_->base_type(declared_type());
}

std::optional<SchemaInfo> DocumentReader::FieldBinding::schema_info() const noexcept {
    return column_ ? std::optional{scope_->schema_identity} : std::nullopt;
}

std::optional<TypeRegistryIdentity> DocumentReader::FieldBinding::type_registry() const noexcept {
    return scope_->type_catalog;
}

const TypeDefinition* DocumentReader::FieldBinding::custom_type() const noexcept {
    return scope_->type_definition(static_cast<unsigned>(declared_type()));
}

bool DocumentReader::FieldBinding::same_declaration(const FieldBinding& other) const noexcept {
    if (hops_ != other.hops_ || id() != other.id()) return false;
    // Reopening a child may create a new State. Compare its route back to
    // the starting reader, which both bindings keep alive through parent.
    auto* left = scope_.get();
    auto* right = other.scope_.get();
    for (std::size_t i = 0; i < hops_; ++i) {
        if (left->section_id != right->section_id) return false;
        left = left->parent.get();
        right = right->parent.get();
    }
    return left == right;
}

DocumentResult<std::optional<DocumentReader::FieldBinding>> DocumentReader::bind_field(
    const NestedPathSegment& selector, std::span<const std::uint64_t> sections) const {
    using Result = DocumentResult<std::optional<FieldBinding>>;
    auto reader = *this;
    std::size_t opened = 0;
    auto result = detail::translate_document_result([&]() -> Result {
        state_->checkpoint();
        if (selector.kind != PathSegmentKind::field_id && selector.kind != PathSegmentKind::field_name)
            fail(Code::invalid_structure, 0);
        auto budget = ValidationBudget::opening(state_->limits);
        auto work = state_->limits.max_canonical_work;
        for (const auto id : sections) {
            const auto& scope = *reader.state_;
            scope.spend_work(work, 1, 0);
            if (scope.root != RootKind::sections && scope.root != RootKind::mixed)
                fail(Code::invalid_structure, 13);
            const auto found = scope.section_index.find(id);
            if (found == scope.section_index.end()) return std::optional<FieldBinding>{};
            const auto& item = scope.sections[found->second];
            if (!State::known_profile(item.profile)) {
                DocumentError error{Code::unsupported_feature, item.offset, std::nullopt};
                error.path.section_chain = {id};
                return error;
            }
            auto next = reader.open_section(id, &budget);
            if (auto* error = std::get_if<DocumentError>(&next)) return std::move(*error);
            reader = std::move(std::get<std::optional<DocumentReader>>(next).value());
            ++opened;
        }

        const auto& scope = *reader.state_;
        scope.spend_work(work, 1, 0);
        if (scope.descriptor_error) return *scope.descriptor_error;
        if (scope.record_mode()) {
            if (selector.kind != PathSegmentKind::field_id) fail(Code::unsupported_feature, 0);
            for (const auto& column : scope.schema) {
                scope.spend_work(work, 1, 0);
                if (column.id == selector.id_or_index)
                    return FieldBinding(reader.state_, opened, nullptr, &column);
            }
        } else {
            if (scope.profile != Profile::standard && scope.profile != Profile::packed)
                fail(Code::unsupported_feature, 6);
            if (scope.root != RootKind::fields && scope.root != RootKind::list)
                fail(Code::invalid_structure, 13);
            if (const auto* field = scope.path_field(selector, work))
                return FieldBinding(reader.state_, opened, field, nullptr);
        }
        return std::optional<FieldBinding>{};
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        reader.state_->annotate_error(*error);
        if (opened) {
            return detail::translate_document_result([&]() -> Result {
                error->path.section_chain.insert(error->path.section_chain.begin(),
                                                 sections.first(opened).begin(), sections.first(opened).end());
                for (auto* child = reader.state_.get(); child != state_.get(); child = child->parent.get())
                    error->offset = child->parent_offset + (child->authenticated_bytes.empty() ? error->offset : 0);
                return std::move(*error);
            });
        }
    }
    return result;
}

std::vector<std::uint64_t> DocumentReader::field_ids(std::string_view name) const {
    std::vector<std::uint64_t> ids;
    for (const auto& entry : field_registry()) {
        if (entry.name == name) {
            ids.push_back(entry.id);
        }
    }
    return ids;
}

std::optional<DocumentError> DocumentReader::visit_sections(const SectionVisitor& visitor) const {
    const auto owner = *this;
    const auto& state = owner.state_;
    auto error = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        state->checkpoint();
        if (!visitor) {
            fail(Code::invalid_structure, 0);
        }
        if (state->root != RootKind::sections && state->root != RootKind::mixed) {
            fail(Code::unsupported_feature, 13);
        }
        const auto& limits = state->limits;
        auto budget = ValidationBudget::create(limits.max_validation_bytes, limits.max_validation_nodes,
                                               limits.max_reader_allocation_bytes, limits.context);
        for (const auto& item : state->sections) {
            budget.visit(item.offset);
            auto result = owner.open_section(item.id, &budget);
            if (auto* problem = std::get_if<DocumentError>(&result)) {
                return *problem;
            }
            const auto& child = std::get<std::optional<DocumentReader>>(result);
            if (!visitor(item, child ? &*child : nullptr)) {
                break;
            }
        }
        return std::nullopt;
    });
    if (error) {
        state->annotate_error(*error);
    }
    return error;
}

DocumentResult<std::optional<DocumentReader>> DocumentReader::section(std::uint64_t id) const {
    return open_section(id, nullptr);
}

DocumentResult<std::optional<DocumentReader>>
DocumentReader::open_section(std::uint64_t id, ValidationBudget* budget, ReferenceCollector* collector) const {
    using Result = DocumentResult<std::optional<DocumentReader>>;
    return detail::translate_document_result([&]() -> Result {
        state_->checkpoint(0);
        if (state_->root != RootKind::sections && state_->root != RootKind::mixed) {
            DocumentError err{Code::invalid_structure, 13, std::nullopt};
            state_->annotate_error(err);
            return err;
        }
        const auto found = state_->section_index.find(id);
        if (found == state_->section_index.end()) {
            return std::optional<DocumentReader>{};
        }
        const auto* item = &state_->sections[found->second];
        state_->checkpoint(item->offset);
        if (!State::known_profile(item->profile)) {
            if (item->required) {
                DocumentError err{Code::unsupported_feature, item->offset, std::nullopt};
                err.path.section_chain = {item->id};
                state_->annotate_error(err);
                return err;
            }
            return std::optional<DocumentReader>{};
        }
        if (state_->depth >= state_->limits.max_container_depth) {
            DocumentError err{Code::resource_limit, item->offset, std::nullopt};
            err.path.section_chain = {item->id};
            state_->annotate_error(err);
            return err;
        }
        if (state_->limits.context) {
            if (const auto status = state_->limits.context->check_recursion(state_->depth + 1);
                status != OperationStatus::ok) {
                DocumentError err{detail::from_operation_status(status), item->offset, std::nullopt};
                err.path.section_chain = {item->id};
                state_->annotate_error(err);
                return err;
            }
        }
        auto child = std::make_shared<State>(state_->limits);
        child->parent = state_;
        child->references = collector;
        child->section_id = id;
        child->parent_offset = item->offset;
        child->depth = state_->depth + 1;
        child->size = item->length;
        // Child metadata can outlive a callback. Keep its live charge on
        // the child while sharing the traversal's cumulative counters.
        auto operation = budget
            ? ValidationBudget::create(budget->bytes, budget->nodes, budget->allocations,
                                       budget->context, &child->metadata_lease)
            : ValidationBudget::opening(state_->limits, &child->metadata_lease);
        if (item->encrypted) {
            const auto decrypted = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
                const auto ciphertext = item->length - detail::encrypted_section_overhead;
                for (int buffer = 0; buffer < 2; ++buffer) {
                    operation.materialize(ciphertext, item->offset);
                    operation.allocate(ciphertext, item->offset);
                }
                child->authenticated_bytes = state_->decrypt_section(*item);
                if (state_->limits.context) {
                    auto [status, acquired] = OperationContext::RetainedLease::acquire(
                        state_->limits.context, child->authenticated_bytes.size());
                    detail::require_status(status, item->offset);
                    child->retained_backing_lease = std::move(acquired);
                }
                child->memory = child->authenticated_bytes;
                child->size = child->authenticated_bytes.size();
                return std::nullopt;
            }, item->offset);
            if (decrypted) {
                DocumentError safe{decrypted->code, item->offset, std::nullopt};
                safe.path.section_chain = {item->id};
                state_->annotate_error(safe);
                return safe;
            }
        }
        const auto available = operation.allocations;
        auto opened = open(child, &operation);
        child->metadata_bytes = available - operation.allocations;
        if (budget) {
            budget->bytes = operation.bytes;
            budget->nodes = operation.nodes;
            budget->allocations = operation.allocations;
        }
        if (auto* error = std::get_if<DocumentError>(&opened)) {
            error->offset = item->encrypted ? item->offset : item->offset + error->offset;
            error->path.section_chain.insert(error->path.section_chain.begin(), item->id);
            state_->annotate_error(*error);
            return *error;
        }
        auto& reader = std::get<DocumentReader>(opened);
        if (static_cast<std::uint64_t>(reader.profile()) != item->profile) {
            DocumentError err{Code::invalid_structure, item->offset + (item->encrypted ? 0u : 6u), std::nullopt};
            err.path.section_chain = {item->id};
            state_->annotate_error(err);
            return err;
        }
        if (state_->root == RootKind::mixed &&
            reader.root_kind() != (id == 0 ? RootKind::fields : RootKind::list)) {
            DocumentError err{Code::invalid_structure, item->offset + 13, std::nullopt};
            err.path.section_chain = {item->id};
            state_->annotate_error(err);
            return err;
        }
        return std::optional<DocumentReader>{std::move(reader)};
    });
}

bool DocumentReader::cacheable_section(std::uint64_t id) const {
    const auto found = state_->section_index.find(id);
    return found != state_->section_index.end() && !state_->sections[found->second].encrypted;
}

std::size_t DocumentReader::metadata_charge() const {
    return static_cast<std::size_t>(std::min<std::uint64_t>(
        state_->metadata_bytes, std::numeric_limits<std::size_t>::max() - sizeof(State))) + sizeof(State);
}

DocumentResult<std::uint64_t> DocumentReader::reference_target(
    const DocumentReader& container, const FieldValue& value) const {
    return detail::translate_document_result([&]() -> DocumentResult<std::uint64_t> {
        if (state_->parent != container.state_) {
            fail(Code::conflict, 0);
        }
        auto id = state_->reference_id(value.type, value.bytes, 0);
        if (state_->limits.context) {
            detail::require_status(state_->limits.context->charge_reference());
        }
        return id;
    });
}

DocumentResult<DocumentReader> DocumentReader::resolve_reference(const FieldValue& value) const {
    bool from_target = false;
    auto result = detail::translate_document_result([&]() -> DocumentResult<DocumentReader> {
        state_->checkpoint(0);
        const auto id = state_->reference_id(value.type, value.bytes, 0);
        if (state_->limits.context) {
            detail::require_status(state_->limits.context->charge_reference(1), 0);
        }
        auto opened = DocumentReader(state_->parent).section(id);
        if (auto* error = std::get_if<DocumentError>(&opened)) {
            from_target = true;
            return *error;
        }
        auto& target = std::get<std::optional<DocumentReader>>(opened);
        if (!target) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        return std::move(*target);
    });
    if (auto* error = std::get_if<DocumentError>(&result); error && !from_target) {
        state_->annotate_error(*error);
    }
    return result;
}

FormatVersion DocumentReader::version() const noexcept {
    return state_->version;
}

std::span<const FeatureEnvelope> DocumentReader::features() const noexcept {
    return state_->features;
}

DocumentInfo DocumentReader::info() const noexcept {
    return {state_->profile, state_->root, state_->size, state_->header_size, state_->field_count,
            state_->id_width, state_->type_width, state_->length_width, state_->ref_width,
            state_->offset_width};
}

Profile DocumentReader::profile() const noexcept {
    return state_->profile;
}

RootKind DocumentReader::root_kind() const noexcept {
    return state_->root;
}

DocumentResult<std::optional<FieldValue>> DocumentReader::at(std::uint64_t index) const {
    if (state_->root == RootKind::mixed) {
        auto child = section(1);
        if (auto* error = std::get_if<DocumentError>(&child)) {
            return *error;
        }
        auto result = std::get<std::optional<DocumentReader>>(child).value().at(index);
        if (auto* error = std::get_if<DocumentError>(&result)) {
            error->offset += state_->sections[1].offset;
            error->path.section_chain.insert(error->path.section_chain.begin(), 1);
            state_->annotate_error(*error, index);
        }
        return result;
    }
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<FieldValue>> {
        state_->checkpoint(0);
        if (state_->root != RootKind::list || state_->record_mode() || state_->profile == Profile::delta) {
            fail(Code::invalid_structure, 13);
        }
        return state_->scan_list(index);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error, index);
    }
    return result;
}

DocumentResult<std::optional<FieldValue>> DocumentReader::field(std::uint64_t id) const {
    if (state_->root == RootKind::mixed) {
        auto child = section(0);
        if (auto* error = std::get_if<DocumentError>(&child)) {
            return *error;
        }
        auto result = std::get<std::optional<DocumentReader>>(child).value().field(id);
        if (auto* error = std::get_if<DocumentError>(&result)) {
            error->offset += state_->sections[0].offset;
            error->path.section_chain.insert(error->path.section_chain.begin(), 0);
            state_->annotate_error(*error);
        }
        return result;
    }
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<FieldValue>> {
        state_->checkpoint(0);
        if (state_->root != RootKind::fields) {
            fail(Code::invalid_structure, 13);
        }
        return state_->scan(id);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

using ScalarResult = DocumentResult<std::optional<ScalarFieldInfo>>;

ScalarResult DocumentReader::stream_list_scalar_path(
    std::uint64_t index, std::span<const std::uint64_t> path, std::ostream& output) const {
    const auto state = state_;
    const auto& s = *state;
    auto result = detail::translate_document_result([&]() -> ScalarResult {
        s.checkpoint();
        if (s.root != RootKind::list || s.profile != Profile::standard || s.mode > 4)
            fail(Code::unsupported_feature, 13);
        if (s.descriptor_error) return *s.descriptor_error;
        if (index >= s.field_count) return std::optional<ScalarFieldInfo>{};
        const auto& limits = s.limits;
        if (path.size() > std::min<std::size_t>(limits.max_value_depth, 256))
            fail(Code::resource_limit, s.body);

        auto raw = s.common_type;
        State::Extent extent{};
        if (s.mode <= 1) {
            s.visit_sized_list(index, [&](auto, auto, auto type, auto offset, auto length) {
                raw = type;
                extent = {offset, length};
                return false;
            });
        } else if (s.mode == 2) {
            extent = {s.body + index * s.stride, s.stride};
        } else if (s.mode == 3) {
            extent = s.block_extent(index);
        } else {
            const auto [range, is_null] = s.offset_extent(index);
            extent = range;
            if (is_null) raw = static_cast<unsigned>(ValueType::null);
        }
        if (raw == static_cast<unsigned>(ValueType::dynamic))
            fail(Code::unsupported_feature, extent.offset);
        auto budget = ValidationBudget::create(limits.max_validation_bytes, limits.max_validation_nodes,
                                                limits.max_reader_allocation_bytes, limits.context);
        ValidationBudget::spend(budget.bytes, extent.length, extent.offset);
        auto work = limits.max_canonical_work;
        return s.walk_field(raw, extent, path, &output, 0, work, budget.allocations, &budget);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) s.annotate_error(*error, index);
    return result;
}

ScalarResult DocumentReader::stream_scalar_path(
    std::uint64_t id, std::span<const std::uint64_t> path, std::ostream& output) const {
    const auto& s = *state_;
    auto result = detail::translate_document_result([&]() -> ScalarResult {
        s.checkpoint();
        if (s.root != RootKind::fields || s.profile != Profile::standard)
            fail(Code::invalid_structure, 13);
        if (path.size() > std::min<std::size_t>(s.limits.max_value_depth, 256))
            fail(Code::resource_limit, s.body);
        auto work = s.limits.max_canonical_work;
        auto index_bytes = s.limits.max_reader_allocation_bytes;
        std::optional<ScalarFieldInfo> selected;
        static_cast<void>(s.scan(id, [&](auto, auto raw, auto offset, auto length) {
            selected = s.walk_field(raw, {offset, length}, path, &output, 0, work, index_bytes);
            return true;
        }));
        return selected;
    });
    if (auto* error = std::get_if<DocumentError>(&result)) s.annotate_error(*error);
    return result;
}

ScalarResult DocumentReader::read_streamed_scalar_path(
    std::istream& input, std::uint64_t file_bytes, std::uint64_t id,
    std::span<const std::uint64_t> path, std::ostream& output, ReadLimits limits) {
    return read_forward_field(input, file_bytes, id, output, std::move(limits), false, path);
}

ScalarResult DocumentReader::read_forward_field(
    std::istream& input, std::uint64_t file_bytes, std::uint64_t id, std::ostream& output,
    ReadLimits limits, bool bytes_only, std::optional<std::span<const std::uint64_t>> path) {
    return detail::translate_document_result([&]() -> ScalarResult {
        detail::StreamReadCursor cursor(input);
        auto opened = State::open_forward(cursor, file_bytes, std::move(limits));
        if (auto* error = std::get_if<DocumentError>(&opened)) {
            return std::move(*error);
        }
        const auto& reader = std::get<DocumentReader>(opened);
        if (path) return reader.stream_scalar_path(id, *path, output);
        return reader.stream_field_impl(id, output, bytes_only);
    });
}

ScalarResult DocumentReader::stream_field_impl(std::uint64_t id, std::ostream& output, bool bytes_only) const {
    const auto state = state_;
    auto result = detail::translate_document_result([&]() -> ScalarResult {
        state->checkpoint();
        if (state->root != RootKind::fields || state->profile != Profile::standard)
            fail(Code::invalid_structure, 13);
        return state->scan(id, [&](auto, auto raw, auto offset, auto length) {
            if (bytes_only && raw != static_cast<std::uint64_t>(ValueType::bytes))
                fail(Code::unsupported_feature, offset);
            if (!bytes_only && state->limits.context)
                detail::require_status(state->limits.context->charge_work(length), offset);
            return state->stream_direct(raw,{offset,length},&output);
        });
    });
    if (auto* error = std::get_if<DocumentError>(&result)) state->annotate_error(*error);
    return result;
}

ScalarResult DocumentReader::read_streamed_scalar_field(
    std::istream& input, std::uint64_t file_bytes, std::uint64_t id, std::ostream& output, ReadLimits limits) {
    return read_forward_field(input, file_bytes, id, output, std::move(limits), false);
}

ScalarResult DocumentReader::stream_scalar_field(std::uint64_t id, std::ostream& output) const {
    return stream_field_impl(id, output, false);
}

static DocumentResult<bool> bytes_present(ScalarResult result) {
    if (auto* error = std::get_if<DocumentError>(&result)) return std::move(*error);
    return std::get<std::optional<ScalarFieldInfo>>(result).has_value();
}

DocumentResult<bool> DocumentReader::read_streamed_bytes_field(
    std::istream& input, std::uint64_t file_bytes, std::uint64_t id, std::ostream& output, ReadLimits limits) {
    return bytes_present(read_forward_field(input, file_bytes, id, output, std::move(limits), true));
}

DocumentResult<bool> DocumentReader::stream_bytes_field(std::uint64_t id, std::ostream& output) const {
    return bytes_present(stream_field_impl(id, output, true));
}

std::optional<DocumentError> DocumentReader::validate_streamed_fields(
    std::istream& input, std::uint64_t file_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::StreamReadCursor cursor(input);
        auto opened = State::open_forward(cursor, file_bytes, std::move(limits));
        if (auto* error = std::get_if<DocumentError>(&opened)) return *error;
        return std::get<DocumentReader>(opened).validate_nested_fields();
    });
}

std::optional<DocumentError> DocumentReader::validate_nested_fields() const {
    return validate_fields_impl(true);
}

std::optional<DocumentError> DocumentReader::validate_scalar_fields() const {
    return validate_fields_impl(false);
}

struct DocumentReader::Projection {
    std::uint64_t id;
    std::span<const std::uint64_t> path;
    std::ostream& output;
    std::optional<ScalarFieldInfo> selected;
};

ScalarResult DocumentReader::read_verified_scalar_path(
    std::istream& input, std::uint64_t file_bytes, std::uint64_t id,
    std::span<const std::uint64_t> path, std::ostream& output, ReadLimits limits) {
    return detail::translate_document_result([&]() -> ScalarResult {
        detail::StreamReadCursor cursor(input);
        auto opened = State::open_forward(cursor, file_bytes, std::move(limits));
        if (auto* error = std::get_if<DocumentError>(&opened)) return *error;
        Projection request{id, path, output, {}};
        if (auto error = std::get<DocumentReader>(opened).validate_fields_impl(true, &request))
            return *error;
        return request.selected;
    });
}

std::optional<DocumentError> DocumentReader::validate_fields_impl(bool nested, Projection* projection) const {
    const auto state = state_;
    auto result = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        state->checkpoint();
        if (state->root != RootKind::fields || state->profile != Profile::standard)
            fail(Code::invalid_structure, 13);
        const auto& limits = state->limits;
        auto budget = ValidationBudget::create(limits.max_validation_bytes, limits.max_validation_nodes,
                                                limits.max_reader_allocation_bytes, limits.context);
        auto work = limits.max_canonical_work;
        if (projection && projection->path.size() > std::min<std::size_t>(limits.max_value_depth, 256))
            fail(Code::resource_limit, state->body);
        static_cast<void>(state->scan(std::nullopt, [&](auto id, auto raw, auto offset, auto length) {
            // Child extents are already contained in this root payload.
            ValidationBudget::spend(budget.bytes, length, offset);
            if (nested) {
                const bool selected = projection && projection->id == id;
                auto info = state->walk_field(raw, {offset, length},
                    selected ? projection->path : std::span<const std::uint64_t>{},
                    selected ? &projection->output : nullptr, 0, work, budget.allocations, &budget);
                if (selected) projection->selected = info;
                return true;
            }
            budget.visit(offset);
            if (limits.context) detail::require_status(limits.context->charge_work(length), offset);
            state->stream_direct(raw,{offset,length},nullptr);
            return true;
        }, &budget));
        return state->descriptor_error;
    });
    if (result) state->annotate_error(*result);
    return result;
}

DocumentResult<ByteView> DocumentReader::byte_view(std::uint64_t offset, std::size_t length) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<ByteView> {
        state_->checkpoint(offset);
        std::shared_ptr<const void> owner = state_;
        if (const auto direct = state_->direct_bytes(offset, length, owner)) {
            return ByteView(std::move(owner), *direct);
        }
        if (length == 0) {
            return ByteView({}, {});
        }
        if (length > state_->limits.max_value_bytes || length > std::vector<Byte>{}.max_size()) {
            fail(Code::resource_limit, offset);
        }
        struct RetainedByteBuffer {
            OperationContext::RetainedLease retained;
            OperationContext::AllocationLease allocation;
            std::vector<Byte> bytes;
        };
        const auto& context = state_->limits.context;
        auto [retained_status, retained] = OperationContext::RetainedLease::acquire(context, length);
        detail::require_status(retained_status, offset);
        auto [allocation_status, allocation] = OperationContext::AllocationLease::acquire(context, length);
        detail::require_status(allocation_status, offset);
        if (context) {
            detail::require_status(context->charge_materialized(length), offset);
        }
        const auto holder = std::make_shared<RetainedByteBuffer>();
        holder->retained = std::move(retained);
        holder->allocation = std::move(allocation);
        holder->bytes.resize(length);
        state_->read(offset, holder->bytes);
        return ByteView(holder, holder->bytes);
    }, offset);
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

FieldValueView DocumentReader::load_value_view(
    std::uint64_t id, std::uint64_t type, std::uint64_t offset, std::uint64_t length, std::size_t depth) const {
    state_->checkpoint(offset);
    state_->check_value_size(type, offset, length);
    auto storage = byte_view(offset, static_cast<std::size_t>(length));
    if (const auto* error = std::get_if<DocumentError>(&storage)) {
        throw *error;
    }
    auto payload = std::get<ByteView>(std::move(storage));
    const auto actual = state_->unwrap_dynamic({id, static_cast<ValueType>(type), offset, payload.bytes()});
    std::uint64_t nodes = 0;
    state_->validate_value(actual.type, actual.bytes, actual.offset, depth, nodes);
    if (type == static_cast<std::uint64_t>(ValueType::dynamic)) {
        payload = *payload.subview(state_->type_width, actual.bytes.size());
    }
    return FieldValueView{actual.type, std::move(payload)};
}

DocumentResult<std::optional<FieldValueView>> DocumentReader::resolve_field_path(
    std::span<const NestedPathSegment> path) const {
    using Result = DocumentResult<std::optional<FieldValueView>>;
    const auto& s = *state_;
    std::optional<std::size_t> segment;
    auto result = detail::translate_document_result([&]() -> Result {
        s.checkpoint();
        if (s.profile != Profile::standard || s.root != RootKind::fields)
            fail(Code::unsupported_feature, 13);
        if (path.empty()) fail(Code::invalid_structure, 0);
        if (path.size() - 1 > std::min<std::size_t>(s.limits.max_value_depth, 256))
            fail(Code::resource_limit, s.body);
        if (const auto problem = validate_all()) return *problem;

        segment = 0;
        auto work = s.limits.max_canonical_work;
        s.spend_work(work, 1, 0);
        const auto* field = s.path_field(path.front(), work);
        if (!field) return std::optional<FieldValueView>{};
        auto root = field_view(field->id);
        if (const auto* issue = std::get_if<DocumentError>(&root)) return *issue;
        const auto& owner = std::get<std::optional<FieldValueView>>(root);
        if (!owner) return std::optional<FieldValueView>{};

        bool dynamic = field->type_id == static_cast<unsigned>(ValueType::dynamic);
        BorrowedFieldValue current{owner->type, owner->payload.bytes()};
        for (std::size_t i = 1; i < path.size(); ++i) {
            segment = i;
            s.spend_work(work, 1, 0);
            const auto next = s.path_child(current, path[i], dynamic, work);
            if (!next) return std::optional<FieldValueView>{};
            current = *next;
        }
        s.checkpoint();
        return std::optional{FieldValueView{current.type, ByteView(owner->payload.owner_, current.bytes)}};
    });
    if (auto* issue = std::get_if<DocumentError>(&result)) s.annotate_error(*issue, segment);
    return result;
}

DocumentResult<std::optional<FieldValueView>> DocumentReader::field_path_view(
    std::uint64_t id, std::span<const std::uint64_t> path) const {
    using Result = DocumentResult<std::optional<FieldValueView>>;
    auto result = detail::translate_document_result([&]() -> Result {
        const auto& s = *state_;
        s.checkpoint();
        if (s.root != RootKind::fields) fail(Code::invalid_structure, 13);
        if (path.size() > std::min<std::size_t>(s.limits.max_value_depth, 256)) {
            fail(Code::resource_limit, s.body);
        }
        struct Frame { std::uint64_t type, offset, length; };
        auto frame = s.scan(id, [](auto, auto type, auto offset, auto length) {
            return Frame{type, offset, length};
        });
        if (!frame) return std::optional<FieldValueView>{};
        auto work = s.limits.max_canonical_work;
        std::size_t depth = 0;
        for (auto target : path) {
            auto [type, cursor, length] = *frame;
            s.check_value_size(type, cursor, length);
            const auto end = cursor + length; // scan or previous step checked containment
            auto read = [&](std::size_t width) {
                if (width > end - cursor) fail(Code::truncated_input, cursor);
                return s.read_uint(cursor, width);
            };
            if (s.limits.context) {
                detail::require_status(s.limits.context->check_recursion(++depth), cursor);
                detail::require_status(s.limits.context->charge_nodes(1), cursor);
            }
            if (type == static_cast<unsigned>(ValueType::dynamic)) {
                if (!s.version.minor) fail(Code::unsupported_feature, cursor);
                type = read(s.type_width);
            }
            if (!s.admitted_type_number(type) || !s.supported_type(static_cast<ValueType>(type))) {
                fail(Code::unsupported_feature, cursor);
            }
            const auto logical = s.base_type(static_cast<ValueType>(type));
            if (!State::composite(logical)) fail(Code::invalid_structure, cursor);
            const bool record = logical == ValueType::record;
            const bool map = logical == ValueType::map;
            auto count = logical == ValueType::union_value ? 1 : read(s.length_width);
            if (count > s.limits.max_fields / (map ? 2 : 1)) fail(Code::resource_limit, cursor);
            if (map) count *= 2;
            frame.reset();
            for (std::uint64_t i = 0; i < count; ++i) {
                s.spend_work(work, 1, cursor);
                auto key = record ? read(s.id_width) : i;
                if (record) {
                    const auto* def = s.find_field_def(key);
                    if (!def) fail(Code::invalid_structure, cursor - s.id_width);
                    type = def->type_id;
                } else {
                    type = read(s.type_width);
                }
                length = read(s.length_width);
                if (length > end - cursor) fail(Code::truncated_input, cursor);
                s.check_value_size(type, cursor, length);
                if (key == target) {
                    if (i + 1 == count && length != end - cursor) {
                        fail(Code::invalid_structure, cursor + length);
                    }
                    frame = Frame{type, cursor, length};
                    break;
                }
                cursor += length;
            }
            if (!frame) {
                if (cursor != end) fail(Code::invalid_structure, cursor);
                return std::optional<FieldValueView>{};
            }
        }
        return std::optional{load_value_view(id, frame->type, frame->offset, frame->length, path.size())};
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        error->field_id = id;
        state_->annotate_error(*error);
    }
    return result;
}

DocumentResult<std::optional<FieldValueView>> DocumentReader::field_view(std::uint64_t id) const {
    if (state_->root == RootKind::mixed) {
        auto child = section(0);
        if (const auto* error = std::get_if<DocumentError>(&child)) {
            return *error;
        }
        auto result = std::get<std::optional<DocumentReader>>(child).value().field_view(id);
        if (auto* error = std::get_if<DocumentError>(&result)) {
            error->offset += state_->sections[0].offset;
            error->path.section_chain.insert(error->path.section_chain.begin(), 0);
            state_->annotate_error(*error);
        }
        return result;
    }
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<FieldValueView>> {
        state_->checkpoint(0);
        if (state_->root != RootKind::fields) {
            fail(Code::invalid_structure, 13);
        }
        return state_->scan(id, [&](auto, std::uint64_t type, std::uint64_t offset, std::uint64_t length) {
            return load_value_view(id, type, offset, length);
        });
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

DocumentResult<FixedSequenceView> DocumentReader::fixed_sequence_view() const {
    if (state_->root == RootKind::mixed) {
        auto child = section(1);
        if (const auto* error = std::get_if<DocumentError>(&child)) {
            return *error;
        }
        auto result = std::get<std::optional<DocumentReader>>(child).value().fixed_sequence_view();
        if (auto* error = std::get_if<DocumentError>(&result)) {
            error->offset += state_->sections[1].offset;
            error->path.section_chain.insert(error->path.section_chain.begin(), 1);
            state_->annotate_error(*error);
        }
        return result;
    }
    auto result = detail::translate_document_result([&]() -> DocumentResult<FixedSequenceView> {
        state_->checkpoint(0);
        if (state_->root != RootKind::list || state_->mode != 2) {
            return DocumentError{Code::unsupported_feature, state_->header_size, std::nullopt};
        }
        const auto length = state_->size - state_->body;
        if (length > std::numeric_limits<std::size_t>::max() || state_->stride > std::numeric_limits<std::size_t>::max() ||
            (length != 0 && state_->stride > state_->limits.max_value_bytes)) {
            return DocumentError{Code::resource_limit, state_->body, std::nullopt};
        }
        if (state_->descriptor_error) {
            return *state_->descriptor_error;
        }
        if (state_->common_type > 0xff) {
            return DocumentError{Code::unsupported_feature, state_->body, std::nullopt};
        }
        auto payload = byte_view(state_->body, static_cast<std::size_t>(length));
        if (const auto* error = std::get_if<DocumentError>(&payload)) {
            return *error;
        }
        return FixedSequenceView(static_cast<ValueType>(state_->common_type), static_cast<std::size_t>(state_->stride),
                                 std::get<ByteView>(std::move(payload)));
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

DocumentResult<std::optional<FieldValue>>
DocumentReader::record_field(std::uint64_t index, std::uint64_t id) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<FieldValue>> {
        state_->checkpoint(0);
        if (!state_->record_mode()) {
            fail(Code::invalid_structure, 13);
        }
        return state_->scan_records(index, id);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error, index);
    }
    return result;
}

std::uint64_t DocumentReader::record_scan_bound() const noexcept {
    if (!state_->variable_record) {
        return 0;
    }
    const auto interval = state_->limits.list_checkpoint_interval;
    return interval ? std::min(interval, state_->field_count) : state_->field_count;
}

DocumentResult<std::uint64_t> DocumentReader::record_boundary(std::uint64_t index) const {
    return detail::translate_document_result([&]() -> DocumentResult<std::uint64_t> {
        state_->checkpoint();
        if (!state_->record_mode()) {
            fail(Code::unsupported_feature, state_->header_size);
        }
        if (index > state_->field_count) {
            fail(Code::constraint_violation, state_->body);
        }
        if (!state_->variable_record) {
            // check_fixed_extent validated count * stride at open.
            return state_->body + index * state_->stride;
        }
        if (index == state_->field_count && state_->limits.list_checkpoint_interval) {
            return state_->size;  // The opening scan checked the exact end.
        }
        auto [first, offset] = state_->frame_start(index);
        for (auto i = first; i < index; ++i) {
            if (state_->limits.context) {
                detail::require_status(state_->limits.context->charge_work(1), offset);
            }
            const auto length = state_->read_uint(offset, state_->length_width);
            state_->check_range(offset, length);
            offset += length;
        }
        return offset;
    });
}

std::optional<DocumentError> DocumentReader::visit_records(const RecordVisitor& visitor) const {
    const auto state = state_;
    auto error = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        state->checkpoint();
        if (!visitor) {
            fail(Code::invalid_structure, 0);
        }
        if (!state->record_mode()) {
            fail(Code::unsupported_feature, state->header_size);
        }
        const auto& limits = state->limits;
        auto budget = ValidationBudget::create(limits.max_validation_bytes, limits.max_validation_nodes,
                                               limits.max_reader_allocation_bytes, limits.context);
        const auto count = state->schema.size();
        if (count > limits.max_reader_allocation_bytes / sizeof(RecordFieldExtent)) {
            fail(Code::resource_limit, state->body);
        }
        budget.allocate(count * sizeof(RecordFieldExtent), state->body);
        std::vector<RecordFieldExtent> extents(count);
        state->scan_records(std::nullopt, std::nullopt, false, &budget, extents, &visitor);
        return std::nullopt;
    });
    if (error) {
        state->annotate_error(*error);
    }
    return error;
}

DocumentResult<std::vector<RecordFieldExtent>> DocumentReader::record_extents(std::uint64_t index) const {
    using Result = DocumentResult<std::vector<RecordFieldExtent>>;
    auto result = detail::translate_document_result([&]() -> Result {
        state_->checkpoint();
        if (!state_->record_mode()) {
            fail(Code::unsupported_feature, state_->header_size);
        }
        if (index >= state_->field_count) {
            fail(Code::constraint_violation, state_->body);
        }
        const auto& limits = state_->limits;
        auto budget = ValidationBudget::create(limits.max_validation_bytes, limits.max_validation_nodes,
                                               limits.max_reader_allocation_bytes, limits.context);
        const auto count = state_->schema.size();
        if (count > limits.max_reader_allocation_bytes / sizeof(RecordFieldExtent)) {
            fail(Code::resource_limit, state_->body);
        }
        budget.allocate(count * sizeof(RecordFieldExtent), state_->body);
        std::vector<RecordFieldExtent> extents(count);
        state_->scan_records(index, std::nullopt, false, &budget, extents);
        return extents;
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error, index);
    }
    return result;
}

DocumentResult<std::optional<FieldValueView>> DocumentReader::fixed_record_field_view(
    std::uint64_t index, std::uint64_t id) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<FieldValueView>> {
        state_->checkpoint(0);
        if (!state_->record_mode() || state_->variable_record) {
            fail(Code::unsupported_feature, 13);
        }
        if (index < state_->field_count) {
            auto offset = state_->body + index * state_->stride;
            for (const auto& field : state_->schema) {
                state_->checkpoint(offset);
                if (field.id == id) {
                    return std::optional{load_value_view(id, field.type_id, offset, field.width)};
                }
                offset += field.width;
            }
        }
        return std::optional<FieldValueView>{};
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        if (!error->field_id) {
            error->field_id = id;
        }
        state_->annotate_error(*error, index);
    }
    return result;
}

std::optional<DocumentError> DocumentReader::visit_fields(const FieldVisitor& visitor) const {
    const auto state = state_;
    auto error = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        if (!visitor) {
            fail(Code::invalid_structure, 0);
        }
        state->checkpoint();
        if (state->root == RootKind::mixed) {
            auto child = section(0);
            if (auto* problem = std::get_if<DocumentError>(&child)) {
                return *problem;
            }
            auto result = std::get<std::optional<DocumentReader>>(child).value().visit_fields(visitor);
            if (result) {
                result->offset += state->sections[0].offset;
                result->path.section_chain.insert(result->path.section_chain.begin(), 0);
            }
            return result;
        }
        if (state->root != RootKind::fields) {
            fail(Code::unsupported_feature, 13);
        }
        const auto& limits = state->limits;
        auto budget = ValidationBudget::create(limits.max_validation_bytes, limits.max_validation_nodes,
                                               limits.max_reader_allocation_bytes, limits.context);
        static_cast<void>(state->scan(std::nullopt, [&](auto id, auto type, auto offset, auto length) {
            // Keep the duplicate-ID set charged until the scan completes.
            const auto held = budget.scratch_lease.bytes();
            const bool more = visitor(id, state->read_value(type, offset, length, &budget));
            detail::require_status(budget.scratch_lease.resize_to(held), offset);
            return more;
        }, &budget));
        return std::nullopt;
    });
    if (error) {
        state->annotate_error(*error);
    }
    return error;
}

std::optional<DocumentError> DocumentReader::visit_list(const ListVisitor& visitor) const {
    const auto state = state_;
    auto error = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        if (!visitor) {
            fail(Code::invalid_structure, 0);
        }
        if (state->root == RootKind::mixed) {
            auto child = section(1);
            if (auto* problem = std::get_if<DocumentError>(&child)) {
                return *problem;
            }
            auto result = std::get<std::optional<DocumentReader>>(child).value().visit_list(visitor);
            if (result) {
                result->offset += state->sections[1].offset;
                result->path.section_chain.insert(result->path.section_chain.begin(), 1);
            }
            return result;
        }
        const bool compressed = state->profile == Profile::packed &&
                                (state->mode == 7 || state->mode == 8 || state->mode == 9);
        if (state->root != RootKind::list || (state->mode > 4 && !compressed) ||
            (state->profile != Profile::standard && state->profile != Profile::packed)) {
            fail(Code::unsupported_feature, 13);
        }
        const auto& limits = state->limits;
        auto budget = ValidationBudget::create(limits.max_validation_bytes, limits.max_validation_nodes,
                                               limits.max_reader_allocation_bytes, limits.context);
        if (compressed) {
            state->visit_compressed(budget, visitor);
            return std::nullopt;
        }
        const ListVisitor deliver = [&](std::uint64_t ordinal, const FieldValue& value) {
            const bool more = visitor(ordinal, value);
            // The owned element goes out of scope before the next read. Release
            // only live scratch, keeping byte, node and allocation totals.
            detail::require_status(budget.scratch_lease.resize_to(0));
            return more;
        };
        static_cast<void>(state->scan_list(std::nullopt, &budget, &deliver));
        return std::nullopt;
    });
    if (error) {
        state->annotate_error(*error);
    }
    return error;
}

std::optional<ValueType> DocumentReader::list_element_type() const noexcept {
    if (state_->root != RootKind::list ||
        (state_->profile != Profile::standard && state_->profile != Profile::packed) ||
        state_->mode == 0 || state_->record_mode() || state_->descriptor_error) {
        return std::nullopt;
    }
    return static_cast<ValueType>(state_->common_type);
}

DocumentResult<std::vector<FieldValue>> DocumentReader::list_values(std::size_t max_materialized_bytes) const {
    return detail::ListScratch{}.load(*this, max_materialized_bytes);
}

DocumentResult<std::vector<FieldValue>> detail::ListScratch::load(
    const DocumentReader& reader, std::size_t budget,
    const std::shared_ptr<OperationContext>& writer) {
    const auto& state_ = reader.state_;
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::vector<FieldValue>> {
        state_->checkpoint(0);
        if (state_->root != RootKind::list ||
            (state_->profile != Profile::standard && state_->profile != Profile::packed) ||
            state_->record_mode()) {
            fail(Code::unsupported_feature, 13);
        }
        if (state_->descriptor_error) {
            return *state_->descriptor_error;
        }
        return state_->collect_list(budget, *this, writer);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

std::optional<SchemaInfo> DocumentReader::schema_info() const noexcept {
    return state_->record_mode() ? std::optional{state_->schema_identity} : std::nullopt;
}

std::optional<SchemaLayoutView> DocumentReader::schema_layout() const noexcept {
    if (!state_->record_mode()) {
        return std::nullopt;
    }
    return SchemaLayoutView{state_->schema_identity, state_->profile,
                            static_cast<std::uint8_t>(state_->mode), state_->schema};
}

DocumentResult<std::optional<FieldValue>>
DocumentReader::resolved_record_field(std::uint64_t index, std::uint64_t id) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<FieldValue>> {
        state_->checkpoint(0);
        if (!state_->record_mode()) {
            fail(Code::invalid_structure, 13);
        }
        return state_->scan_records(index, id, true);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error, index);
    }
    return result;
}

DocumentResult<std::optional<FieldValue>>
DocumentReader::nested_at(const FieldValue& value, std::uint64_t index) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<FieldValue>> {
        state_->checkpoint(0);
        return state_->nested_lookup(value, index, false);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error, index);
    }
    return result;
}

DocumentResult<std::optional<FieldValue>>
DocumentReader::nested_field(const FieldValue& value, std::uint64_t id) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<FieldValue>> {
        state_->checkpoint(0);
        return state_->nested_lookup(value, id, true);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

DocumentResult<std::optional<MapEntry>>
DocumentReader::map_entry(const FieldValue& value, std::uint64_t index) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<MapEntry>> {
        state_->checkpoint(0);
        if (value.type != ValueType::map) {
            fail(Code::invalid_structure, 0);
        }
        if (value.bytes.size() > state_->limits.max_value_bytes) {
            fail(Code::resource_limit, 0);
        }
        std::uint64_t nodes = 0;
        state_->validate_value(value.type, value.bytes, 0, 0, nodes);
        std::optional<MapEntry> result;
        state_->visit_children(value.type, value.bytes, 0, [&](const State::ChildValue& item) {
            if (item.key / 2 != index) {
                return;
            }
            FieldValue member{item.type, {item.bytes.begin(), item.bytes.end()}};
            if (item.key % 2 == 0) {
                result.emplace(MapEntry{std::move(member), FieldValue{ValueType::null, {}}});
            } else {
                result->value = std::move(member);
            }
        });
        return result;
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error, index);
    }
    return result;
}

DocumentResult<DecimalParts> DocumentReader::decimal_parts(const FieldValue& value) const {
    return decimal_parts_view({value.type, value.bytes});
}

DocumentResult<DecimalParts> DocumentReader::decimal_parts_view(BorrowedFieldValue value) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<DecimalParts> {
        state_->checkpoint(0);
        if (value.type != ValueType::decimal) {
            fail(Code::invalid_structure, 0);
        }
        if (value.bytes.size() > state_->limits.max_value_bytes) {
            fail(Code::resource_limit, 0);
        }
        return state_->split_decimal(value.bytes, 0);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

std::optional<TypeRegistryIdentity> DocumentReader::type_registry() const noexcept {
    return state_->type_catalog;
}

std::span<const TypeDefinition> DocumentReader::type_definitions() const noexcept {
    return state_->custom_types;
}

const TypeDefinition* DocumentReader::type_definition(std::uint64_t id) const noexcept {
    return state_->type_definition(id);
}

std::optional<std::uint64_t> DocumentReader::blob_size() const noexcept {
    return state_->profile == Profile::blob ? std::optional{state_->logical_size} : std::nullopt;
}

std::optional<std::uint64_t> DocumentReader::blob_chunk_offset(std::uint64_t index) const noexcept {
    if (state_->profile != Profile::blob || index > state_->chunks.size()) {
        return std::nullopt;
    }
    return index == state_->chunks.size() ? state_->logical_size
                                          : state_->chunks[static_cast<std::size_t>(index)].first;
}

DocumentResult<BlobSplicePlan> DocumentReader::plan_blob_splice(
    std::uint64_t offset, std::uint64_t remove_bytes, std::uint64_t insert_bytes) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<BlobSplicePlan> {
        state_->checkpoint(offset);
        if (state_->profile != Profile::blob || state_->mode != 10) {
            fail(Code::unsupported_feature, state_->header_size);
        }
        state_->check_blob_range(offset, remove_bytes);
        const auto retained = state_->logical_size - remove_bytes;
        if (insert_bytes > std::numeric_limits<std::uint64_t>::max() - retained) {
            fail(Code::resource_limit, offset);
        }
        const auto& chunks = state_->chunks;
        const auto end = offset + remove_bytes;
        auto first = std::ranges::lower_bound(chunks, offset, {}, &State::BlobChunk::first);
        const auto last = std::ranges::lower_bound(chunks, end, {}, &State::BlobChunk::first);
        const auto logical_at = [&](auto it) {
            return it == chunks.end() ? state_->logical_size : it->first;
        };
        const auto stored_at = [&](auto it) {
            return it == chunks.end() ? state_->size : it->stored_offset - (5 + 2 * state_->length_width);
        };
        const bool noop = remove_bytes == 0 && insert_bytes == 0;
        if (!noop && offset < logical_at(first)) {
            --first;  // The edit starts inside the previous chunk.
        }
        return BlobSplicePlan{
            static_cast<std::uint64_t>(first - chunks.begin()), static_cast<std::uint64_t>(last - chunks.begin()),
            stored_at(first), stored_at(last), noop ? 0 : offset - logical_at(first),
            noop ? 0 : logical_at(last) - end, retained + insert_bytes};
    }, offset);
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

std::optional<BlobIdentity> DocumentReader::blob_identity() const noexcept {
    return state_->profile == Profile::blob && state_->mode == 13
        ? std::optional{state_->blob_id} : std::nullopt;
}

DocumentResult<std::vector<std::byte>>
DocumentReader::blob_range(std::uint64_t offset, std::size_t length) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        state_->checkpoint(offset);
        if (state_->profile != Profile::blob) {
            fail(Code::invalid_structure, 6);
        }
        return state_->blob_part(offset, length);
    }, offset);
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

std::optional<DocumentError> DocumentReader::visit_blob_chunks(const ChunkVisitor& visitor) const {
    const auto state = state_;
    auto error = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        if (!visitor) {
            fail(Code::invalid_structure, 0);
        }
        if (state->profile != Profile::blob) {
            fail(Code::unsupported_feature, 6);
        }
        const auto& limits = state->limits;
        auto budget = ValidationBudget::create(limits.max_validation_bytes, limits.max_validation_nodes,
                                               limits.max_reader_allocation_bytes, limits.context);
        const ListVisitor deliver = [&](auto index, const FieldValue& value) {
            return visitor(index, value.bytes);
        };
        state->scan_list(std::nullopt, &budget, &deliver);
        return std::nullopt;
    });
    if (error) {
        state->annotate_error(*error);
    }
    return error;
}

std::optional<DocumentError> DocumentReader::read_streamed_blob_range(
    std::istream& input, std::uint64_t file_bytes, std::uint64_t offset,
    std::uint64_t length, std::ostream& output, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(limits.context);
        if (length > UINT64_MAX - offset) fail(Code::invalid_structure, offset);
        detail::StreamReadCursor cursor(input);
        const State::ForwardRange request{offset, offset + length, output};
        auto state = std::make_shared<State>(std::move(limits));
        state->forward = &cursor;
        state->requested = &request;
        state->size = file_bytes;
        auto opened = open(state);
        if (auto* error = std::get_if<DocumentError>(&opened)) return *error;
        state->check_blob_range(offset, length);
        return std::nullopt;
    });
}

std::optional<DocumentError> DocumentReader::stream_blob_range(
    std::uint64_t offset, std::uint64_t length, std::ostream& output) const {
    auto error = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        state_->checkpoint(offset);
        if (state_->profile != Profile::blob) {
            fail(Code::invalid_structure, 6);
        }
        state_->check_blob_range(offset, length);
        state_->visit_blob_range(offset, length, [&](std::span<const Byte> bytes, std::uint64_t logical_offset) {
            if (const auto err = detail::write_exact(output, logical_offset, bytes)) {
                throw *err;
            }
        }, true);
        return std::nullopt;
    }, offset);
    if (error) {
        state_->annotate_error(*error);
    }
    return error;
}

DocumentResult<std::vector<std::byte>> DocumentReader::canonical_bytes(const FieldValue& value) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        state_->checkpoint(0);
        auto work = state_->limits.max_canonical_work;
        OperationContext::AllocationLease alloc_lease;
        if (state_->limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(state_->limits.context, 0);
            detail::require_status(status, 0);
            alloc_lease = std::move(acquired);
        }
        return state_->canonical(value, work, state_->limits.context ? &alloc_lease : nullptr);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

DocumentResult<std::strong_ordering> DocumentReader::canonical_compare(
    const FieldValue& lhs, const FieldValue& rhs) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::strong_ordering> {
        state_->checkpoint(0);
        auto work = state_->limits.max_canonical_work;
        OperationContext::AllocationLease alloc_lease;
        if (state_->limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(state_->limits.context, 0);
            detail::require_status(status, 0);
            alloc_lease = std::move(acquired);
        }
        const auto left = state_->canonical(lhs, work, state_->limits.context ? &alloc_lease : nullptr);
        const auto right = state_->canonical(rhs, work, state_->limits.context ? &alloc_lease : nullptr);
        state_->spend_work(work, std::min(left.size(), right.size()), 0);
        return std::lexicographical_compare_three_way(left.begin(), left.end(), right.begin(), right.end());
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

DocumentResult<bool> DocumentReader::canonical_equal(const FieldValue& lhs, const FieldValue& rhs) const {
    const auto order = canonical_compare(lhs, rhs);
    if (const auto* error = std::get_if<DocumentError>(&order)) {
        return *error;
    }
    return std::get<std::strong_ordering>(order) == std::strong_ordering::equal;
}

DocumentResult<Sha256Digest> DocumentReader::canonical_hash(const FieldValue& value) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<Sha256Digest> {
        const auto bytes = canonical_bytes(value);
        if (const auto* error = std::get_if<DocumentError>(&bytes)) {
            return *error;
        }
        const auto& canonical_data = std::get<std::vector<Byte>>(bytes);
        state_->checkpoint(0);
        if (state_->limits.context) {
            detail::require_status(state_->limits.context->charge_work(canonical_data.size()), 0);
        }
        const auto digest = sha256(canonical_data);
        if (const auto* hashed = std::get_if<Sha256Digest>(&digest)) {
            return *hashed;
        }
        const auto problem = std::get<TransformError>(digest);
        return DocumentError{problem == TransformError::provider_unavailable
            ? Code::provider_unavailable : Code::io_error, 0, std::nullopt};
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

DocumentResult<std::optional<BorrowedFieldValue>>
DocumentReader::nested_at_view(BorrowedFieldValue value, std::uint64_t index) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<BorrowedFieldValue>> {
        return state_->nested_at_borrowed(value, index);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

DocumentResult<std::optional<BorrowedFieldValue>>
DocumentReader::nested_field_view(BorrowedFieldValue value, std::uint64_t id) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<BorrowedFieldValue>> {
        return state_->nested_field_borrowed(value, id);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        if (!error->field_id) {
            error->field_id = id;
        }
        state_->annotate_error(*error);
    }
    return result;
}

DocumentResult<std::optional<BorrowedMapEntry>>
DocumentReader::map_entry_view(BorrowedFieldValue value, std::uint64_t index) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<BorrowedMapEntry>> {
        return state_->map_entry_borrowed(value, index);
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

std::optional<DocumentError> DocumentReader::visit_map(BorrowedFieldValue value, const MapVisitor& visitor) const {
    const auto state = state_;
    auto error = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        if (!visitor) {
            fail(Code::invalid_structure, 0);
        }
        state->map_entry_borrowed(value, 0, &visitor);
        return std::nullopt;
    });
    if (error) {
        state->annotate_error(*error);
    }
    return error;
}

std::optional<DocumentError> DocumentReader::visit_composite_iterative(
    BorrowedFieldValue value,
    const std::function<bool(const CompositeNodeView&)>& visitor) const {
    auto error = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        if (!visitor) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        state_->visit_composite_borrowed(value, visitor);
        return std::nullopt;
    });
    if (error) {
        state_->annotate_error(*error);
    }
    return error;
}

std::optional<DocumentError> DocumentReader::visit_composite_iterative(
    const FieldValue& value,
    const std::function<bool(const CompositeNodeView&)>& visitor) const {
    return visit_composite_iterative(BorrowedFieldValue{value.type, value.bytes}, visitor);
}

std::optional<DocumentError> DocumentReader::stream_canonical_bytes(
    BorrowedFieldValue value,
    const std::function<bool(std::span<const std::byte>)>& sink) const {
    auto error = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        if (!sink) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        state_->stream_canonical_borrowed(value, sink);
        return std::nullopt;
    });
    if (error) {
        state_->annotate_error(*error);
    }
    return error;
}

std::optional<DocumentError> DocumentReader::stream_canonical_bytes(
    const FieldValue& value,
    const std::function<bool(std::span<const std::byte>)>& sink) const {
    return stream_canonical_bytes(BorrowedFieldValue{value.type, value.bytes}, sink);
}

DocumentResult<Sha256Digest> DocumentReader::canonical_sha256(BorrowedFieldValue value) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<Sha256Digest> {
        state_->checkpoint(0);
        auto hasher_result = Sha256Hasher::create();
        if (const auto* err = std::get_if<TransformError>(&hasher_result)) {
            return DocumentError{
                *err == TransformError::provider_unavailable ? Code::provider_unavailable : Code::io_error,
                0, std::nullopt};
        }
        auto hasher = std::get<Sha256Hasher>(std::move(hasher_result));
        TransformError hash_error = TransformError::provider_failure;
        bool has_hash_error = false;
        const auto stream_error = stream_canonical_bytes(value, [&](std::span<const Byte> chunk) {
            const auto updated = hasher.update(chunk);
            if (const auto* err = std::get_if<TransformError>(&updated)) {
                hash_error = *err;
                has_hash_error = true;
                return false;
            }
            return true;
        });
        if (stream_error) {
            return *stream_error;
        }
        if (has_hash_error) {
            return DocumentError{
                hash_error == TransformError::provider_unavailable ? Code::provider_unavailable : Code::io_error,
                0, std::nullopt};
        }
        const auto finished = hasher.finish();
        if (const auto* digest = std::get_if<Sha256Digest>(&finished)) {
            return *digest;
        }
        const auto err = std::get<TransformError>(finished);
        return DocumentError{
            err == TransformError::provider_unavailable ? Code::provider_unavailable : Code::io_error,
            0, std::nullopt};
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error);
    }
    return result;
}

DocumentResult<Sha256Digest> DocumentReader::canonical_sha256(const FieldValue& value) const {
    return canonical_sha256(BorrowedFieldValue{value.type, value.bytes});
}

std::optional<DeltaInfo> DocumentReader::delta_info() const noexcept {
    return state_->profile == Profile::delta ? std::optional{state_->delta} : std::nullopt;
}

DocumentResult<std::optional<StoredDeltaEdit>> DocumentReader::delta_edit(std::uint64_t index) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::optional<StoredDeltaEdit>> {
        state_->checkpoint(0);
        if (state_->profile != Profile::delta) {
            fail(Code::invalid_structure, 6);
        }
        if (index >= state_->edits.size()) {
            return std::optional<StoredDeltaEdit>{};
        }
        const auto& edit = state_->edits[static_cast<std::size_t>(index)];
        auto payload = state_->read_value(static_cast<unsigned>(ValueType::bytes),
                                          edit.insertion.offset, edit.insertion.length);
        return std::optional{StoredDeltaEdit{edit.offset, edit.removed, std::move(payload.bytes)}};
    });
    if (auto* error = std::get_if<DocumentError>(&result)) {
        state_->annotate_error(*error, index);
    }
    return result;
}

DocumentResult<SectionGraph> DocumentReader::section_dependencies(std::size_t max_references) const {
    return detail::translate_document_result([&]() -> DocumentResult<SectionGraph> {
        if (profile() != Profile::container) return DocumentError{Code::invalid_structure, 6, std::nullopt};
        const auto& limits = state_->limits;
        auto budget = ValidationBudget::create(limits.max_validation_bytes, limits.max_validation_nodes,
                                                limits.max_reader_allocation_bytes, limits.context);
        ReferenceCollector collector{{}, max_references};
        auto& graph = collector.graph;
        collector.limit = std::min(collector.limit, graph.edges.max_size());
        auto [status, lease] = OperationContext::AllocationLease::acquire(limits.context, 0);
        detail::require_status(status);
        graph.allocation = std::move(lease);
        if (auto error = validate(budget, &collector)) return *error;
        auto key = [&](SectionEdge edge) {
            if (limits.context) detail::require_status(limits.context->charge_work(1));
            return edge;
        };
        std::ranges::sort(graph.edges, {}, key);
        auto duplicates = std::ranges::unique(graph.edges, {}, key);
        graph.edges.erase(duplicates.begin(), duplicates.end());
        return std::move(graph);
    });
}

std::optional<DocumentError> DocumentReader::validate_all() const {
    auto error = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        auto budget = ValidationBudget::create(
            state_->limits.max_validation_bytes, state_->limits.max_validation_nodes,
            state_->limits.max_reader_allocation_bytes, state_->limits.context);
        return validate(budget);
    });
    if (error) {
        state_->annotate_error(*error);
    }
    return error;
}

std::optional<DocumentError> DocumentReader::validate(ValidationBudget& budget, ReferenceCollector* collector) const {
    auto error = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        budget.checkpoint(0);
        if (state_->profile == Profile::delta) {
            // The edit extents were checked at open. Counting them needs no payload reads.
            budget.visit(state_->body, state_->edits.size());
            return std::nullopt;
        }
        if (state_->root == RootKind::sections || state_->root == RootKind::mixed) {
            for (const auto& entry : state_->sections) {
                budget.checkpoint(entry.offset);
                budget.visit(entry.offset);
                auto result = open_section(entry.id, &budget, collector);
                if (const auto* err = std::get_if<DocumentError>(&result)) {
                    return *err;
                }
                if (const auto& child = std::get<std::optional<DocumentReader>>(result)) {
                    if (auto err = child->validate(budget)) {
                        err->offset = entry.encrypted ? entry.offset : entry.offset + err->offset;
                        err->path.section_chain.insert(err->path.section_chain.begin(), entry.id);
                        return err;
                    }
                }
            }
        } else if (state_->record_mode()) {
            static_cast<void>(state_->scan_records(std::nullopt, std::nullopt, false, &budget));
        } else if (state_->root == RootKind::list) {
            static_cast<void>(state_->scan_list(std::nullopt, &budget));
        } else {
            static_cast<void>(state_->scan(std::nullopt, [&](auto, auto type, auto offset, auto length) {
                return state_->read_value(type, offset, length, &budget);
            }, &budget));
        }
        if (state_->descriptor_error) {
            auto err = *state_->descriptor_error;
            state_->annotate_error(err);
            return err;
        }
        return std::nullopt;
    });
    if (error) {
        state_->annotate_error(*error);
    }
    return error;
}

}  // namespace ddm
