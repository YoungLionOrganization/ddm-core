// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/document.hpp"
#include "ddm/binary.hpp"
#include "ddm/transform.hpp"
#include "ddm/writer.hpp"
#include "section_transform.hpp"
#include "list_registry.hpp"
#include "blob_codec.hpp"
#include "stream_io.hpp"
#include "header.hpp"
#include "error_boundary.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <fstream>
#include <limits>
#include <mutex>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>


#if !defined(DDM_DISABLE_MMAP) && defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif !defined(DDM_DISABLE_MMAP)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ddm {
namespace {

using Code = DocumentErrorCode;
using Byte = std::byte;

[[noreturn]] void fail(Code code, std::uint64_t offset) {
    throw DocumentError{code, offset, std::nullopt};
}

void validate_utf8(std::span<const Byte> bytes, std::uint64_t offset) {
    for (std::size_t i = 0; i < bytes.size();) {
        const auto lead = std::to_integer<unsigned>(bytes[i]);
        if (lead < 0x80) {
            ++i;
            continue;
        }

        unsigned count;
        unsigned scalar;
        unsigned minimum;
        if (lead >= 0xc2 && lead <= 0xdf) {
            count = 2;
            scalar = lead & 0x1f;
            minimum = 0x80;
        } else if (lead >= 0xe0 && lead <= 0xef) {
            count = 3;
            scalar = lead & 0x0f;
            minimum = 0x800;
        } else if (lead >= 0xf0 && lead <= 0xf4) {
            count = 4;
            scalar = lead & 0x07;
            minimum = 0x10000;
        } else {
            fail(Code::invalid_utf8, offset + i);
        }

        if (count > bytes.size() - i) {
            fail(Code::invalid_utf8, offset + i);
        }
        for (unsigned j = 1; j < count; ++j) {
            const auto next = std::to_integer<unsigned>(bytes[i + j]);
            if ((next & 0xc0) != 0x80) {
                fail(Code::invalid_utf8, offset + i + j);
            }
            scalar = (scalar << 6) | (next & 0x3f);
        }
        if (scalar < minimum || scalar > 0x10ffff || (scalar >= 0xd800 && scalar <= 0xdfff)) {
            fail(Code::invalid_utf8, offset + i);
        }
        i += count;
    }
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
    return detail::translate_document_result([&]() -> DocumentResult<FeatureEnvelope> {
        constexpr std::size_t prefix_bytes = 27;
        constexpr std::size_t entry_bytes = 29;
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
            static_cast<void>(parse_type_registry(envelope.payload, 0, definitions.size(),
                                                  [](auto) {}, [](const auto&, auto) {}));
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

struct DocumentReader::State {
    explicit State(ReadLimits requested) : limits(std::move(requested)) {}

    ReadLimits limits;
    FormatVersion version{1, 0};
    bool header_parsed = false;
    bool schema_parsed = false;
    OperationContext::AllocationLease metadata_lease{};
    OperationContext::RetainedLease retained_backing_lease{};
    std::vector<FeatureEnvelope> features;
    std::shared_ptr<const State> parent;
    std::uint64_t parent_offset = 0;
    std::size_t depth = 0;
    std::vector<SectionInfo> sections;
    std::unordered_map<std::uint64_t, std::size_t> section_index;
    std::span<const Byte> memory;
    std::shared_ptr<const std::vector<Byte>> shared_memory;
    std::vector<Byte> authenticated_bytes;
    std::shared_ptr<const void> mapping;
    mutable std::ifstream file;
    mutable std::mutex file_mutex;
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
    std::vector<Block> runs;
    struct Extent {
        std::uint64_t offset;
        std::uint64_t length;
    };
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

    std::optional<std::span<const Byte>> direct_bytes(std::uint64_t offset, std::size_t count) const {
        check_range(offset, count);
        if (mapping || shared_memory || !authenticated_bytes.empty()) {
            return memory.subspan(static_cast<std::size_t>(offset), count);
        }
        if (parent) {
            return parent->direct_bytes(parent_offset + offset, count);
        }
        return std::nullopt;
    }

    void read(std::uint64_t offset, std::span<Byte> out) const {
        check_range(offset, out.size());
        if (out.empty()) {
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
        if (!file.is_open()) {
            std::ranges::copy(memory.subspan(static_cast<std::size_t>(offset), out.size()), out.begin());
            return;
        }
        const std::lock_guard guard(file_mutex);
        if (const auto error = detail::read_exact_at(file, offset, out)) {
            fail(error->code == Code::truncated_input ? Code::io_error : error->code, offset);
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
        auto bytes = item.bytes;
        switch (item.type) {
            case ValueType::unsigned_integer:
                while (bytes.size() > 1 && bytes.back() == Byte{0}) {
                    bytes = bytes.first(bytes.size() - 1);
                }
                break;
            case ValueType::integer:
            case ValueType::timestamp:
            case ValueType::duration:
                while (bytes.size() > 1) {
                    const auto next = std::to_integer<unsigned>(bytes[bytes.size() - 2]);
                    const auto extension = (next & 0x80) != 0 ? Byte{0xff} : Byte{0};
                    if (bytes.back() != extension) {
                        break;
                    }
                    bytes = bytes.first(bytes.size() - 1);
                }
                break;
            case ValueType::null:
            case ValueType::boolean:
            case ValueType::string:
            case ValueType::bytes:
                break;
            default:
                fail(Code::unsupported_feature, item.offset);
        }
        return {item.type, bytes};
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
                          ValidationBudget* budget = nullptr) const {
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
        return value;
    }

    void spend_work(std::uint64_t& work, std::uint64_t amount, std::uint64_t offset) const {
        checkpoint(offset);
        ValidationBudget::spend(work, amount, offset);
        if (limits.context) {
            detail::require_status(limits.context->charge_work(amount), offset);
        }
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
            canonical_number(output, 1, work, alloc_lease);
            canonical_append(output, magnitude, work, alloc_lease);
            canonical_number(output, 1, work, alloc_lease);
            canonical_append(output, magnitude, work, alloc_lease);
            return;
        }
        magnitude.push_back(Byte{0});
        if (negative) {
            negate(magnitude);
        }
        const auto canonical_coefficient =
            scalar_identity({0, ValueType::integer, 0, magnitude}).bytes;

        const auto normalized_exponent = scalar_identity({0, ValueType::integer, 0, exponent}).bytes;
        const auto extension = normalized_exponent.back() >= Byte{0x80} ? Byte{0xff} : Byte{0};
        const auto adjusted_size = std::max(normalized_exponent.size(), sizeof(removed)) + 1;
        spend_work(work, adjusted_size, 0);
        if (limits.context) {
            detail::require_status(scratch_lease.add(adjusted_size), 0);
        }
        std::vector<Byte> adjusted(adjusted_size, extension);
        std::ranges::copy(normalized_exponent, adjusted.begin());
        for (auto& byte : adjusted) {
            const auto next = std::to_integer<std::uint64_t>(byte) + (removed & 0xffu);
            byte = static_cast<Byte>(next & 0xffu);
            removed = (removed >> 8) + (next >> 8);
        }
        const auto canonical_exponent = scalar_identity({0, ValueType::integer, 0, adjusted}).bytes;
        canonical_number(output, canonical_coefficient.size(), work, alloc_lease);
        canonical_append(output, canonical_coefficient, work, alloc_lease);
        canonical_number(output, canonical_exponent.size(), work, alloc_lease);
        canonical_append(output, canonical_exponent, work, alloc_lease);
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
            BinaryReader reader(bytes);
            std::uint64_t bits = 0;
            if (reader.read_uint_le(bytes.size(), bits) != BinaryError::none) {
                fail(Code::invalid_structure, 0);
            }
            constexpr std::uint64_t quiet_nan = 0x7ff8000000000000ULL;
            if (bytes.size() == 4) {
                const auto single = static_cast<std::uint32_t>(bits);
                bits = (single & 0x7fffffffu) > 0x7f800000u ? quiet_nan
                    : std::bit_cast<std::uint64_t>(static_cast<double>(std::bit_cast<float>(single)));
            }
            const auto magnitude = bits & 0x7fffffffffffffffULL;
            bits = magnitude > 0x7ff0000000000000ULL ? quiet_nan : magnitude == 0 ? 0 : bits;
            canonical_number(body_bytes, bits, work, &body_lease);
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

    std::optional<FieldValue> scan_blocks(std::optional<std::uint64_t> index,
                                         ValidationBudget* budget = nullptr) const {
        if (index) {
            checkpoint(body);
            const auto next = std::ranges::upper_bound(blocks, *index, {}, &Block::first);
            const auto& block = *std::prev(next);
            try {
                return read_value(common_type, block.offset + (*index - block.first) * block.stride,
                                  block.stride);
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
                    static_cast<void>(read_value(common_type, offset, block.stride, budget));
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

    FieldValue read_offset_element(std::uint64_t index,
                                   std::size_t budget = std::numeric_limits<std::size_t>::max(),
                                   ValidationBudget* validation = nullptr) const {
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
                if (validation) {
                    validation->visit(body + first);
                } else if (limits.context) {
                    detail::require_status(limits.context->charge_nodes(1), body + first);
                }
                return FieldValue{ValueType::null, {}};
            }
        }
        if (last - first > budget) {
            fail(Code::resource_limit, body + first);
        }
        return read_value(common_type, body + first, last - first, validation);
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
                                                  ValidationBudget* budget) const {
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
        for (const auto& field : schema) {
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
                                                    ValidationBudget* budget) const {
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

    std::optional<FieldValue> scan_records(std::optional<std::uint64_t> index,
                                           std::optional<std::uint64_t> id,
                                           bool resolve_defaults = false,
                                           ValidationBudget* budget = nullptr) const {
        if (index && *index >= field_count) {
            return std::nullopt;
        }
        auto offset = body;
        auto ordinal = std::uint64_t{0};
        if (index && !variable_record) {
            ordinal = *index;
            offset += ordinal * stride;
        }
        for (; ordinal < field_count; ++ordinal) {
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
                    auto selected = read_offset_record(offset, end, id, budget);
                    offset = end;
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
                    auto value = read_capacity_record(offset, end, id, resolve_defaults, presence, validity, budget);
                    offset = end;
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
            const auto codec = read_uint(body, 1);
            const auto stored = read_uint(body, length_width);
            const auto logical = read_uint(body, length_width);
            const auto checksum = read_uint(body, 4);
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
            budget.grow(chunks, start);
            chunks.push_back(BlobChunk{
                logical_size, body, stored, logical, checksum, detail::blob_codecs[static_cast<std::size_t>(codec)],
            });
            body += stored;
            logical_size += logical;
        }
        if (body != size) {
            fail(Code::invalid_structure, body);
        }
    }

    FieldValue read_blob_chunk(const BlobChunk& chunk, ValidationBudget* budget = nullptr,
                               std::optional<std::uint64_t> chunk_index = std::nullopt) const {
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
            auto stored = read_value(static_cast<unsigned>(ValueType::bytes),
                                     chunk.stored_offset, chunk.stored_length, budget);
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
                AesGcmBlock block;
                const auto descriptor = chunk.stored_offset - detail::blob_auth_overhead;
                read(descriptor, block.nonce);
                read(descriptor + block.nonce.size(), block.tag);
                block.ciphertext = std::move(stored.bytes);
                const auto aad = detail::blob_aad(blob_id, *detail::blob_codec_id(chunk.codec), blob_key_id,
                                                  field_count, chunk.first, chunk.stored_length, chunk.logical_length);
                auto decoded = decrypt_aes256_gcm(block, *key, aad, limits.max_value_bytes);
                if (const auto* error = std::get_if<TransformError>(&decoded)) {
                    fail(*error == TransformError::resource_limit ? Code::resource_limit : Code::integrity_failure,
                         chunk.stored_offset);
                }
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

    template<class Consume>
    void visit_blob_range(std::uint64_t offset, std::uint64_t length, Consume consume) const {
        if (length == 0) {
            return;
        }
        auto chunk = std::prev(std::ranges::upper_bound(chunks, offset, {}, &BlobChunk::first));
        while (length != 0) {
            checkpoint(offset);
            const auto chunk_index = static_cast<std::uint64_t>(chunk - chunks.begin());
            const auto bytes = read_blob_chunk(*chunk, nullptr, chunk_index);
            const auto within = static_cast<std::size_t>(offset - chunk->first);
            const auto count = static_cast<std::size_t>(
                std::min<std::uint64_t>(length, bytes.bytes.size() - within));
            consume(std::span{bytes.bytes}.subspan(within, count), offset);
            offset += count;
            length -= count;
            ++chunk;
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
                                         ValidationBudget* budget = nullptr) const {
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
                    static_cast<void>(read_offset_element(i, limits.max_value_bytes, budget));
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
            return scan_blocks(index, budget);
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
                static_cast<void>(read_blob_chunk(chunks[i], budget, i));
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
        visit_sized_list(index, [&](auto type, auto offset, auto length) {
            auto value = read_value(type, offset, length, budget);
            if (index) {
                selected = std::move(value);
            }
        });
        return selected;
    }

    template<class Visit>
    void visit_sized_list(std::optional<std::uint64_t> index, Visit visit) const {
        auto offset = body;
        for (std::uint64_t i = 0; i < field_count; ++i) {
            checkpoint(offset);
            try {
                const auto type = mode == 0 ? read_uint(offset, type_width) : common_type;
                const auto length = mode == 2 ? stride : read_uint(offset, length_width);
                check_range(offset, length);
                if (!index || *index == i) {
                    visit(type, offset, length);
                    if (index) {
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

    std::vector<FieldValue> collect_list(std::size_t budget) const {
        checkpoint(body);
        std::vector<FieldValue> output;
        if (field_count > budget / sizeof(FieldValue) || field_count > output.max_size()) {
            fail(Code::resource_limit, body);
        }
        OperationContext::AllocationLease list_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(
                limits.context, field_count * sizeof(FieldValue));
            detail::require_status(status, body);
            list_lease = std::move(acquired);
        }
        output.reserve(static_cast<std::size_t>(field_count));
        budget -= static_cast<std::size_t>(field_count) * sizeof(FieldValue);
        const auto append = [&](FieldValue value) {
            if (value.bytes.capacity() > budget) {
                fail(Code::resource_limit, body);
            }
            if (limits.context) {
                detail::require_status(list_lease.add(value.bytes.capacity()), body);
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
            visit_sized_list(std::nullopt, [&](auto type, auto offset, auto length) {
                append(bounded_value(type, offset, length));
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
    auto scan(std::optional<std::uint64_t> target, Load load, ValidationBudget* budget = nullptr) const
        -> std::optional<decltype(load(std::uint64_t{}, std::uint64_t{}, std::uint64_t{}))> {
        OperationContext::AllocationLease seen_lease;
        if (!budget && limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
            detail::require_status(status, body);
            seen_lease = std::move(acquired);
        }
        std::unordered_set<std::uint64_t> seen;
        auto offset = body;
        for (std::uint64_t i = 0; i < field_count; ++i) {
            const auto entry = offset;
            checkpoint(entry);
            const auto id = read_uint(offset, id_width);
            try {
                const auto type = field_index.find(id);
                if (type != field_index.end()) {
                    if (budget) {
                        budget->index_entry(entry);
                    } else if (limits.context) {
                        detail::require_status(seen_lease.add(128), entry);
                    }
                }
                if (type == field_index.end() || !seen.insert(id).second) {
                    fail(Code::invalid_structure, entry);
                }
                const auto length = read_uint(offset, length_width);
                check_range(offset, length);
                if (!target || *target == id) {
                    auto value = load(definitions[type->second].type_id, offset, length);
                    if (target) {
                        return value;
                    }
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
        return std::nullopt;
    }

    std::optional<FieldValue> scan(std::optional<std::uint64_t> target) const {
        return scan(target, [&](auto type, auto offset, auto length) { return read_value(type, offset, length); });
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
        OperationContext::RetainedLease retained_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::RetainedLease::acquire(limits.context, bytes->size());
            detail::require_status(status);
            retained_lease = std::move(acquired);
        }
        auto state = std::make_shared<State>(std::move(limits));
        state->memory = *bytes;
        state->size = bytes->size();
        state->shared_memory = std::move(bytes);
        state->retained_backing_lease = std::move(retained_lease);
        return open(std::move(state));
    });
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
        std::size_t length = 0;
        OperationContext::RetainedLease retained_lease;
#ifdef _WIN32
        const auto file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            state.reset();
            return open_file(path, std::move(limits));
        }
        LARGE_INTEGER size{};
        if (GetFileSizeEx(file, &size) && size.QuadPart > 0 &&
            static_cast<std::uint64_t>(size.QuadPart) <= std::numeric_limits<std::ptrdiff_t>::max()) {
            length = static_cast<std::size_t>(size.QuadPart);
        }
        if (length > limits.max_file_bytes) {
            CloseHandle(file);
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        if (limits.context && length != 0) {
            auto [status, acquired] = OperationContext::RetainedLease::acquire(limits.context, length);
            if (status != OperationStatus::ok) {
                CloseHandle(file);
                detail::require_status(status);
            }
            retained_lease = std::move(acquired);
        }
        const auto mapping = length != 0 ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr) : nullptr;
        CloseHandle(file);
        if (mapping != nullptr) {
            const auto view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, length);
            CloseHandle(mapping);
            if (view != nullptr) {
                state->mapping = std::shared_ptr<const void>(view, [](const void* ptr) {
                    UnmapViewOfFile(ptr);
                });
            }
        }
#else
        const auto file = ::open(path.c_str(), O_RDONLY | O_NONBLOCK);
        if (file < 0) {
            state.reset();
            return open_file(path, std::move(limits));
        }
        struct stat status {};
        if (fstat(file, &status) == 0 && S_ISREG(status.st_mode) && status.st_size > 0 &&
            static_cast<std::uintmax_t>(status.st_size) <= std::numeric_limits<std::ptrdiff_t>::max()) {
            length = static_cast<std::size_t>(status.st_size);
        }
        if (length > limits.max_file_bytes) {
            close(file);
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        if (limits.context && length != 0) {
            auto [lease_status, acquired] = OperationContext::RetainedLease::acquire(limits.context, length);
            if (lease_status != OperationStatus::ok) {
                close(file);
                detail::require_status(lease_status);
            }
            retained_lease = std::move(acquired);
        }
        auto* view = length != 0 ? mmap(nullptr, length, PROT_READ, MAP_PRIVATE, file, 0) : MAP_FAILED;
        close(file);
        if (view != MAP_FAILED) {
            state->mapping = std::shared_ptr<const void>(view, [length](const void* ptr) {
                munmap(const_cast<void*>(ptr), length);
            });
        } else if (length == 0 && status.st_mode != 0 && !S_ISREG(status.st_mode)) {
            return DocumentError{Code::io_error, 0, std::nullopt};
        }
#endif
        if (!state->mapping) {
            retained_lease.release();
            state.reset();
            return open_file(path, std::move(limits));
        }
        state->size = length;
        state->memory = std::span(static_cast<const Byte*>(state->mapping.get()), length);
        state->retained_backing_lease = std::move(retained_lease);
        return open(std::move(state));
    });
#endif
}

bool DocumentReader::is_mapped() const noexcept {
    for (auto* state = state_.get(); state != nullptr; state = state->parent.get()) {
        if (!state->authenticated_bytes.empty()) {
            return false;
        }
        if (state->mapping) {
            return true;
        }
    }
    return false;
}

std::span<const SectionInfo> DocumentReader::sections() const noexcept {
    return state_->sections;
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

std::vector<std::uint64_t> DocumentReader::field_ids(std::string_view name) const {
    std::vector<std::uint64_t> ids;
    for (const auto& entry : field_registry()) {
        if (entry.name == name) {
            ids.push_back(entry.id);
        }
    }
    return ids;
}

DocumentResult<std::optional<DocumentReader>> DocumentReader::section(std::uint64_t id) const {
    return open_section(id, nullptr);
}

DocumentResult<std::optional<DocumentReader>>
DocumentReader::open_section(std::uint64_t id, ValidationBudget* budget) const {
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
        child->parent_offset = item->offset;
        child->depth = state_->depth + 1;
        child->size = item->length;
        std::optional<ValidationBudget> opening_budget;
        if (!budget) {
            opening_budget.emplace(ValidationBudget::opening(state_->limits, &child->metadata_lease));
        }
        auto& operation = budget ? *budget : *opening_budget;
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
        auto opened = open(std::move(child), &operation);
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

DocumentResult<ByteView> DocumentReader::byte_view(std::uint64_t offset, std::size_t length) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<ByteView> {
        state_->checkpoint(offset);
        if (const auto direct = state_->direct_bytes(offset, length)) {
            return ByteView(state_, *direct);
        }
        if (length == 0) {
            return ByteView({}, {});
        }
        if (length > state_->limits.max_value_bytes || length > std::vector<Byte>{}.max_size()) {
            fail(Code::resource_limit, offset);
        }
        struct RetainedByteBuffer {
            OperationContext::RetainedLease lease;
            std::vector<Byte> bytes;
        };
        OperationContext::RetainedLease lease;
        if (state_->limits.context) {
            detail::require_status(state_->limits.context->charge_materialized(length), offset);
            auto [status, acquired] = OperationContext::RetainedLease::acquire(state_->limits.context, length);
            detail::require_status(status, offset);
            lease = std::move(acquired);
        }
        const auto holder = std::make_shared<RetainedByteBuffer>();
        holder->lease = std::move(lease);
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
    std::uint64_t id, std::uint64_t type, std::uint64_t offset, std::uint64_t length) const {
    state_->checkpoint(offset);
    state_->check_value_size(type, offset, length);
    auto storage = byte_view(offset, static_cast<std::size_t>(length));
    if (const auto* error = std::get_if<DocumentError>(&storage)) {
        throw *error;
    }
    auto payload = std::get<ByteView>(std::move(storage));
    const auto actual = state_->unwrap_dynamic({id, static_cast<ValueType>(type), offset, payload.bytes()});
    std::uint64_t nodes = 0;
    state_->validate_value(actual.type, actual.bytes, actual.offset, 0, nodes);
    if (type == static_cast<std::uint64_t>(ValueType::dynamic)) {
        payload = *payload.subview(state_->type_width, actual.bytes.size());
    }
    return FieldValueView{actual.type, std::move(payload)};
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
        return state_->scan(id, [&](std::uint64_t type, std::uint64_t offset, std::uint64_t length) {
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
        if (state_->common_type > 0xff ||
            (state_->version.minor == 0 && state_->common_type == static_cast<unsigned>(ValueType::floating))) {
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

DocumentResult<std::vector<FieldValue>> DocumentReader::list_values(std::size_t max_materialized_bytes) const {
    auto result = detail::translate_document_result([&]() -> DocumentResult<std::vector<FieldValue>> {
        state_->checkpoint(0);
        if (state_->root != RootKind::list ||
            (state_->profile != Profile::standard && state_->profile != Profile::packed) ||
            state_->record_mode()) {
            fail(Code::unsupported_feature, 13);
        }
        return state_->collect_list(max_materialized_bytes);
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
        });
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

std::optional<DocumentError> DocumentReader::validate(ValidationBudget& budget) const {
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
                auto result = open_section(entry.id, &budget);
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
            static_cast<void>(state_->scan(std::nullopt, [&](auto type, auto offset, auto length) {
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
