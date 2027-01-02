// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/writer.hpp"
#include "ddm/binary.hpp"
#include "ddm/decimal.hpp"
#include "error_boundary.hpp"
#include "reencode.hpp"
#include "list_registry.hpp"
#include "packed_bits.hpp"
#include "header.hpp"
#include "width_plan.hpp"
#include "stream_io.hpp"
#include "scalar_stream.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <memory>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace ddm {
namespace {

enum class FieldValidation { standalone, container_child };

template<class Definition, class StoredValue>
DocumentResult<std::vector<std::byte>> encode_fields(
    std::span<const Definition> registry, std::span<const StoredValue> fields,
    std::span<const FeatureEnvelope> features,
    unsigned minor, std::size_t max_output_bytes, std::optional<MetadataWidths> requested = std::nullopt,
    FieldValidation validation = FieldValidation::standalone,
    const std::shared_ptr<OperationContext>& context = {},
    OperationContext::AllocationLease* prefix_lease = nullptr,
    std::optional<DocumentReader>* catalog = nullptr) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        detail::context_checkpoint(context);
        std::uint64_t max_id = 0;
        std::uint64_t max_length = std::max(registry.size(), fields.size());
        for (const auto& field : registry) {
            detail::context_checkpoint(context);
            if (minor == 1 && !requested &&
                (field.type == ValueType::decimal || field.type == ValueType::record ||
                 field.type == ValueType::list || field.type == ValueType::tuple ||
                 field.type == ValueType::map || field.type == ValueType::set ||
                 field.type == ValueType::dynamic ||
                 field.type == ValueType::union_value)) {
                return DocumentError{DocumentErrorCode::invalid_width, 0, field.id};
            }
            max_id = std::max(max_id, field.id);
            max_length = std::max<std::uint64_t>(max_length, field.name.size());
        }
        for (const auto& field : fields) {
            detail::context_checkpoint(context);
            max_id = std::max(max_id, field.id);
            max_length = std::max<std::uint64_t>(max_length, field.bytes.size());
        }
        const auto natural_id = min_uint_width(max_id);
        const auto natural_length = min_uint_width(max_length);
        const auto widths = requested.value_or(MetadataWidths{natural_id, 1, natural_length,
                                                               natural_id, natural_length});
        if (minor == 0 && !features.empty()) {
            return DocumentError{DocumentErrorCode::unsupported_feature, 4, std::nullopt};
        }
        if (widths.id < natural_id || widths.length < natural_length || !detail::valid_widths(widths)) {
            return DocumentError{DocumentErrorCode::invalid_width, 8, std::nullopt};
        }
        const auto id_width = widths.id;
        const auto length_width = widths.length;
        auto total = std::size_t{0};
        const auto add = [&](std::size_t bytes) {
            if (bytes > max_output_bytes - total) {
                return false;
            }
            total += bytes;
            return true;
        };
        const auto limited = [] {
            return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
        };
        if (!add(detail::bootstrap_size + length_width)) {
            return limited();
        }
        for (const auto& field : registry) {
            if (!add(id_width + widths.type + length_width) || !add(field.name.size())) {
                return limited();
            }
        }
        const auto base_header = total;
        for (const auto& feature : features) {
            if (!add(detail::feature_envelope_header_size) || !add(feature.payload.size())) {
                return limited();
            }
        }
        const auto measured_header = detail::measure_feature_envelopes(features, base_header);
        if (const auto* err = std::get_if<DocumentError>(&measured_header)) {
            return *err;
        }
        const auto header = std::get<std::uint16_t>(measured_header);
        if (!add(length_width)) {
            return limited();
        }
        for (const auto& field : fields) {
            if (!add(id_width + length_width) || !add(field.bytes.size())) {
                return limited();
            }
        }

        std::vector<std::byte> output;
        if (total > output.max_size()) {
            return limited();
        }
        if (context) {
            detail::require_status(context->charge_work(registry.size() + fields.size()));
        }
        OperationContext::AllocationLease alloc_lease;
        if (context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(context, total);
            detail::require_status(status);
            alloc_lease = std::move(acquired);
        }
        output.resize(total);
        if (const auto err = detail::write_bootstrap(
                std::span{output}.first<detail::bootstrap_size>(),
                FormatVersion{1, static_cast<std::uint8_t>(minor)},
                Profile::standard, RootKind::fields, widths, header)) {
            return *err;
        }
        BinaryWriter writer(std::span{output}.subspan(detail::bootstrap_size));
        const auto put = [&](std::size_t width, std::uint64_t value) {
            return writer.write_uint_le(width, value) == BinaryError::none;
        };
        if (!put(length_width, registry.size())) {
            return limited();
        }
        for (const auto& field : registry) {
            detail::context_checkpoint(context);
            const auto name = std::as_bytes(std::span(field.name.data(), field.name.size()));
            if (!put(id_width, field.id) || !put(widths.type, static_cast<unsigned>(field.type)) ||
                !put(length_width, name.size()) || writer.write_bytes(name) != BinaryError::none) {
                return limited();
            }
        }
        if (const auto err = detail::write_feature_envelopes(writer, features)) {
            return *err;
        }
        if (!put(length_width, fields.size())) {
            return limited();
        }
        for (const auto& field : fields) {
            detail::context_checkpoint(context);
            if (!put(id_width, field.id) || !put(length_width, field.bytes.size()) ||
                writer.write_bytes(field.bytes) != BinaryError::none) {
                return limited();
            }
        }

        if (validation == FieldValidation::container_child) {
            return output;  // It is validated against its parent before publication.
        }
        ReadLimits limits;
        limits.max_fields = std::max<std::uint64_t>({limits.max_fields, fields.size(), registry.size()});
        limits.max_value_bytes = max_output_bytes;
        detail::context_checkpoint(context);
        auto opened = DocumentReader::open_memory(output, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
            return *error;
        }
        detail::context_checkpoint(context);
        // The validated reader borrows the prefix vector until planning ends.
        if (catalog) catalog->emplace(std::get<DocumentReader>(std::move(opened)));
        if (prefix_lease) {
            *prefix_lease = std::move(alloc_lease);
        } else if (context) {
            detail::require_status(context->charge_output(output.size()));
        }
        return output;
    });
}

}  // namespace

DocumentResult<std::vector<std::byte>> encode_standard_fields(
    std::span<const StandardField> fields, std::size_t max_output_bytes,
    std::shared_ptr<OperationContext> context) {
    return encode_fields(fields, fields, {}, 0, max_output_bytes, std::nullopt,
                         FieldValidation::standalone, context);
}

DocumentResult<std::vector<std::byte>> encode_standard_fields_v1_1(
    std::span<const StandardField> fields, std::span<const FeatureEnvelope> features,
    std::size_t max_output_bytes, std::shared_ptr<OperationContext> context) {
    return encode_fields(fields, fields, features, 1, max_output_bytes, std::nullopt,
                         FieldValidation::standalone, context);
}

DocumentResult<std::vector<std::byte>> encode_standard_fields_v1_1(
    std::span<const StandardField> fields, std::span<const FeatureEnvelope> features,
    MetadataWidths widths, std::size_t max_output_bytes,
    std::shared_ptr<OperationContext> context) {
    return encode_fields(fields, fields, features, 1, max_output_bytes, widths,
                         FieldValidation::standalone, context);
}

static std::optional<DocumentError> transfer_scalar(
    std::istream& input, ValueType type, std::uint64_t length, std::uint64_t id,
    detail::StreamWriteCursor& writer, std::span<std::byte> scratch,
    const std::shared_ptr<OperationContext>& context, std::size_t width,
    std::span<std::byte> retained = {}) {
    detail::ScalarState scalar;
    for (std::uint64_t copied = 0; copied < length;) {
        detail::context_checkpoint(context, writer.position(), id);
        const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(length - copied, scratch.size()));
        auto bytes = std::span{scratch}.first(n);
        if (auto error = detail::read_exact(input, writer.position(), bytes)) {
            error->field_id = id;
            error->path.field_id = id;
            return error;
        }
        try {
            detail::validate_chunk(scalar, type, width, bytes, writer.position(), length - copied);
        } catch (DocumentError& error) {
            error.field_id = error.path.field_id = id;
            throw;
        }
        detail::context_checkpoint(context, writer.position(), id);
        if (auto error = writer.write_bytes(bytes)) {
            error->field_id = error->path.field_id = id;
            return error;
        }
        if (!retained.empty())
            std::ranges::copy(bytes,retained.data()+static_cast<std::size_t>(copied));
        copied += n;
    }
    return std::nullopt;
}

namespace {
struct TreeFrame {
    StreamedNode node; // resolved base for framing and transfer
    ValueType wire_type;
    std::uint64_t root;
    std::uint64_t payload;
    bool dynamic;
    std::optional<std::size_t> identity_owner;
};

// Preorder frame indices distinguish collections even across nested values.
struct TreeIdentity {
    std::size_t owner;
    ValueType type;
    std::vector<std::byte> bytes;

    bool operator<(const TreeIdentity& other) const {
        if (owner != other.owner) return owner < other.owner;
        if (type != other.type) return type < other.type;
        return std::ranges::lexicographical_compare(bytes,other.bytes);
    }
};

std::uint64_t stored_count(const StreamedNode& node) {
    return node.type == ValueType::map ? node.children / 2 : node.children;
}

bool branch_type(ValueType type) {
    return type == ValueType::map || type == ValueType::set ||
           type == ValueType::record || type == ValueType::list ||
           type == ValueType::tuple || type == ValueType::union_value;
}

// Walk the flat description once. Each frame retains its measured LEN so
// emission can proceed linearly without rereading metadata or seeking.
struct TreePlan {
    using Code = DocumentErrorCode;
    const StreamedTree& tree;
    const ReadLimits& limits;
    std::uint64_t cap;
    std::map<std::uint64_t,ValueType> registry;
    std::vector<TreeFrame> frames;
    const DocumentReader* catalog;
    bool eof_preflight;
    std::uint64_t input = 0, largest = 0, roots = 0, retained = 0;

    [[noreturn]] void reject(Code code, std::optional<std::uint64_t> id) const {
        throw DocumentError{code, 0, id};
    }

    void add(std::uint64_t& total, std::uint64_t amount, std::uint64_t root) const {
        if (amount > cap - total) reject(Code::resource_limit, root);
        total += amount;
    }

    std::uint64_t measure(std::size_t depth, std::uint64_t root, std::set<std::uint64_t>* ids,
                          std::optional<std::size_t> owner = {}) {
        const auto& w = tree.widths;
        const auto& ctx = limits.context;
        detail::context_checkpoint(ctx, 0, root);
        if (ctx) detail::require_status(ctx->check_recursion(depth), 0, root);
        const auto index = frames.size();
        if (index == tree.nodes.size()) reject(Code::invalid_structure, root);
        auto node = tree.nodes[index];
        if (node.id.has_value() != (ids != nullptr)) reject(Code::invalid_structure, root);
        bool dynamic = false;
        if (ids) {
            const auto def = registry.find(*node.id);
            if (def == registry.end() || !ids->insert(*node.id).second) reject(Code::invalid_structure, root);
            dynamic = def->second == ValueType::dynamic;
            if (!dynamic && def->second != node.type) reject(Code::invalid_structure, root);
        }
        const auto wire_type = node.type;
        if (static_cast<unsigned>(wire_type) > 0xff) {
            const auto* definition = catalog ? catalog->type_definition(static_cast<unsigned>(wire_type)) : nullptr;
            if (!definition || owner) reject(Code::unsupported_feature, root);
            node.type = definition->base;
        }
        if (eof_preflight) node.length = detail::minimum_payload(node.type,w.length);
        frames.push_back({node,wire_type,root,0,dynamic,owner});
        std::uint64_t payload = 0;
        if (dynamic) add(payload, w.type, root);
        if (branch_type(node.type)) {
            if (owner) reject(Code::unsupported_feature, root);
            if (node.type == ValueType::map && node.children % 2) reject(Code::invalid_structure, root);
            if (depth >= std::min<std::size_t>(limits.max_value_depth,256) ||
                node.children > limits.max_fields) reject(Code::resource_limit, root);
            if (node.input || node.length || node.children > tree.nodes.size()-frames.size())
                reject(Code::invalid_structure, root);
            if (node.type == ValueType::union_value) {
                if (node.children != 1) reject(Code::invalid_structure, root);
            } else {
                if (min_uint_width(stored_count(node)) > w.length) reject(Code::invalid_width, root);
                add(payload, w.length, root);
            }
            std::set<std::uint64_t> seen;
            for (std::uint64_t i = 0; i < node.children; ++i) {
                const bool identity = node.type == ValueType::set || (node.type == ValueType::map && i % 2 == 0);
                const auto child = measure(depth+1, root, node.type == ValueType::record ? &seen : nullptr,
                                           identity ? std::optional{index} : std::nullopt);
                add(payload, child, root);
            }
        } else {
            if (node.children || (node.length && !node.input)) reject(Code::invalid_structure, root);
            try {
                if (owner) {
                    detail::identity_type(node.type,node.length,0);
                    if (node.length > limits.max_reader_allocation_bytes - retained ||
                        node.length > std::vector<std::byte>{}.max_size()) reject(Code::resource_limit,root);
                    retained += node.length;
                } else {
                    detail::scalar_type(node.type, node.length, 0);
                }
            } catch (const DocumentError& error) {
                reject(error.code, root);
            }
            add(payload, node.length, root);
            add(input, node.length, root);
            largest = std::max(largest,node.length);
        }
        if (min_uint_width(payload) > w.length) reject(Code::invalid_width, root);
        frames[index].payload = payload;
        add(payload, (ids ? w.id : w.type) + w.length, root);
        return payload;
    }
};
} // namespace

std::optional<DocumentError> detail::stage_tree(
    StreamedTree tree, std::ostream* output, std::uint64_t cap, const ReadLimits& limits,
    OperationContext::TempStorageLease* staging) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        using Code = DocumentErrorCode;
        const auto& ctx = limits.context;
        const auto& w = tree.widths;
        detail::context_checkpoint(ctx);
        cap = std::min(cap, limits.max_file_bytes);
        if (tree.registry.size() > limits.max_fields || tree.nodes.size() > limits.max_validation_nodes)
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        OperationContext::AllocationLease prefix_lease;
        std::optional<DocumentReader> catalog;
        auto features = tree.features;
        if (const auto* feature = tree.type_registry) {
            if (!features.empty()) return DocumentError{Code::invalid_structure,0,std::nullopt};
            if (feature->id != detail::type_registry_feature || !feature->required)
                return DocumentError{Code::unsupported_feature,0,std::nullopt};
            features = {feature,1};
        }
        // Bound even empty envelopes before the header builder indexes IDs.
        OperationContext::AllocationLease feature_lease;
        bool has_catalog = false;
        if (!features.empty()) {
            const auto ceiling = std::min<std::uint64_t>({limits.max_header_bytes,cap,65535});
            auto room = ceiling;
            std::uint64_t entries = 0;
            for (const auto& feature : features) {
                detail::context_checkpoint(ctx);
                if (room < feature_envelope_header_size ||
                    feature.payload.size() > room-feature_envelope_header_size)
                    return DocumentError{Code::resource_limit,14,std::nullopt};
                room -= feature_envelope_header_size + feature.payload.size();
                if (feature.required) {
                    if (feature.id != detail::type_registry_feature)
                        return DocumentError{Code::unsupported_feature,0,std::nullopt};
                    has_catalog = true;
                    entries += feature.payload.size()/29;
                }
            }
            // Parser payload copies, growing feature vector and ID index.
            // Each type definition needs at least 29 descriptor bytes.
            const auto bytes = ceiling-room + features.size()*(2*sizeof(FeatureEnvelope)+128)
                + entries*(2*sizeof(TypeDefinition)+128);
            auto [status, lease] = OperationContext::AllocationLease::acquire(ctx,bytes);
            detail::require_status(status);
            feature_lease = std::move(lease);
            if (ctx) detail::require_status(ctx->charge_work(ceiling-room));
        }
        auto encoded = encode_fields(tree.registry, std::span<const FieldInput>{}, features, 1,
            static_cast<std::size_t>(std::min<std::uint64_t>(cap,65535+8)), w,
            FieldValidation::standalone, ctx, &prefix_lease, has_catalog ? &catalog : nullptr);
        if (auto* error = std::get_if<DocumentError>(&encoded)) return *error;
        auto& prefix = std::get<std::vector<std::byte>>(encoded);
        if (prefix.size()-w.length > limits.max_header_bytes)
            return DocumentError{Code::resource_limit, 14, std::nullopt};

        // Allow 128 bytes per declaration and per possible duplicate-index entry.
        const auto base = tree.registry.size()*std::uint64_t{128};
        constexpr auto per = sizeof(TreeFrame)+128;
        if (tree.nodes.size() > (UINT64_MAX-base)/per)
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        auto [status, metadata] = OperationContext::AllocationLease::acquire(ctx,base+tree.nodes.size()*per);
        detail::require_status(status);
        if (ctx) {
            detail::require_status(ctx->charge_nodes(tree.nodes.size()));
            detail::require_status(ctx->charge_work(tree.nodes.size()));
        }
        if (catalog && catalog->type_definitions().size() > limits.max_fields)
            return DocumentError{Code::resource_limit,0,std::nullopt};
        TreePlan plan{tree,limits,cap,{},{},catalog ? &*catalog : nullptr,!output};
        for (const auto& def : tree.registry) plan.registry.emplace(def.id,def.type);
        plan.frames.reserve(tree.nodes.size());
        std::set<std::uint64_t> seen;
        std::uint64_t total = prefix.size();
        while (plan.frames.size() < tree.nodes.size()) {
            const auto id = tree.nodes[plan.frames.size()].id;
            if (!id) plan.reject(Code::invalid_structure, {});
            if (++plan.roots > limits.max_fields) plan.reject(Code::resource_limit, id);
            plan.add(total, plan.measure(0,*id,&seen), *id);
        }
        catalog.reset();
        BinaryWriter count(std::span{prefix}.last(w.length));
        if (count.write_uint_le(w.length,plan.roots) != BinaryError::none)
            return DocumentError{Code::invalid_width, prefix.size()-w.length, std::nullopt};
        const auto chunk = static_cast<std::size_t>(std::min<std::uint64_t>(
            {plan.largest, 64*1024, limits.max_value_bytes, limits.max_reader_allocation_bytes}));
        if (plan.largest && !chunk) plan.reject(Code::resource_limit, {});
        if (!output) return std::nullopt;  // Structural preflight for EOF sources.
        auto [allocated, buffer_lease] = OperationContext::AllocationLease::acquire(ctx,chunk);
        detail::require_status(allocated);
        if (ctx) {
            if (plan.retained) {
                detail::require_status(metadata.add(plan.retained));
                detail::require_status(ctx->charge_materialized(plan.retained));
            }
            detail::require_status(ctx->charge_input(plan.input));
            detail::require_status(ctx->charge_work(plan.input));
            detail::require_status(ctx->charge_output(total));
        }
        if (staging) detail::require_status(staging->resize_to(total));
        std::vector<std::byte> buffer(chunk);
        detail::StreamWriteCursor writer(*output);
        if (auto error = writer.write_bytes(prefix)) return error;
        std::set<TreeIdentity> identities;
        for (const auto& frame : plan.frames) {
            const auto& node = frame.node;
            detail::context_checkpoint(ctx,writer.position(),frame.root);
            const auto type = static_cast<unsigned>(frame.wire_type);
            if (auto error = writer.write_uint_le(node.id ? w.id : w.type,node.id.value_or(type))) return error;
            if (auto error = writer.write_uint_le(w.length,frame.payload)) return error;
            if (frame.dynamic) {
                if (auto error = writer.write_uint_le(w.type,type)) return error;
            }
            if (branch_type(node.type)) {
                if (node.type != ValueType::union_value) {
                    if (auto error = writer.write_uint_le(w.length,stored_count(node))) return error;
                }
            } else if (frame.identity_owner) {
                const auto offset = writer.position();
                TreeIdentity key{*frame.identity_owner,node.type,{}};
                key.bytes.resize(static_cast<std::size_t>(node.length));
                if (node.length) {
                    if (auto error = transfer_scalar(*node.input,node.type,node.length,frame.root,writer,buffer,ctx,w.length,key.bytes))
                        return error;
                }
                key.bytes.resize(detail::identity_bytes(node.type,key.bytes,offset).size());
                if (!identities.insert(std::move(key)).second)
                    return DocumentError{Code::invalid_structure,offset,frame.root};
            } else if (node.length) {
                if (auto error = transfer_scalar(*node.input,node.type,node.length,frame.root,writer,buffer,ctx,w.length))
                    return error;
            }
        }
        return std::nullopt;
    });
}

std::optional<DocumentError> write_standard_tree(
    StreamedTree tree, std::ostream& output, std::uint64_t cap, ReadLimits limits) {
    return detail::stage_tree(tree,&output,cap,limits,nullptr);
}

template<class Field>
static std::optional<DocumentError> write_scalar_root(
    std::span<const Field> fields, std::ostream* output,
    std::uint64_t max_output_bytes, const std::shared_ptr<OperationContext>& context,
    OperationContext::TempStorageLease* staging = nullptr) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        using Code = DocumentErrorCode;
        detail::context_checkpoint(context);
        std::uint64_t max_id = 0;
        std::uint64_t max_length = fields.size();
        std::uint64_t largest = 0;
        for (const auto& field : fields) {
            detail::context_checkpoint(context);
            try {
                // Raw DECIMAL counts require an explicit document width.
                if (field.type == ValueType::decimal)
                    return DocumentError{Code::unsupported_feature,0,field.id};
                detail::scalar_type(field.type, field.length, 0);
            } catch (DocumentError& error) {
                error.field_id = error.path.field_id = field.id;
                throw;
            }
            max_id = std::max(max_id, field.id);
            largest = std::max(largest, field.length);
            max_length = std::max<std::uint64_t>({max_length, field.length, field.name.size()});
        }
        const auto id = min_uint_width(max_id);
        const auto length = min_uint_width(max_length);
        const MetadataWidths widths{id, 1, length, id, length};
        // Reuse the validated registry encoder. Only its empty body count
        // changes. Values are checked incrementally during transfer.
        OperationContext::AllocationLease prefix_lease;
        auto planned = encode_fields(fields, std::span<const FieldInput>{}, {}, 1,
                                     static_cast<std::size_t>(std::min<std::uint64_t>(max_output_bytes, 65535 + 8)),
                                     widths, FieldValidation::standalone, context, &prefix_lease);
        if (const auto* error = std::get_if<DocumentError>(&planned)) {
            return *error;
        }
        auto& prefix = std::get<std::vector<std::byte>>(planned);
        BinaryWriter count(std::span{prefix}.last(length));
        if (count.write_uint_le(length, fields.size()) != BinaryError::none) {
            return DocumentError{Code::invalid_width, prefix.size() - length, std::nullopt};
        }
        std::uint64_t total = prefix.size();
        std::uint64_t input = 0;
        for (const auto& field : fields) {
            if (id + length > max_output_bytes - total || field.length > max_output_bytes - total - id - length) {
                return DocumentError{Code::resource_limit, total, field.id};
            }
            total += id + length + field.length;
            input += field.length;
        }
        if (!output) return std::nullopt;  // Minimum-size plan for EOF sources.
        const auto chunk = static_cast<std::size_t>(std::min<std::uint64_t>(largest, 64 * 1024));
        auto [status, lease] = OperationContext::AllocationLease::acquire(context, chunk);
        detail::require_status(status);
        if (context) {
            detail::require_status(context->charge_input(input));
            detail::require_status(context->charge_work(input));
            detail::require_status(context->charge_output(total));
        }
        if (staging) detail::require_status(staging->resize_to(total));
        std::vector<std::byte> scratch(chunk);
        detail::StreamWriteCursor writer(*output);
        if (auto error = writer.write_bytes(prefix)) {
            return error;
        }
        for (const auto& field : fields) {
            detail::context_checkpoint(context, writer.position(), field.id);
            if (auto error = writer.write_uint_le(id, field.id)) {
                return error;
            }
            if (auto error = writer.write_uint_le(length, field.length)) {
                return error;
            }
            if (auto error = transfer_scalar(field.input,field.type,field.length,field.id,writer,scratch,context,length))
                return error;
        }
        return std::nullopt;
    });
}

std::optional<DocumentError> detail::check_scalar_plan(
    std::span<const StreamedScalarField> fields, std::uint64_t max_output_bytes,
    const std::shared_ptr<OperationContext>& context) {
    return write_scalar_root(fields, nullptr, max_output_bytes, context);
}

std::optional<DocumentError> detail::stage_scalar_fields(
    std::span<const StreamedScalarField> fields, std::ostream& output, std::uint64_t max_output_bytes,
    const std::shared_ptr<OperationContext>& context, OperationContext::TempStorageLease& staging) {
    return write_scalar_root(fields, &output, max_output_bytes, context, &staging);
}

std::optional<DocumentError> write_standard_bytes_fields(
    std::span<const StreamedBytesField> fields, std::ostream& output,
    std::uint64_t max_output_bytes, std::shared_ptr<OperationContext> context) {
    return write_scalar_root(fields, &output, max_output_bytes, context);
}

std::optional<DocumentError> write_standard_scalar_fields(
    std::span<const StreamedScalarField> fields, std::ostream& output,
    std::uint64_t max_output_bytes, std::shared_ptr<OperationContext> context) {
    return write_scalar_root(fields, &output, max_output_bytes, context);
}

DocumentResult<std::vector<std::byte>> encode_standard_document_v1_1(
    std::span<const FieldDefinition> registry, std::span<const FieldInput> values,
    MetadataWidths widths, std::span<const FeatureEnvelope> features,
    std::size_t max_output_bytes, std::shared_ptr<OperationContext> context) {
    return encode_fields(registry, values, features, 1, max_output_bytes, widths,
                         FieldValidation::standalone, context);
}

DocumentResult<std::vector<std::byte>> encode_container_with_fields(
    std::span<const ContainerSection> sections, std::span<const ContainerFieldSection> field_sections,
    std::size_t max_output_bytes, ReadLimits verification, std::span<const FeatureEnvelope> features) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        using Code = DocumentErrorCode;
        detail::context_checkpoint(verification.context);
        std::vector<ContainerSection> directory;
        if (sections.size() > verification.max_fields ||
            field_sections.size() > verification.max_fields - sections.size() ||
            sections.size() > directory.max_size() ||
            field_sections.size() > directory.max_size() - sections.size()) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        OperationContext::AllocationLease alloc_lease;
        if (verification.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(
                verification.context,
                (sections.size() + field_sections.size()) * sizeof(ContainerSection) +
                    field_sections.size() * sizeof(std::vector<std::byte>));
            detail::require_status(status);
            alloc_lease = std::move(acquired);
        }
        directory.reserve(sections.size() + field_sections.size());
        directory.assign(sections.begin(), sections.end());
        std::vector<std::vector<std::byte>> owned;
        owned.reserve(field_sections.size());
        auto remaining = max_output_bytes;
        for (const auto& section : sections) {
            if (section.document.size() > remaining) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            remaining -= section.document.size();
        }
        for (const auto& child : field_sections) {
            detail::context_checkpoint(verification.context);
            auto encoded = encode_fields(child.registry, child.values, child.features, 1, remaining,
                                         child.widths, FieldValidation::container_child, verification.context);
            if (const auto* error = std::get_if<DocumentError>(&encoded)) {
                return *error;
            }
            owned.push_back(std::get<std::vector<std::byte>>(std::move(encoded)));
            if (verification.context) {
                detail::require_status(alloc_lease.add(owned.back().size()));
            }
            remaining -= owned.back().size();
            directory.push_back({child.id, static_cast<std::uint8_t>(Profile::standard), child.required, owned.back()});
        }
        return encode_container(directory, max_output_bytes, std::move(verification), features);
    });
}

namespace {

DocumentResult<std::vector<std::byte>> reencode_standard_fields_reader(
    const DocumentReader& reader, std::span<const std::byte> source, MetadataWidths widths,
    std::size_t max_output_bytes, const ReadLimits& limits, FieldValidation validation,
    detail::Renames changes = {}) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        using Code = DocumentErrorCode;
        detail::context_checkpoint(limits.context);
        const auto info = reader.info();
        if (info.profile != Profile::standard || info.root != RootKind::fields) {
            return DocumentError{Code::unsupported_feature, 13, std::nullopt};
        }
        if (const auto error = reader.validate_all()) {
            return *error;
        }
        if (changes.empty() && detail::same_widths(info, widths)) {
            if (source.size() > max_output_bytes) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            if (limits.context) {
                auto [status, copy_lease] = OperationContext::AllocationLease::acquire(limits.context, source.size());
                detail::require_status(status);
                if (validation == FieldValidation::standalone) {
                    detail::require_status(limits.context->charge_output(source.size()));
                }
            }
            return std::vector<std::byte>(source.begin(), source.end());
        }
        if (std::ranges::any_of(reader.features(), [](const auto& feature) {
            return !feature.required || feature.id != detail::type_registry_feature;
        })) {
            return DocumentError{Code::unsupported_feature, info.header_bytes, std::nullopt};
        }

        if (reader.type_registry() && widths.type < 2) {
            return DocumentError{Code::invalid_width, 9, std::nullopt};
        }
        const auto definitions = reader.field_registry();
        const auto charge = sizeof(FieldInput) + sizeof(std::vector<std::byte>);
        if (definitions.size() > max_output_bytes / sizeof(FieldDefinition) ||
            info.entry_count > (max_output_bytes - definitions.size() * sizeof(FieldDefinition)) / charge) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        OperationContext::AllocationLease staging_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(
                limits.context,
                definitions.size() * sizeof(FieldDefinition) + static_cast<std::size_t>(info.entry_count) * charge);
            detail::require_status(status);
            staging_lease = std::move(acquired);
        }
        std::vector<FieldDefinition> registry;
        registry.reserve(definitions.size());
        for (const auto& field : definitions) {
            registry.push_back({field.id, field.name, static_cast<ValueType>(field.type_id)});
        }
        std::vector<std::vector<std::byte>> payloads;
        std::vector<FieldInput> fields;
        payloads.reserve(static_cast<std::size_t>(info.entry_count));
        fields.reserve(static_cast<std::size_t>(info.entry_count));
        auto remaining = max_output_bytes - definitions.size() * sizeof(FieldDefinition) -
                         static_cast<std::size_t>(info.entry_count) * charge;
        BinaryReader body(source.subspan(static_cast<std::size_t>(info.header_bytes) + info.length_width));
        for (std::uint64_t i = 0; i < info.entry_count; ++i) {
            const auto offset = info.header_bytes + info.length_width + body.position();
            detail::context_checkpoint(limits.context, offset);
            std::uint64_t id = 0;
            std::uint64_t length = 0;
            std::span<const std::byte> value;
            if (body.read_uint_le(info.id_width, id) != BinaryError::none ||
                body.read_uint_le(info.length_width, length) != BinaryError::none || length > source.size() ||
                body.read_bytes(static_cast<std::size_t>(length), value) != BinaryError::none) {
                return DocumentError{Code::truncated_input, offset, id};
            }
            const auto raw_type = reader.field_definition(id)->type_id;
            detail::ValueReencoder engine(reader, widths, std::min(remaining, limits.max_value_bytes),
                                          limits.max_value_depth, limits.context, changes);
            auto result = engine.encode_raw(raw_type, value);
            if (const auto* error = std::get_if<DocumentError>(&result)) {
                return DocumentError{error->code, offset, id};
            }
            const auto& saved = payloads.emplace_back(std::get<std::vector<std::byte>>(std::move(result)));
            if (saved.capacity() > remaining) {
                return DocumentError{Code::resource_limit, offset, id};
            }
            if (limits.context) {
                detail::require_status(staging_lease.add(saved.capacity()), offset);
            }
            remaining -= saved.capacity();
            fields.push_back({id, saved});
        }
        return encode_fields(std::span<const FieldDefinition>(registry), std::span<const FieldInput>(fields),
                             reader.features(), reader.version().minor, max_output_bytes, widths,
                             validation, limits.context);
    });
}

}  // namespace

DocumentResult<std::vector<std::byte>> detail::remap_field_child(
    const DocumentReader& child, std::span<const std::byte> source, Renames changes,
    std::size_t reference_width, std::size_t limit, const ReadLimits& limits) {
    const auto info = child.info();
    const MetadataWidths widths{info.id_width, info.type_width, info.length_width,
                                std::max(info.ref_width, reference_width), info.offset_width};
    return reencode_standard_fields_reader(child, source, widths, limit, limits,
                                           FieldValidation::container_child, changes);
}

DocumentResult<std::vector<std::byte>> reencode_standard_fields(
    std::span<const std::byte> source, MetadataWidths widths, std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        using Code = DocumentErrorCode;
        detail::context_checkpoint(limits.context);
        if (!detail::valid_widths(widths)) {
            return DocumentError{Code::invalid_width, 8, std::nullopt};
        }
        const auto opened = DocumentReader::open_memory(source, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        return reencode_standard_fields_reader(
            std::get<DocumentReader>(opened), source, widths, max_output_bytes, limits,
            FieldValidation::standalone);
    });
}

DocumentResult<std::vector<std::byte>> reencode_container_section(
    std::span<const std::byte> container, std::uint64_t section_id,
    MetadataWidths widths, std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        using Code = DocumentErrorCode;
        detail::context_checkpoint(limits.context);
        if (!detail::valid_widths(widths)) {
            return DocumentError{Code::invalid_width, 8, std::nullopt};
        }
        const auto opened = DocumentReader::open_memory(container, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        const auto& reader = std::get<DocumentReader>(opened);
        if (reader.profile() != Profile::container) {
            return DocumentError{Code::unsupported_feature, 6, std::nullopt};
        }
        if (const auto error = reader.validate_all()) {
            return *error;
        }
        const SectionInfo* entry = nullptr;
        for (const auto& candidate : reader.sections()) {
            if (candidate.id == section_id) {
                entry = &candidate;
                break;
            }
        }
        if (!entry) {
            return DocumentError{Code::invalid_structure, 0, section_id};
        }
        if (entry->encrypted || entry->profile != static_cast<unsigned>(Profile::standard)) {
            return DocumentError{Code::unsupported_feature, entry->offset, section_id};
        }
        const auto child = reader.section(section_id);
        if (const auto* error = std::get_if<DocumentError>(&child)) {
            return *error;
        }
        const auto& maybe_child = std::get<std::optional<DocumentReader>>(child);
        if (!maybe_child) {
            return DocumentError{Code::invalid_structure, entry->offset, section_id};
        }
        const auto slice = container.subspan(
            static_cast<std::size_t>(entry->offset), static_cast<std::size_t>(entry->length));
        auto reencoded = reencode_standard_fields_reader(
            *maybe_child, slice, widths, max_output_bytes, limits, FieldValidation::container_child);
        if (const auto* error = std::get_if<DocumentError>(&reencoded)) {
            return *error;
        }
        const auto& child_bytes = std::get<std::vector<std::byte>>(reencoded);
        OperationContext::AllocationLease child_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(
                limits.context, child_bytes.size());
            detail::require_status(status, entry->offset);
            child_lease = std::move(acquired);
        }
        const std::array mutation{
            ContainerMutation{section_id,
                              ContainerSection{section_id, static_cast<std::uint8_t>(Profile::standard),
                                               entry->required, child_bytes, false}},
        };
        return mutate_container(container, mutation, {}, max_output_bytes, std::move(limits));
    });
}

DocumentResult<std::vector<std::byte>> mutate_standard_fields(
    std::span<const std::byte> source, std::span<const FieldMutation> changes,
    std::size_t max_output_bytes, ReadLimits limits) {
    return edit_standard_fields(source, {}, {}, changes, max_output_bytes, std::move(limits));
}

DocumentResult<std::vector<std::byte>> edit_standard_fields(
    std::span<const std::byte> source, std::span<const FieldDefinition> declarations,
    std::span<const FieldRename> renames, std::span<const FieldMutation> changes,
    std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        using Code = DocumentErrorCode;
        detail::context_checkpoint(limits.context);
        if (changes.size() > limits.max_fields || declarations.size() > limits.max_fields ||
            renames.size() > limits.max_fields) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        const auto opened = DocumentReader::open_memory(source, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        const auto& reader = std::get<DocumentReader>(opened);
        if (reader.profile() != Profile::standard || reader.root_kind() != RootKind::fields) {
            return DocumentError{Code::unsupported_feature, 13, std::nullopt};
        }
        if (const auto error = reader.validate_all()) {
            return *error;
        }
        const auto original = reader.field_registry();
        std::vector<FieldDefinition> registry;
        if (declarations.size() > limits.max_fields - original.size() ||
            original.size() > registry.max_size() || declarations.size() > registry.max_size() - original.size()) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        OperationContext::AllocationLease staging_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(
                limits.context, (original.size() + declarations.size()) * sizeof(FieldDefinition));
            detail::require_status(status);
            staging_lease = std::move(acquired);
        }
        std::unordered_map<std::uint64_t, std::string_view> names;
        for (const auto& rename : renames) {
            detail::context_checkpoint(limits.context);
            if (!reader.field_definition(rename.id) || !names.emplace(rename.id, rename.name).second) {
                return DocumentError{Code::invalid_structure, 0, rename.id};
            }
        }
        registry.reserve(original.size() + declarations.size());
        for (const auto& field : original) {
            const auto rename = names.find(field.id);
            registry.push_back({field.id, rename == names.end() ? std::string_view(field.name) : rename->second,
                                static_cast<ValueType>(field.type_id)});
        }
        std::unordered_set<std::uint64_t> added;
        for (const auto& declaration : declarations) {
            detail::context_checkpoint(limits.context);
            if (reader.field_definition(declaration.id) || !added.insert(declaration.id).second) {
                return DocumentError{Code::invalid_structure, 0, declaration.id};
            }
            registry.push_back(declaration);
        }
        std::unordered_map<std::uint64_t, const FieldMutation*> pending;
        for (const auto& change : changes) {
            detail::context_checkpoint(limits.context);
            if ((!reader.field_definition(change.id) && !added.contains(change.id)) ||
                !pending.emplace(change.id, &change).second) {
                return DocumentError{Code::invalid_structure, 0, change.id};
            }
            if (change.replacement && change.replacement->size() > limits.max_value_bytes) {
                return DocumentError{Code::resource_limit, 0, change.id};
            }
        }

        const auto info = reader.info();
        BinaryReader body(source.subspan(static_cast<std::size_t>(info.header_bytes)));
        std::uint64_t count = 0;
        if (body.read_uint_le(info.length_width, count) != BinaryError::none) {
            return DocumentError{Code::truncated_input, info.header_bytes, std::nullopt};
        }
        if (limits.context) {
            detail::require_status(staging_lease.add((count + changes.size()) * sizeof(FieldInput)),
                                   info.header_bytes);
        }
        std::vector<FieldInput> values;
        for (std::uint64_t i = 0; i < count; ++i) {
            std::uint64_t id = 0;
            std::uint64_t length = 0;
            std::span<const std::byte> bytes;
            const auto offset = info.header_bytes + body.position();
            detail::context_checkpoint(limits.context, offset);
            if (body.read_uint_le(info.id_width, id) != BinaryError::none ||
                body.read_uint_le(info.length_width, length) != BinaryError::none ||
                length > source.size() ||
                body.read_bytes(static_cast<std::size_t>(length), bytes) != BinaryError::none) {
                return DocumentError{Code::truncated_input, offset, std::nullopt};
            }
            const auto change = pending.extract(id);
            if (change.empty()) {
                values.push_back({id, bytes});
            } else if (change.mapped()->replacement) {
                values.push_back({id, *change.mapped()->replacement});
            }
        }
        for (const auto& change : changes) {
            if (pending.contains(change.id) && change.replacement) {
                values.push_back({change.id, *change.replacement});
            }
        }
        if (values.size() > limits.max_fields) {
            return DocumentError{Code::resource_limit, info.header_bytes, std::nullopt};
        }
        const MetadataWidths widths{info.id_width, info.type_width, info.length_width, info.ref_width, info.offset_width};
        return encode_fields(std::span<const FieldDefinition>(registry), std::span<const FieldInput>(values),
                             reader.features(), reader.version().minor, max_output_bytes, widths,
                             FieldValidation::standalone, limits.context);
    });
}

DocumentResult<WidthPlanOutcome> plan_standard_fields_widths(
    std::span<const std::byte> source,
    std::span<const FieldDefinition> declarations,
    std::span<const FieldRename> renames,
    std::span<const FieldMutation> changes,
    WidthGrowthPolicy policy,
    std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<WidthPlanOutcome> {
        auto planned = detail::plan_standard_fields_edit(
            source, declarations, renames, changes, policy, max_output_bytes, std::move(limits));
        if (const auto* err = std::get_if<DocumentError>(&planned)) {
            return *err;
        }
        return std::move(std::get<detail::PlannedStandardEdit>(planned).outcome);
    });
}

DocumentResult<std::vector<std::byte>> detail::apply_planned_standard_edit(
    detail::PlannedStandardEdit& edit, std::size_t max_output_bytes, const ReadLimits& limits,
    std::span<const std::uint64_t> replace_path,
    std::span<const std::byte> replacement_payload, OperationContext::AllocationLease* output_lease) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        using Code = DocumentErrorCode;
        detail::context_checkpoint(limits.context);
        if (edit.outcome.action == WidthPlanAction::reject) {
            return *edit.outcome.reason;
        }
        const auto& reader = *edit.reader;
        if (edit.outcome.action == WidthPlanAction::unchanged && replace_path.empty()) {
            return encode_fields(std::span<const FieldDefinition>(edit.registry),
                                 std::span<const FieldInput>(edit.values),
                                 reader.features(), edit.minor, max_output_bytes,
                                 edit.outcome.current_widths, FieldValidation::standalone,
                                 limits.context, output_lease);
        }
        const auto widths = edit.outcome.planned_widths;
        const auto charge = sizeof(FieldInput) + sizeof(std::vector<std::byte>);
        if (edit.values.size() > max_output_bytes / charge) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        OperationContext::AllocationLease staging_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(
                limits.context, edit.values.size() * charge);
            detail::require_status(status);
            staging_lease = std::move(acquired);
        }
        auto remaining = max_output_bytes - edit.values.size() * charge;
        std::vector<std::vector<std::byte>> payloads;
        std::vector<FieldInput> fields;
        payloads.reserve(edit.values.size());
        fields.reserve(edit.values.size());
        for (const auto& field : edit.values) {
            detail::context_checkpoint(limits.context);
            const auto sub_path = (!replace_path.empty() && field.id == replace_path.front())
                                      ? replace_path.subspan(1)
                                      : std::span<const std::uint64_t>{};
            detail::ValueReencoder engine(reader, widths, std::min(remaining, limits.max_value_bytes),
                                          limits.max_value_depth, limits.context);
            auto result = engine.encode_raw(edit.type_by_id.at(field.id), field.bytes,
                                            sub_path, replacement_payload, &edit.type_by_id);
            if (const auto* error = std::get_if<DocumentError>(&result)) {
                return DocumentError{error->code, 0,
                                     error->field_id ? error->field_id : std::optional{field.id}};
            }
            const auto& saved = payloads.emplace_back(std::get<std::vector<std::byte>>(std::move(result)));
            if (saved.capacity() > remaining) {
                return DocumentError{Code::resource_limit, 0, field.id};
            }
            if (limits.context) {
                detail::require_status(staging_lease.add(saved.capacity()));
            }
            remaining -= saved.capacity();
            fields.push_back({field.id, saved});
        }
        return encode_fields(std::span<const FieldDefinition>(edit.registry),
                             std::span<const FieldInput>(fields),
                             reader.features(), edit.minor, max_output_bytes, widths,
                             FieldValidation::standalone, limits.context, output_lease);
    });
}

DocumentResult<std::vector<std::byte>> mutate_standard_fields(
    std::span<const std::byte> source, std::span<const FieldMutation> changes,
    WidthGrowthPolicy policy, std::size_t max_output_bytes, ReadLimits limits) {
    return edit_standard_fields(source, {}, {}, changes, policy, max_output_bytes, std::move(limits));
}

DocumentResult<std::vector<std::byte>> edit_standard_fields(
    std::span<const std::byte> source, std::span<const FieldDefinition> declarations,
    std::span<const FieldRename> renames, std::span<const FieldMutation> changes,
    WidthGrowthPolicy policy, std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        detail::context_checkpoint(limits.context);
        if (policy == WidthGrowthPolicy::reject) {
            return edit_standard_fields(source, declarations, renames, changes, max_output_bytes, std::move(limits));
        }
        auto planned = detail::plan_standard_fields_edit(
            source, declarations, renames, changes, policy, max_output_bytes, limits);
        if (const auto* err = std::get_if<DocumentError>(&planned)) {
            return *err;
        }
        return detail::apply_planned_standard_edit(
            std::get<detail::PlannedStandardEdit>(planned), max_output_bytes, limits);
    });
}

namespace {

struct RecordMember {
    std::size_t length_offset;
    std::span<const std::byte> payload;
};

// RECORD framing was validated when the root value was loaded. Keep the
// member's encoded bytes so that dynamic tags and other siblings survive.
std::optional<RecordMember> find_record_member(std::span<const std::byte> record,
    std::uint64_t id, std::size_t id_width, std::size_t length_width) {
    BinaryReader input(record);
    std::uint64_t count = 0;
    if (input.read_uint_le(length_width, count) != BinaryError::none) {
        return std::nullopt;
    }
    for (std::uint64_t i = 0; i < count; ++i) {
        std::uint64_t key = 0;
        if (input.read_uint_le(id_width, key) != BinaryError::none) {
            return std::nullopt;
        }
        const auto length_offset = input.position();
        std::uint64_t length = 0;
        std::span<const std::byte> payload;
        if (input.read_uint_le(length_width, length) != BinaryError::none ||
            length > record.size() || input.read_bytes(static_cast<std::size_t>(length), payload) != BinaryError::none) {
            return std::nullopt;
        }
        if (key == id) {
            return RecordMember{length_offset, payload};
        }
    }
    return std::nullopt;
}

}  // namespace

DocumentResult<std::vector<std::byte>> replace_standard_record_field(
    std::span<const std::byte> source, std::span<const std::uint64_t> path,
    std::span<const std::byte> replacement, std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        using Code = DocumentErrorCode;
        detail::context_checkpoint(limits.context);
        if (path.size() < 2) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        if (path.size() - 1 > std::min<std::size_t>(limits.max_value_depth, 256) ||
            replacement.size() > limits.max_value_bytes) {
            return DocumentError{Code::resource_limit, 0, path.back()};
        }
        const auto opened = DocumentReader::open_memory(source, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        const auto& reader = std::get<DocumentReader>(opened);
        if (reader.profile() != Profile::standard || reader.root_kind() != RootKind::fields) {
            return DocumentError{Code::unsupported_feature, 13, std::nullopt};
        }
        const auto read = reader.field(path.front());
        if (const auto* error = std::get_if<DocumentError>(&read)) {
            return *error;
        }
        const auto& root = std::get<std::optional<FieldValue>>(read);
        if (!root || root->type != ValueType::record) {
            return DocumentError{Code::invalid_structure, 0, path.front()};
        }
        const auto info = reader.info();
        const auto record_type = static_cast<unsigned>(ValueType::record);
        const auto dynamic_type = static_cast<unsigned>(ValueType::dynamic);
        const bool dynamic_root = reader.field_definition(path.front())->type_id == dynamic_type;
        const std::span<const std::byte> original(root->bytes);
        auto current = original;
        std::vector<RecordMember> members;
        members.reserve(path.size() - 1);
        for (std::size_t level = 1; level < path.size(); ++level) {
            detail::context_checkpoint(limits.context);
            const auto id = path[level];
            auto member = find_record_member(current, id, info.id_width, info.length_width);
            if (!member) {
                return DocumentError{Code::invalid_structure, 0, id};
            }
            member->length_offset += static_cast<std::size_t>(current.data() - original.data());
            members.push_back(*member);
            current = member->payload;
            if (level == path.size() - 1) {
                break;
            }
            auto type = reader.field_definition(id)->type_id;
            if (type == dynamic_type) {
                BinaryReader tag(current);
                if (tag.read_uint_le(info.type_width, type) != BinaryError::none) {
                    return DocumentError{Code::invalid_structure, 0, id};
                }
                current = current.subspan(info.type_width);
            }
            if (type != record_type) {
                return DocumentError{Code::invalid_structure, 0, id};
            }
        }

        const auto leaf = members.back().payload;
        const auto prefix_bytes = dynamic_root ? info.type_width : 0;
        const auto retained = original.size() - leaf.size();
        const auto cap = std::min(max_output_bytes, limits.max_value_bytes);
        if (prefix_bytes > cap || retained > cap - prefix_bytes ||
            replacement.size() > cap - prefix_bytes - retained) {
            return DocumentError{Code::resource_limit, 0, path.back()};
        }
        const auto new_size = prefix_bytes + retained + replacement.size();
        if (min_uint_width(new_size) > info.length_width) {
            return DocumentError{Code::invalid_width, 0, path.front()};
        }
        std::vector<std::byte> updated;
        if (new_size > updated.max_size()) {
            return DocumentError{Code::resource_limit, 0, path.front()};
        }
        OperationContext::AllocationLease alloc_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, new_size);
            detail::require_status(status);
            alloc_lease = std::move(acquired);
        }
        updated.resize(new_size);
        BinaryWriter output(updated);
        if (dynamic_root && output.write_uint_le(info.type_width, record_type) != BinaryError::none) {
            return DocumentError{Code::invalid_width, 0, path.front()};
        }
        std::size_t cursor = 0;
        for (const auto& member : members) {
            const auto length = member.payload.size() - leaf.size() + replacement.size();
            if (output.write_bytes(original.subspan(cursor, member.length_offset - cursor)) != BinaryError::none ||
                output.write_uint_le(info.length_width, length) != BinaryError::none) {
                return DocumentError{Code::invalid_width, member.length_offset, path.back()};
            }
            cursor = member.length_offset + info.length_width;
        }
        if (output.write_bytes(replacement) != BinaryError::none ||
            output.write_bytes(original.subspan(cursor + leaf.size())) != BinaryError::none) {
            return DocumentError{Code::resource_limit, cursor, path.back()};
        }
        const std::array change{FieldMutation{path.front(), std::span<const std::byte>(updated)}};
        return mutate_standard_fields(source, change, max_output_bytes, std::move(limits));
    });
}

DocumentResult<std::vector<std::byte>> replace_standard_record_field(
    std::span<const std::byte> source, std::span<const std::uint64_t> path,
    std::span<const std::byte> replacement, WidthGrowthPolicy policy,
    std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        detail::context_checkpoint(limits.context);
        if (policy == WidthGrowthPolicy::reject) {
            return replace_standard_record_field(source, path, replacement, max_output_bytes, std::move(limits));
        }
        auto planned = detail::plan_standard_fields_edit(
            source, {}, {}, {}, policy, max_output_bytes, limits, path, replacement);
        if (const auto* err = std::get_if<DocumentError>(&planned)) {
            return *err;
        }
        auto& edit = std::get<detail::PlannedStandardEdit>(planned);
        if (edit.outcome.action == WidthPlanAction::reject) {
            return *edit.outcome.reason;
        }
        if (edit.outcome.action == WidthPlanAction::unchanged) {
            return replace_standard_record_field(source, path, replacement, max_output_bytes, std::move(limits));
        }
        return detail::apply_planned_standard_edit(edit, max_output_bytes, limits, path, replacement);
    });
}

namespace {

struct MutableNode;

struct MutableRecordEntry {
    std::uint64_t id = 0;
    std::unique_ptr<MutableNode> value;
};

struct MutableMapPair {
    std::unique_ptr<MutableNode> key;
    std::unique_ptr<MutableNode> value;
};

struct MutableNode {
    std::uint64_t raw_type = 0;
    ValueType resolved_type = ValueType::null;
    std::vector<std::byte> scalar_bytes{};
    std::vector<std::byte> decimal_coeff{};
    std::vector<std::byte> decimal_exp{};
    std::uint64_t ref_id = 0;
    std::vector<MutableRecordEntry> record_fields{};
    std::vector<std::unique_ptr<MutableNode>> items{};
    std::vector<MutableMapPair> map_entries{};
    std::unique_ptr<MutableNode> inner{};
};

struct NestedAstContext {
    const DocumentReader& reader;
    DocumentInfo info{};
    const ReadLimits& limits;
    std::size_t cap_depth = 0;
    OperationContext::AllocationLease* lease = nullptr;
    std::uint64_t total_nodes = 0;

    void checkpoint_step(std::uint64_t offset = 0) {
        detail::context_checkpoint(limits.context, offset);
        if (limits.context) {
            detail::require_status(limits.context->charge_work(1), offset);
            detail::require_status(limits.context->charge_nodes(1), offset);
        }
        ++total_nodes;
    }

    void charge_mem(std::size_t bytes) {
        if (lease && limits.context && bytes > 0) {
            detail::require_status(lease->add(bytes));
        }
    }
};

[[nodiscard]] bool is_composite_base(ValueType type) noexcept {
    return type == ValueType::record || type == ValueType::list || type == ValueType::tuple ||
           type == ValueType::set || type == ValueType::map || type == ValueType::union_value;
}

[[nodiscard]] bool is_map_set_key_scalar(std::uint64_t raw_type) noexcept {
    if (raw_type > 0xff) {
        return false;
    }
    const auto logical = static_cast<ValueType>(raw_type);
    return logical == ValueType::null || logical == ValueType::boolean ||
           logical == ValueType::integer || logical == ValueType::unsigned_integer ||
           logical == ValueType::string || logical == ValueType::bytes ||
           logical == ValueType::timestamp || logical == ValueType::duration;
}

[[nodiscard]] ValueType resolve_checked_type(const DocumentReader& reader, std::uint64_t raw_type,
                                             std::optional<std::uint64_t> field_id = std::nullopt) {
    using Code = DocumentErrorCode;
    const bool minor_0 = reader.version().minor == 0;
    if (raw_type > 0xff) {
        const auto* custom = reader.type_definition(raw_type);
        if (!custom || minor_0 || is_composite_base(custom->base)) {
            throw DocumentError{Code::unsupported_feature, 0, field_id};
        }
        return custom->base;
    }
    const auto type = static_cast<ValueType>(raw_type);
    switch (type) {
        case ValueType::null:
        case ValueType::boolean:
        case ValueType::integer:
        case ValueType::unsigned_integer:
        case ValueType::string:
        case ValueType::bytes:
        case ValueType::reference:
            return type;
        case ValueType::floating:
        case ValueType::decimal:
        case ValueType::timestamp:
        case ValueType::duration:
        case ValueType::record:
        case ValueType::list:
        case ValueType::tuple:
        case ValueType::set:
        case ValueType::map:
        case ValueType::union_value:
        case ValueType::opaque:
        case ValueType::dynamic:
            if (minor_0) {
                throw DocumentError{Code::unsupported_feature, 0, field_id};
            }
            return type;
    }
    throw DocumentError{Code::unsupported_feature, 0, field_id};
}

[[nodiscard]] std::uint64_t resolve_field_name_id(const DocumentReader& reader, std::string_view name) {
    std::optional<std::uint64_t> found;
    for (const auto& def : reader.field_registry()) {
        if (def.name == name) {
            if (found) {
                throw DocumentError{DocumentErrorCode::invalid_structure, 0, std::nullopt};
            }
            found = def.id;
        }
    }
    if (!found) {
        throw DocumentError{DocumentErrorCode::invalid_structure, 0, std::nullopt};
    }
    return *found;
}

[[nodiscard]] std::uint64_t read_u_le(BinaryReader& cursor, std::size_t width,
                                      DocumentErrorCode error_code = DocumentErrorCode::truncated_input) {
    std::uint64_t v = 0;
    if (cursor.read_uint_le(width, v) != BinaryError::none) {
        throw DocumentError{error_code, 0, std::nullopt};
    }
    return v;
}

std::vector<std::byte> canonical_mutable(const MutableNode& node, const DocumentReader& reader,
                                         const ReadLimits& limits, std::size_t depth = 0);

std::vector<std::byte> canonical_mutable(const MutableNode& node, const DocumentReader& reader,
                                         const ReadLimits& limits, std::size_t depth) {
    using Code = DocumentErrorCode;
    detail::context_checkpoint(limits.context);
    if (limits.context) {
        detail::require_status(limits.context->check_recursion(depth));
        detail::require_status(limits.context->charge_work(1));
    }
    if (depth > std::min<std::size_t>(limits.max_value_depth, 256)) {
        throw DocumentError{Code::resource_limit, 0, std::nullopt};
    }
    if (node.resolved_type == ValueType::dynamic) {
        if (!node.inner) {
            throw DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        return canonical_mutable(*node.inner, reader, limits, depth);
    }

    if (!is_composite_base(node.resolved_type)) {
        std::vector<std::byte> scratch;
        std::span<const std::byte> leaf_bytes(node.scalar_bytes);
        if (node.resolved_type == ValueType::decimal) {
            const auto lw = reader.info().length_width;
            scratch.resize(lw * 2 + node.decimal_coeff.size() + node.decimal_exp.size());
            BinaryWriter w(scratch);
            if (w.write_uint_le(lw, node.decimal_coeff.size()) != BinaryError::none ||
                w.write_bytes(node.decimal_coeff) != BinaryError::none ||
                w.write_uint_le(lw, node.decimal_exp.size()) != BinaryError::none ||
                w.write_bytes(node.decimal_exp) != BinaryError::none) {
                throw DocumentError{Code::invalid_width, 0, std::nullopt};
            }
            leaf_bytes = scratch;
        }
        const auto res = reader.canonical_bytes(
            FieldValue{static_cast<ValueType>(node.raw_type),
                       {leaf_bytes.begin(), leaf_bytes.end()}});
        if (const auto* err = std::get_if<DocumentError>(&res)) {
            throw *err;
        }
        return std::get<std::vector<std::byte>>(res);
    }

    // Build the comparison frame in place. Count the header and all
    // children, including the ones held aside for canonical sorting.
    std::vector<std::byte> body;
    const auto cap = std::min<std::uint64_t>({limits.max_value_bytes, limits.max_canonical_work,
                                               body.max_size()});
    std::size_t planned = 0;
    const auto account = [&](std::size_t bytes) {
        if (bytes > cap - planned) {
            throw DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        if (limits.context) {
            detail::require_status(limits.context->charge_work(bytes));
            detail::require_status(limits.context->charge_materialized(bytes));
        }
        planned += bytes;
    };
    constexpr std::size_t header = 9;
    account(header + 8);  // type, body length and child count
    body.resize(header);
    const auto append_u64 = [&](std::uint64_t val) {
        const auto pos = body.size();
        body.resize(pos + 8);
        BinaryWriter w(std::span{body}.subspan(pos, 8));
        if (w.write_uint_le(8, val) != BinaryError::none) {
            throw DocumentError{Code::invalid_width, 0, std::nullopt};
        }
    };
    // Check a lower bound before reserving scratch space for sorted children.
    const auto check_count = [&](std::size_t count, std::size_t minimum) {
        if (count > (cap - planned) / minimum) {
            throw DocumentError{Code::resource_limit, 0, std::nullopt};
        }
    };
    const auto child = [&](const MutableNode& value) {
        auto encoded = canonical_mutable(value, reader, limits, depth + 1);
        account(encoded.size());
        return encoded;
    };
    switch (node.resolved_type) {
        case ValueType::record: {
            struct Item {
                std::uint64_t id;
                std::vector<std::byte> bytes;
            };
            std::vector<Item> items;
            check_count(node.record_fields.size(), 8 + header);
            items.reserve(node.record_fields.size());
            for (const auto& entry : node.record_fields) {
                account(8);
                items.push_back({entry.id, child(*entry.value)});
            }
            std::ranges::sort(items, {}, &Item::id);
            append_u64(items.size());
            for (const auto& item : items) {
                append_u64(item.id);
                body.insert(body.end(), item.bytes.begin(), item.bytes.end());
            }
            break;
        }
        case ValueType::list:
        case ValueType::tuple: {
            append_u64(node.items.size());
            for (const auto& item : node.items) {
                auto enc = child(*item);
                body.insert(body.end(), enc.begin(), enc.end());
            }
            break;
        }
        case ValueType::set: {
            std::vector<std::vector<std::byte>> encoded;
            check_count(node.items.size(), header);
            encoded.reserve(node.items.size());
            for (const auto& item : node.items) {
                encoded.push_back(child(*item));
            }
            std::ranges::sort(encoded, [](const auto& a, const auto& b) {
                return std::ranges::lexicographical_compare(a, b);
            });
            for (std::size_t i = 1; i < encoded.size(); ++i) {
                if (encoded[i] == encoded[i - 1]) {
                    throw DocumentError{Code::invalid_structure, 0, std::nullopt};
                }
            }
            append_u64(encoded.size());
            for (const auto& item : encoded) {
                body.insert(body.end(), item.begin(), item.end());
            }
            break;
        }
        case ValueType::map: {
            struct Pair {
                std::vector<std::byte> key;
                std::vector<std::byte> value;
            };
            std::vector<Pair> pairs;
            check_count(node.map_entries.size(), 2 * header);
            pairs.reserve(node.map_entries.size());
            for (const auto& entry : node.map_entries) {
                pairs.push_back({
                    child(*entry.key),
                    child(*entry.value),
                });
            }
            std::ranges::sort(pairs, [](const auto& a, const auto& b) {
                return std::ranges::lexicographical_compare(a.key, b.key);
            });
            for (std::size_t i = 1; i < pairs.size(); ++i) {
                if (pairs[i].key == pairs[i - 1].key) {
                    throw DocumentError{Code::invalid_structure, 0, std::nullopt};
                }
            }
            append_u64(pairs.size());
            for (const auto& pair : pairs) {
                body.insert(body.end(), pair.key.begin(), pair.key.end());
                body.insert(body.end(), pair.value.begin(), pair.value.end());
            }
            break;
        }
        case ValueType::union_value: {
            if (!node.inner) {
                throw DocumentError{Code::invalid_structure, 0, std::nullopt};
            }
            append_u64(1);
            auto enc = child(*node.inner);
            body.insert(body.end(), enc.begin(), enc.end());
            break;
        }
        default:
            throw DocumentError{Code::unsupported_feature, 0, std::nullopt};
    }

    BinaryWriter prefix(std::span{body}.first(header));
    if (prefix.write_uint_le(1, static_cast<std::uint64_t>(node.resolved_type)) != BinaryError::none ||
        prefix.write_uint_le(8, body.size() - header) != BinaryError::none) {
        throw DocumentError{Code::invalid_width, 0, std::nullopt};
    }
    return body;
}

std::unique_ptr<MutableNode> parse_mutable_node(
    NestedAstContext& ctx, std::uint64_t raw_type, std::span<const std::byte> bytes,
    std::size_t depth, std::optional<std::uint64_t> field_id = std::nullopt);

std::unique_ptr<MutableNode> parse_mutable_node(
    NestedAstContext& ctx, std::uint64_t raw_type, std::span<const std::byte> bytes,
    std::size_t depth, std::optional<std::uint64_t> field_id) {
    using Code = DocumentErrorCode;
    ctx.checkpoint_step(0);
    if (ctx.limits.context) {
        detail::require_status(ctx.limits.context->check_recursion(depth));
    }
    if (bytes.size() > ctx.limits.max_value_bytes) {
        throw DocumentError{Code::resource_limit, 0, field_id};
    }
    const auto resolved = resolve_checked_type(ctx.reader, raw_type, field_id);
    ctx.charge_mem(sizeof(MutableNode));
    auto node = std::make_unique<MutableNode>();
    node->raw_type = raw_type;
    node->resolved_type = resolved;

    if (resolved == ValueType::dynamic) {
        BinaryReader cursor(bytes);
        const auto actual = read_u_le(cursor, ctx.info.type_width, Code::invalid_structure);
        if (actual == static_cast<std::uint64_t>(ValueType::dynamic)) {
            throw DocumentError{Code::invalid_structure, 0, field_id};
        }
        node->inner = parse_mutable_node(ctx, actual, bytes.subspan(cursor.position()), depth, field_id);
        return node;
    }

    if (is_composite_base(resolved)) {
        if (depth >= ctx.cap_depth) {
            throw DocumentError{Code::resource_limit, 0, field_id};
        }
        BinaryReader cursor(bytes);
        if (resolved == ValueType::union_value) {
            const auto inner_raw = read_u_le(cursor, ctx.info.type_width, Code::truncated_input);
            const auto inner_len = read_u_le(cursor, ctx.info.length_width, Code::truncated_input);
            std::size_t inner_size = 0;
            std::span<const std::byte> inner_bytes;
            if (narrow_to_size(inner_len, inner_size) != BinaryError::none ||
                cursor.read_bytes(inner_size, inner_bytes) != BinaryError::none ||
                !cursor.at_end()) {
                throw DocumentError{Code::invalid_structure, 0, field_id};
            }
            node->inner = parse_mutable_node(ctx, inner_raw, inner_bytes, depth + 1, field_id);
            return node;
        }
        const auto count = read_u_le(cursor, ctx.info.length_width, Code::truncated_input);
        const auto min_entry = resolved == ValueType::record
                                   ? (ctx.info.id_width + ctx.info.length_width)
                                   : resolved == ValueType::map
                                         ? 2 * (ctx.info.type_width + ctx.info.length_width)
                                         : (ctx.info.type_width + ctx.info.length_width);
        if (resolved == ValueType::map) {
            if (count > ctx.limits.max_fields / 2) {
                throw DocumentError{Code::resource_limit, 0, field_id};
            }
        } else if (count > ctx.limits.max_fields) {
            throw DocumentError{Code::resource_limit, 0, field_id};
        }
        if (count > (bytes.size() - cursor.position()) / min_entry) {
            throw DocumentError{Code::truncated_input, 0, field_id};
        }
        if (resolved == ValueType::record) {
            std::unordered_set<std::uint64_t> seen_ids;
            ctx.charge_mem(static_cast<std::size_t>(count) * sizeof(MutableRecordEntry));
            node->record_fields.reserve(static_cast<std::size_t>(count));
            for (std::uint64_t i = 0; i < count; ++i) {
                const auto member_id = read_u_le(cursor, ctx.info.id_width, Code::truncated_input);
                const auto* def = ctx.reader.field_definition(member_id);
                if (!def || !seen_ids.insert(member_id).second) {
                    throw DocumentError{Code::invalid_structure, 0, member_id};
                }
                const auto member_len = read_u_le(cursor, ctx.info.length_width, Code::truncated_input);
                std::size_t member_size = 0;
                std::span<const std::byte> member_bytes;
                if (narrow_to_size(member_len, member_size) != BinaryError::none ||
                    cursor.read_bytes(member_size, member_bytes) != BinaryError::none) {
                    throw DocumentError{Code::truncated_input, 0, member_id};
                }
                node->record_fields.push_back(MutableRecordEntry{
                    member_id,
                    parse_mutable_node(ctx, def->type_id, member_bytes, depth + 1, member_id),
                });
            }
        } else if (resolved == ValueType::map) {
            std::vector<std::vector<std::byte>> seen_keys;
            seen_keys.reserve(static_cast<std::size_t>(count));
            ctx.charge_mem(static_cast<std::size_t>(count) * sizeof(MutableMapPair));
            node->map_entries.reserve(static_cast<std::size_t>(count));
            for (std::uint64_t i = 0; i < count; ++i) {
                const auto key_raw = read_u_le(cursor, ctx.info.type_width, Code::truncated_input);
                const auto key_len = read_u_le(cursor, ctx.info.length_width, Code::truncated_input);
                std::size_t key_size = 0;
                std::span<const std::byte> key_bytes;
                if (narrow_to_size(key_len, key_size) != BinaryError::none ||
                    cursor.read_bytes(key_size, key_bytes) != BinaryError::none) {
                    throw DocumentError{Code::truncated_input, 0, field_id};
                }
                if (!is_map_set_key_scalar(key_raw)) {
                    throw DocumentError{Code::unsupported_feature, 0, field_id};
                }
                auto key_node = parse_mutable_node(ctx, key_raw, key_bytes, depth + 1, field_id);
                auto can_key = canonical_mutable(*key_node, ctx.reader, ctx.limits, depth + 1);
                if (std::ranges::find(seen_keys, can_key) != seen_keys.end()) {
                    throw DocumentError{Code::invalid_structure, 0, field_id};
                }
                seen_keys.push_back(std::move(can_key));

                const auto val_raw = read_u_le(cursor, ctx.info.type_width, Code::truncated_input);
                const auto val_len = read_u_le(cursor, ctx.info.length_width, Code::truncated_input);
                std::size_t val_size = 0;
                std::span<const std::byte> val_bytes;
                if (narrow_to_size(val_len, val_size) != BinaryError::none ||
                    cursor.read_bytes(val_size, val_bytes) != BinaryError::none) {
                    throw DocumentError{Code::truncated_input, 0, field_id};
                }
                auto val_node = parse_mutable_node(ctx, val_raw, val_bytes, depth + 1, field_id);
                node->map_entries.push_back(MutableMapPair{std::move(key_node), std::move(val_node)});
            }
        } else {
            std::vector<std::vector<std::byte>> seen_set;
            if (resolved == ValueType::set) {
                seen_set.reserve(static_cast<std::size_t>(count));
            }
            ctx.charge_mem(static_cast<std::size_t>(count) * sizeof(std::unique_ptr<MutableNode>));
            node->items.reserve(static_cast<std::size_t>(count));
            for (std::uint64_t i = 0; i < count; ++i) {
                const auto item_raw = read_u_le(cursor, ctx.info.type_width, Code::truncated_input);
                const auto item_len = read_u_le(cursor, ctx.info.length_width, Code::truncated_input);
                std::size_t item_size = 0;
                std::span<const std::byte> item_bytes;
                if (narrow_to_size(item_len, item_size) != BinaryError::none ||
                    cursor.read_bytes(item_size, item_bytes) != BinaryError::none) {
                    throw DocumentError{Code::truncated_input, 0, field_id};
                }
                if (resolved == ValueType::set && !is_map_set_key_scalar(item_raw)) {
                    throw DocumentError{Code::unsupported_feature, 0, field_id};
                }
                auto item_node = parse_mutable_node(ctx, item_raw, item_bytes, depth + 1, field_id);
                if (resolved == ValueType::set) {
                    auto can_item = canonical_mutable(*item_node, ctx.reader, ctx.limits, depth + 1);
                    if (std::ranges::find(seen_set, can_item) != seen_set.end()) {
                        throw DocumentError{Code::invalid_structure, 0, field_id};
                    }
                    seen_set.push_back(std::move(can_item));
                }
                node->items.push_back(std::move(item_node));
            }
        }
        if (!cursor.at_end()) {
            throw DocumentError{Code::invalid_structure, 0, field_id};
        }
        return node;
    }

    switch (resolved) {
        case ValueType::null:
            if (!bytes.empty()) {
                throw DocumentError{Code::invalid_structure, 0, field_id};
            }
            break;
        case ValueType::boolean:
            if (bytes.size() != 1 || bytes.front() > std::byte{1}) {
                throw DocumentError{Code::invalid_structure, 0, field_id};
            }
            break;
        case ValueType::integer:
        case ValueType::unsigned_integer:
        case ValueType::timestamp:
        case ValueType::duration:
            if (bytes.empty()) {
                throw DocumentError{Code::invalid_structure, 0, field_id};
            }
            break;
        case ValueType::floating:
            if (bytes.size() != 4 && bytes.size() != 8) {
                throw DocumentError{Code::invalid_structure, 0, field_id};
            }
            break;
        case ValueType::string: {
            const auto check_utf8 = ctx.reader.canonical_bytes(
                FieldValue{ValueType::string, {bytes.begin(), bytes.end()}});
            if (const auto* err = std::get_if<DocumentError>(&check_utf8)) {
                throw DocumentError{err->code, err->offset, field_id};
            }
            break;
        }
        case ValueType::bytes:
        case ValueType::opaque:
            break;
        case ValueType::reference: {
            if (bytes.size() != ctx.info.ref_width) {
                throw DocumentError{Code::invalid_structure, 0, field_id};
            }
            BinaryReader cursor(bytes);
            node->ref_id = read_u_le(cursor, ctx.info.ref_width, Code::invalid_structure);
            return node;
        }
        case ValueType::decimal: {
            const auto check_dec = ctx.reader.canonical_bytes(
                FieldValue{ValueType::decimal, {bytes.begin(), bytes.end()}});
            if (const auto* err = std::get_if<DocumentError>(&check_dec)) {
                throw DocumentError{err->code, err->offset, field_id};
            }
            BinaryReader cursor(bytes);
            const auto clen = read_u_le(cursor, ctx.info.length_width, Code::truncated_input);
            std::size_t csize = 0;
            std::span<const std::byte> cspan;
            if (narrow_to_size(clen, csize) != BinaryError::none ||
                cursor.read_bytes(csize, cspan) != BinaryError::none) {
                throw DocumentError{Code::truncated_input, 0, field_id};
            }
            const auto elen = read_u_le(cursor, ctx.info.length_width, Code::truncated_input);
            std::size_t esize = 0;
            std::span<const std::byte> espan;
            if (narrow_to_size(elen, esize) != BinaryError::none ||
                cursor.read_bytes(esize, espan) != BinaryError::none ||
                !cursor.at_end()) {
                throw DocumentError{Code::invalid_structure, 0, field_id};
            }
            ctx.charge_mem(cspan.size() + espan.size());
            node->decimal_coeff.assign(cspan.begin(), cspan.end());
            node->decimal_exp.assign(espan.begin(), espan.end());
            return node;
        }
        default:
            throw DocumentError{Code::unsupported_feature, 0, field_id};
    }

    ctx.charge_mem(bytes.size());
    node->scalar_bytes.assign(bytes.begin(), bytes.end());
    return node;
}

[[nodiscard]] std::unique_ptr<MutableNode> parse_typed_input_opt(
    NestedAstContext& ctx, TypedValueInput input,
    bool has_expected_slot, std::uint64_t expected_slot_type,
    std::optional<std::uint64_t> field_id = std::nullopt) {
    using Code = DocumentErrorCode;
    const auto input_raw = static_cast<std::uint64_t>(input.type);
    if (has_expected_slot) {
        if (expected_slot_type == static_cast<std::uint64_t>(ValueType::dynamic)) {
            if (input_raw == static_cast<std::uint64_t>(ValueType::dynamic)) {
                return parse_mutable_node(ctx, input_raw, input.bytes, 0, field_id);
            }
            if (ctx.reader.version().minor == 0) {
                throw DocumentError{Code::unsupported_feature, 0, field_id};
            }
            auto inner = parse_mutable_node(ctx, input_raw, input.bytes, 0, field_id);
            ctx.charge_mem(sizeof(MutableNode));
            auto wrapper = std::make_unique<MutableNode>();
            wrapper->raw_type = static_cast<std::uint64_t>(ValueType::dynamic);
            wrapper->resolved_type = ValueType::dynamic;
            wrapper->inner = std::move(inner);
            return wrapper;
        }
        if (input_raw != expected_slot_type) {
            throw DocumentError{Code::invalid_structure, 0, field_id};
        }
    }
    return parse_mutable_node(ctx, input_raw, input.bytes, 0, field_id);
}

[[nodiscard]] std::unique_ptr<MutableNode> parse_typed_input(
    NestedAstContext& ctx, TypedValueInput input,
    std::optional<std::uint64_t> expected_slot_type = std::nullopt,
    std::optional<std::uint64_t> field_id = std::nullopt) {
    return expected_slot_type
               ? parse_typed_input_opt(ctx, input, true, *expected_slot_type, field_id)
               : parse_typed_input_opt(ctx, input, false, 0, field_id);
}

// The editor keeps decimal parts separate until the final LEN width is known.
// Keep the result in that representation so a carry can widen a component.
void update_number(NestedAstContext& ctx, MutableNode& target, const NestedMutation& edit,
                   std::optional<std::uint64_t> field) {
    using Code = DocumentErrorCode;
    const auto type = target.resolved_type;
    if (target.raw_type != static_cast<std::uint64_t>(type) ||
        (type != ValueType::integer && type != ValueType::unsigned_integer && type != ValueType::decimal)) {
        throw DocumentError{Code::unsupported_feature, 0, field};
    }
    if (edit.value.type != type) {
        throw DocumentError{Code::constraint_violation, 0, field};
    }
    const auto operand = parse_typed_input(ctx, edit.value, std::nullopt, field);
    DecimalLimits limits;
    limits.integer.context = ctx.limits.context;
    const auto require_number = [&]<class Status>(Status status) {
        if (status == Status::none) return;
        const auto code = status == Status::cancelled ? Code::cancelled
                        : status == Status::resource_limit ? Code::resource_limit
                        : Code::constraint_violation;
        throw DocumentError{code, 0, field};
    };
    const auto integer = [&](std::span<const std::byte> bytes) {
        const auto kind = type == ValueType::unsigned_integer ? IntegerKind::unsigned_integer
                                                              : IntegerKind::signed_integer;
        Integer value;
        require_number(Integer::from_bytes(bytes, kind, value, limits.integer));
        return value;
    };
    const auto store = [&](const Integer& number, std::vector<std::byte>& bytes) {
        require_number(number.to_bytes(bytes, limits.integer));
        if (bytes.size() > ctx.limits.max_value_bytes) {
            throw DocumentError{Code::resource_limit, 0, field};
        }
        ctx.charge_mem(bytes.capacity());
    };
    const bool add = edit.kind == NestedMutationKind::add;
    if (type != ValueType::decimal) {
        const auto left = integer(target.scalar_bytes);
        const auto right = integer(operand->scalar_bytes);
        Integer result;
        require_number(left.apply(add ? IntegerOperation::add : IntegerOperation::subtract,
                                   right, result, limits.integer));
        store(result, target.scalar_bytes);
        return;
    }

    const auto decimal = [&](const MutableNode& node) {
        Decimal value;
        require_number(Decimal::from_parts(integer(node.decimal_coeff), integer(node.decimal_exp),
                                            value, limits));
        return value;
    };
    const auto left = decimal(target);
    const auto right = decimal(*operand);
    Decimal result;
    require_number(add ? left.add(right, result, limits) : left.subtract(right, result, limits));
    store(result.coefficient(), target.decimal_coeff);
    store(result.exponent(), target.decimal_exp);
    std::uint64_t size = 2u * ctx.info.length_width;
    if (!detail::checked_add_u64(size, target.decimal_coeff.size(), ctx.limits.max_value_bytes) ||
        !detail::checked_add_u64(size, target.decimal_exp.size(), ctx.limits.max_value_bytes)) {
        throw DocumentError{Code::resource_limit, 0, field};
    }
}

[[nodiscard]] std::uint64_t measure_mutable_node(
    const MutableNode& node, MetadataWidths target, std::size_t cap_depth,
    std::size_t depth, std::uint64_t budget, MetadataMaxima& maxima, bool& saw_opaque,
    const std::shared_ptr<OperationContext>& context) {
    using Code = DocumentErrorCode;
    detail::context_checkpoint(context);
    if (context) {
        detail::require_status(context->check_recursion(depth));
        detail::require_status(context->charge_work(1));
    }
    if (node.resolved_type == ValueType::dynamic) {
        if (!node.inner) {
            throw DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        maxima.max_type = std::max(maxima.max_type, node.inner->raw_type);
        if (budget < target.type) {
            throw DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        const auto inner_sz = measure_mutable_node(
            *node.inner, target, cap_depth, depth, budget - target.type, maxima, saw_opaque, context);
        std::uint64_t total = target.type;
        if (!detail::checked_add_u64(total, inner_sz, budget)) {
            throw DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        return total;
    }
    if (node.resolved_type == ValueType::decimal) {
        maxima.max_length = std::max<std::uint64_t>(
            maxima.max_length, std::max(node.decimal_coeff.size(), node.decimal_exp.size()));
        std::uint64_t total = 0;
        if (!detail::checked_add_u64(total, target.length, budget) ||
            !detail::checked_add_u64(total, node.decimal_coeff.size(), budget) ||
            !detail::checked_add_u64(total, target.length, budget) ||
            !detail::checked_add_u64(total, node.decimal_exp.size(), budget)) {
            throw DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        return total;
    }
    if (is_composite_base(node.resolved_type)) {
        if (depth >= cap_depth) {
            throw DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        std::uint64_t total = 0;
        if (node.resolved_type == ValueType::union_value) {
            if (!node.inner) {
                throw DocumentError{Code::invalid_structure, 0, std::nullopt};
            }
            maxima.max_type = std::max(maxima.max_type, node.inner->raw_type);
            const auto header_part = static_cast<std::uint64_t>(target.type) + target.length;
            if (!detail::checked_add_u64(total, header_part, budget)) {
                throw DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            const auto inner_sz = measure_mutable_node(
                *node.inner, target, cap_depth, depth + 1, budget - total, maxima, saw_opaque, context);
            maxima.max_length = std::max(maxima.max_length, inner_sz);
            if (!detail::checked_add_u64(total, inner_sz, budget)) {
                throw DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            return total;
        }
        if (node.resolved_type == ValueType::record) {
            maxima.max_count = std::max<std::uint64_t>(maxima.max_count, node.record_fields.size());
            if (!detail::checked_add_u64(total, target.length, budget)) {
                throw DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            for (const auto& entry : node.record_fields) {
                maxima.max_id = std::max(maxima.max_id, entry.id);
                const auto header_part = static_cast<std::uint64_t>(target.id) + target.length;
                if (!detail::checked_add_u64(total, header_part, budget)) {
                    throw DocumentError{Code::resource_limit, 0, entry.id};
                }
                const auto child_sz = measure_mutable_node(
                    *entry.value, target, cap_depth, depth + 1, budget - total, maxima, saw_opaque, context);
                maxima.max_length = std::max(maxima.max_length, child_sz);
                if (!detail::checked_add_u64(total, child_sz, budget)) {
                    throw DocumentError{Code::resource_limit, 0, entry.id};
                }
            }
            return total;
        }
        if (node.resolved_type == ValueType::map) {
            maxima.max_count = std::max<std::uint64_t>(maxima.max_count, node.map_entries.size());
            if (!detail::checked_add_u64(total, target.length, budget)) {
                throw DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            for (const auto& pair : node.map_entries) {
                for (const auto* part : {pair.key.get(), pair.value.get()}) {
                    maxima.max_type = std::max(maxima.max_type, part->raw_type);
                    const auto header_part = static_cast<std::uint64_t>(target.type) + target.length;
                    if (!detail::checked_add_u64(total, header_part, budget)) {
                        throw DocumentError{Code::resource_limit, 0, std::nullopt};
                    }
                    const auto child_sz = measure_mutable_node(
                        *part, target, cap_depth, depth + 1, budget - total, maxima, saw_opaque, context);
                    maxima.max_length = std::max(maxima.max_length, child_sz);
                    if (!detail::checked_add_u64(total, child_sz, budget)) {
                        throw DocumentError{Code::resource_limit, 0, std::nullopt};
                    }
                }
            }
            return total;
        }
        maxima.max_count = std::max<std::uint64_t>(maxima.max_count, node.items.size());
        if (!detail::checked_add_u64(total, target.length, budget)) {
            throw DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        for (const auto& item : node.items) {
            maxima.max_type = std::max(maxima.max_type, item->raw_type);
            const auto header_part = static_cast<std::uint64_t>(target.type) + target.length;
            if (!detail::checked_add_u64(total, header_part, budget)) {
                throw DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            const auto child_sz = measure_mutable_node(
                *item, target, cap_depth, depth + 1, budget - total, maxima, saw_opaque, context);
            maxima.max_length = std::max(maxima.max_length, child_sz);
            if (!detail::checked_add_u64(total, child_sz, budget)) {
                throw DocumentError{Code::resource_limit, 0, std::nullopt};
            }
        }
        return total;
    }
    if (node.resolved_type == ValueType::reference) {
        maxima.max_reference = std::max(maxima.max_reference, node.ref_id);
        if (target.reference > budget) {
            throw DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        return static_cast<std::uint64_t>(target.reference);
    }
    if (node.resolved_type == ValueType::opaque) {
        saw_opaque = true;
    }
    if (node.scalar_bytes.size() > budget) {
        throw DocumentError{Code::resource_limit, 0, std::nullopt};
    }
    return static_cast<std::uint64_t>(node.scalar_bytes.size());
}

void serialize_mutable_node(
    const MutableNode& node, MetadataWidths widths, std::vector<std::byte>& out,
    std::size_t budget, std::size_t depth, std::size_t cap_depth,
    const std::shared_ptr<OperationContext>& context,
    OperationContext::AllocationLease* lease) {
    using Code = DocumentErrorCode;
    detail::context_checkpoint(context, out.size());
    if (context) {
        detail::require_status(context->check_recursion(depth), out.size());
        detail::require_status(context->charge_work(1), out.size());
    }
    const auto alloc_bytes = [&](std::size_t n) -> std::span<std::byte> {
        const auto start = out.size();
        const auto max_sz = std::min(budget, out.max_size());
        if (n > max_sz - start) {
            throw DocumentError{Code::resource_limit, start, std::nullopt};
        }
        if (lease && context && n > 0) {
            detail::require_status(lease->add(n), start);
        }
        out.resize(start + n);
        return std::span{out}.subspan(start, n);
    };
    const auto put_u = [&](std::size_t w, std::uint64_t v) {
        BinaryWriter bw(alloc_bytes(w));
        if (bw.write_uint_le(w, v) != BinaryError::none) {
            throw DocumentError{Code::invalid_width, out.size(), std::nullopt};
        }
    };
    const auto emit_length_prefixed = [&](const MutableNode& child, std::size_t child_depth) {
        const auto len_pos = out.size();
        static_cast<void>(alloc_bytes(widths.length));
        const auto payload_start = out.size();
        serialize_mutable_node(child, widths, out, budget, child_depth, cap_depth, context, lease);
        const auto payload_len = out.size() - payload_start;
        BinaryWriter patch(std::span{out}.subspan(len_pos, widths.length));
        if (patch.write_uint_le(widths.length, payload_len) != BinaryError::none) {
            throw DocumentError{Code::invalid_width, len_pos, std::nullopt};
        }
    };

    if (node.resolved_type == ValueType::dynamic) {
        put_u(widths.type, node.inner->raw_type);
        serialize_mutable_node(*node.inner, widths, out, budget, depth, cap_depth, context, lease);
        return;
    }
    if (node.resolved_type == ValueType::decimal) {
        put_u(widths.length, node.decimal_coeff.size());
        std::ranges::copy(node.decimal_coeff, alloc_bytes(node.decimal_coeff.size()).begin());
        put_u(widths.length, node.decimal_exp.size());
        std::ranges::copy(node.decimal_exp, alloc_bytes(node.decimal_exp.size()).begin());
        return;
    }
    if (is_composite_base(node.resolved_type)) {
        if (depth >= cap_depth) {
            throw DocumentError{Code::resource_limit, out.size(), std::nullopt};
        }
        if (node.resolved_type == ValueType::union_value) {
            put_u(widths.type, node.inner->raw_type);
            emit_length_prefixed(*node.inner, depth + 1);
            return;
        }
        if (node.resolved_type == ValueType::record) {
            put_u(widths.length, node.record_fields.size());
            for (const auto& entry : node.record_fields) {
                put_u(widths.id, entry.id);
                emit_length_prefixed(*entry.value, depth + 1);
            }
            return;
        }
        if (node.resolved_type == ValueType::map) {
            put_u(widths.length, node.map_entries.size());
            for (const auto& pair : node.map_entries) {
                put_u(widths.type, pair.key->raw_type);
                emit_length_prefixed(*pair.key, depth + 1);
                put_u(widths.type, pair.value->raw_type);
                emit_length_prefixed(*pair.value, depth + 1);
            }
            return;
        }
        put_u(widths.length, node.items.size());
        for (const auto& item : node.items) {
            put_u(widths.type, item->raw_type);
            emit_length_prefixed(*item, depth + 1);
        }
        return;
    }
    if (node.resolved_type == ValueType::reference) {
        put_u(widths.reference, node.ref_id);
        return;
    }
    std::ranges::copy(node.scalar_bytes, alloc_bytes(node.scalar_bytes.size()).begin());
}

}  // namespace

DocumentResult<std::vector<std::byte>> mutate_standard_nested(
    std::span<const std::byte> source,
    std::span<const NestedMutation> mutations,
    WidthGrowthPolicy policy,
    std::size_t max_output_bytes,
    ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        using Code = DocumentErrorCode;
        detail::context_checkpoint(limits.context);
        const auto opened = DocumentReader::open_memory(source, limits);
        if (const auto* err = std::get_if<DocumentError>(&opened)) {
            return *err;
        }
        const auto& reader = std::get<DocumentReader>(opened);
        if (reader.profile() != Profile::standard || reader.root_kind() != RootKind::fields) {
            return DocumentError{Code::unsupported_feature, 13, std::nullopt};
        }
        if (const auto err = reader.validate_all()) {
            return *err;
        }
        const auto info = reader.info();
        const auto& registry = reader.field_registry();
        if (mutations.size() > limits.max_fields) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }

        // Read top-level stored fields preserving order and raw spans.
        BinaryReader body(source.subspan(static_cast<std::size_t>(info.header_bytes)));
        const auto count = read_u_le(body, info.length_width, Code::truncated_input);
        std::vector<FieldInput> fields;
        fields.reserve(static_cast<std::size_t>(count));
        for (std::uint64_t i = 0; i < count; ++i) {
            detail::context_checkpoint(limits.context);
            const auto id = read_u_le(body, info.id_width, Code::truncated_input);
            const auto len = read_u_le(body, info.length_width, Code::truncated_input);
            std::size_t len_sz = 0;
            std::span<const std::byte> payload;
            if (narrow_to_size(len, len_sz) != BinaryError::none ||
                body.read_bytes(len_sz, payload) != BinaryError::none) {
                return DocumentError{Code::truncated_input, 0, id};
            }
            fields.push_back({id, payload});
        }

        OperationContext::AllocationLease ast_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
            detail::require_status(status);
            ast_lease = std::move(acquired);
        }
        NestedAstContext ctx{
            reader, info, limits, std::min<std::size_t>(limits.max_value_depth, 256), &ast_lease, 0};

        std::unordered_map<std::uint64_t, std::unique_ptr<MutableNode>> edited_roots;

        const auto resolve_root = [&](const NestedPathSegment& seg) -> std::uint64_t {
            if (seg.kind == PathSegmentKind::field_id) {
                if (!reader.field_definition(seg.id_or_index)) {
                    throw DocumentError{Code::invalid_structure, 0, seg.id_or_index};
                }
                return seg.id_or_index;
            }
            if (seg.kind == PathSegmentKind::field_name) {
                return resolve_field_name_id(reader, seg.field_name);
            }
            throw DocumentError{Code::invalid_structure, 0, std::nullopt};
        };

        const auto get_or_parse_root = [&](std::uint64_t root_id) -> MutableNode* {
            const auto it = edited_roots.find(root_id);
            if (it != edited_roots.end()) {
                return it->second.get();
            }
            const auto field_it = std::ranges::find(fields, root_id, &FieldInput::id);
            if (field_it == fields.end()) {
                throw DocumentError{Code::invalid_structure, 0, root_id};
            }
            const auto* def = reader.field_definition(root_id);
            if (!def) {
                throw DocumentError{Code::invalid_structure, 0, root_id};
            }
            auto parsed = parse_mutable_node(ctx, def->type_id, field_it->bytes, 0, root_id);
            auto* ptr = parsed.get();
            edited_roots.emplace(root_id, std::move(parsed));
            return ptr;
        };

        const auto unwrap_dynamic = [](MutableNode* node) -> MutableNode* {
            return node && node->resolved_type == ValueType::dynamic && node->inner
                       ? node->inner.get()
                       : node;
        };

        const auto check_expected = [&](const MutableNode& target,
                                        const std::optional<TypedValueInput>& expected) {
            if (!expected) {
                return;
            }
            auto exp_node = parse_typed_input(ctx, *expected);
            const auto actual_can = canonical_mutable(target, reader, limits);
            const auto exp_can = canonical_mutable(*exp_node, reader, limits);
            if (actual_can != exp_can) {
                throw DocumentError{Code::conflict, 0, std::nullopt};
            }
        };

        for (const auto& mut : mutations) {
            detail::context_checkpoint(limits.context);
            if (mut.path.empty()) {
                return DocumentError{Code::invalid_structure, 0, std::nullopt};
            }
            if (mut.path.size() - 1 > ctx.cap_depth) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }

            const auto root_id = resolve_root(mut.path.front());
            MutableNode* cur = get_or_parse_root(root_id);
            bool has_slot_type = true;
            std::uint64_t slot_type_id = reader.field_definition(root_id)->type_id;
            std::optional<std::uint64_t> active_field_id = root_id;

            for (std::size_t idx = 1; idx < mut.path.size(); ++idx) {
                detail::context_checkpoint(limits.context);
                const auto& seg = mut.path[idx];
                switch (seg.kind) {
                    case PathSegmentKind::dynamic_inner: {
                        if (cur->resolved_type != ValueType::dynamic || !cur->inner) {
                            return DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                        if (seg.expected_type != ValueType::null &&
                            cur->inner->raw_type != static_cast<std::uint64_t>(seg.expected_type)) {
                            return DocumentError{Code::conflict, 0, active_field_id};
                        }
                        cur = cur->inner.get();
                        has_slot_type = false;
                        break;
                    }
                    case PathSegmentKind::union_branch: {
                        cur = unwrap_dynamic(cur);
                        if (cur->resolved_type != ValueType::union_value || !cur->inner) {
                            return DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                        if (seg.expected_type != ValueType::null &&
                            cur->inner->raw_type != static_cast<std::uint64_t>(seg.expected_type)) {
                            return DocumentError{Code::conflict, 0, active_field_id};
                        }
                        cur = cur->inner.get();
                        has_slot_type = false;
                        break;
                    }
                    case PathSegmentKind::field_id:
                    case PathSegmentKind::field_name: {
                        cur = unwrap_dynamic(cur);
                        if (cur->resolved_type != ValueType::record) {
                            return DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                        const auto member_id = seg.kind == PathSegmentKind::field_id
                                                   ? seg.id_or_index
                                                   : resolve_field_name_id(reader, seg.field_name);
                        const auto* mdef = reader.field_definition(member_id);
                        if (!mdef) {
                            return DocumentError{Code::invalid_structure, 0, member_id};
                        }
                        const auto it = std::ranges::find(
                            cur->record_fields, member_id, &MutableRecordEntry::id);
                        if (it == cur->record_fields.end()) {
                            return DocumentError{Code::invalid_structure, 0, member_id};
                        }
                        cur = it->value.get();
                        has_slot_type = true;
                        slot_type_id = mdef->type_id;
                        active_field_id = member_id;
                        break;
                    }
                    case PathSegmentKind::index: {
                        cur = unwrap_dynamic(cur);
                        if (cur->resolved_type != ValueType::list &&
                            cur->resolved_type != ValueType::tuple) {
                            return DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                        if (seg.id_or_index >= cur->items.size()) {
                            return DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                        cur = cur->items[static_cast<std::size_t>(seg.id_or_index)].get();
                        has_slot_type = false;
                        break;
                    }
                    case PathSegmentKind::map_key: {
                        cur = unwrap_dynamic(cur);
                        if (cur->resolved_type != ValueType::map) {
                            return DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                        if (!is_map_set_key_scalar(static_cast<std::uint64_t>(seg.key.type))) {
                            return DocumentError{Code::unsupported_feature, 0, active_field_id};
                        }
                        auto key_node = parse_typed_input(ctx, seg.key, std::nullopt, active_field_id);
                        const auto want_can = canonical_mutable(*key_node, reader, limits);
                        MutableNode* found_val = nullptr;
                        for (auto& pair : cur->map_entries) {
                            if (canonical_mutable(*pair.key, reader, limits) == want_can) {
                                found_val = pair.value.get();
                                break;
                            }
                        }
                        if (!found_val) {
                            return DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                        cur = found_val;
                        has_slot_type = false;
                        break;
                    }
                    default:
                        return DocumentError{Code::unsupported_feature, 0, active_field_id};
                }
            }

            if (mut.kind == NestedMutationKind::replace) {
                check_expected(*cur, mut.expected);
                auto replacement = parse_typed_input_opt(
                    ctx, mut.value, has_slot_type, slot_type_id, active_field_id);
                *cur = std::move(*replacement);
                continue;
            }

            // Require an explicit dynamic_inner selector for arithmetic.
            if (mut.kind == NestedMutationKind::add || mut.kind == NestedMutationKind::subtract) {
                check_expected(*cur, mut.expected);
                update_number(ctx, *cur, mut, active_field_id);
                continue;
            }

            // All container-level mutations unwrap dynamic target containers automatically.
            cur = unwrap_dynamic(cur);

            const auto resolve_mut_member_id = [&]() -> std::uint64_t {
                if (!mut.member_name.empty()) {
                    const auto resolved_id = resolve_field_name_id(reader, mut.member_name);
                    if (mut.index != 0 && mut.index != resolved_id) {
                        throw DocumentError{Code::invalid_structure, 0, mut.index};
                    }
                    return resolved_id;
                }
                if (!reader.field_definition(mut.index)) {
                    throw DocumentError{Code::invalid_structure, 0, mut.index};
                }
                return mut.index;
            };

            const auto enforce_list_homogeneous = [&](const MutableNode& list_node, std::uint64_t new_raw) {
                if (mut.allow_heterogeneous_conversion) {
                    return;
                }
                if (mut.expected_element_type) {
                    const auto want = static_cast<std::uint64_t>(*mut.expected_element_type);
                    for (const auto& item : list_node.items) {
                        if (item->raw_type != want) {
                            throw DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                    }
                    if (new_raw != want) {
                        throw DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    return;
                }
                if (!list_node.items.empty()) {
                    const auto first_type = list_node.items.front()->raw_type;
                    const bool currently_homogeneous = std::ranges::all_of(
                        list_node.items, [&](const auto& item) { return item->raw_type == first_type; });
                    if (currently_homogeneous && new_raw != first_type) {
                        throw DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                }
            };

            switch (mut.kind) {
                case NestedMutationKind::replace:
                case NestedMutationKind::add:
                case NestedMutationKind::subtract:
                    break;
                case NestedMutationKind::record_set: {
                    if (cur->resolved_type != ValueType::record) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    const auto member_id = resolve_mut_member_id();
                    const auto* mdef = reader.field_definition(member_id);
                    if (!mdef) {
                        return DocumentError{Code::invalid_structure, 0, member_id};
                    }
                    const auto it = std::ranges::find(
                        cur->record_fields, member_id, &MutableRecordEntry::id);
                    if (it != cur->record_fields.end()) {
                        check_expected(*it->value, mut.expected);
                        it->value = parse_typed_input(ctx, mut.value, mdef->type_id, member_id);
                    } else {
                        if (mut.expected) {
                            return DocumentError{Code::conflict, 0, member_id};
                        }
                        if (cur->record_fields.size() >= limits.max_fields) {
                            return DocumentError{Code::resource_limit, 0, member_id};
                        }
                        auto member_val = parse_typed_input(ctx, mut.value, mdef->type_id, member_id);
                        ctx.charge_mem(sizeof(MutableRecordEntry));
                        cur->record_fields.push_back(MutableRecordEntry{member_id, std::move(member_val)});
                    }
                    break;
                }
                case NestedMutationKind::record_erase: {
                    if (cur->resolved_type != ValueType::record) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    const auto member_id = resolve_mut_member_id();
                    const auto it = std::ranges::find(
                        cur->record_fields, member_id, &MutableRecordEntry::id);
                    if (it == cur->record_fields.end()) {
                        return DocumentError{Code::invalid_structure, 0, member_id};
                    }
                    check_expected(*it->value, mut.expected);
                    cur->record_fields.erase(it);
                    break;
                }
                case NestedMutationKind::list_append: {
                    if (cur->resolved_type != ValueType::list) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    if (mut.expected) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    if (cur->items.size() >= limits.max_fields) {
                        return DocumentError{Code::resource_limit, 0, active_field_id};
                    }
                    auto new_item = parse_typed_input(ctx, mut.value, std::nullopt, active_field_id);
                    enforce_list_homogeneous(*cur, new_item->raw_type);
                    ctx.charge_mem(sizeof(std::unique_ptr<MutableNode>));
                    cur->items.push_back(std::move(new_item));
                    break;
                }
                case NestedMutationKind::list_insert: {
                    if (cur->resolved_type != ValueType::list || mut.index > cur->items.size() || mut.expected) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    if (cur->items.size() >= limits.max_fields) {
                        return DocumentError{Code::resource_limit, 0, active_field_id};
                    }
                    auto new_item = parse_typed_input(ctx, mut.value, std::nullopt, active_field_id);
                    enforce_list_homogeneous(*cur, new_item->raw_type);
                    ctx.charge_mem(sizeof(std::unique_ptr<MutableNode>));
                    cur->items.insert(cur->items.begin() + static_cast<std::ptrdiff_t>(mut.index),
                                      std::move(new_item));
                    break;
                }
                case NestedMutationKind::list_replace: {
                    if (cur->resolved_type != ValueType::list || mut.index >= cur->items.size()) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    const auto idx = static_cast<std::size_t>(mut.index);
                    check_expected(*cur->items[idx], mut.expected);
                    auto new_item = parse_typed_input(ctx, mut.value, std::nullopt, active_field_id);
                    if (!mut.allow_heterogeneous_conversion) {
                        if (mut.expected_element_type &&
                            new_item->raw_type != static_cast<std::uint64_t>(*mut.expected_element_type)) {
                            return DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                        if (!mut.expected_element_type && !cur->items.empty()) {
                            const auto first_type = cur->items.front()->raw_type;
                            const bool homogeneous = std::ranges::all_of(
                                cur->items, [&](const auto& item) { return item->raw_type == first_type; });
                            if (homogeneous && new_item->raw_type != first_type) {
                                return DocumentError{Code::invalid_structure, 0, active_field_id};
                            }
                        }
                    }
                    cur->items[idx] = std::move(new_item);
                    break;
                }
                case NestedMutationKind::list_erase: {
                    if (cur->resolved_type != ValueType::list || mut.index >= cur->items.size()) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    const auto idx = static_cast<std::size_t>(mut.index);
                    check_expected(*cur->items[idx], mut.expected);
                    cur->items.erase(cur->items.begin() + static_cast<std::ptrdiff_t>(idx));
                    break;
                }
                case NestedMutationKind::list_move: {
                    if (cur->resolved_type != ValueType::list ||
                        mut.index >= cur->items.size() || mut.destination >= cur->items.size()) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    const auto src_idx = static_cast<std::size_t>(mut.index);
                    const auto dst_idx = static_cast<std::size_t>(mut.destination);
                    check_expected(*cur->items[src_idx], mut.expected);
                    if (src_idx != dst_idx) {
                        auto moving = std::move(cur->items[src_idx]);
                        cur->items.erase(cur->items.begin() + static_cast<std::ptrdiff_t>(src_idx));
                        cur->items.insert(cur->items.begin() + static_cast<std::ptrdiff_t>(dst_idx),
                                          std::move(moving));
                    }
                    break;
                }
                case NestedMutationKind::list_clear: {
                    if (cur->resolved_type != ValueType::list) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    check_expected(*cur, mut.expected);
                    cur->items.clear();
                    break;
                }
                case NestedMutationKind::tuple_replace: {
                    if (cur->resolved_type != ValueType::tuple || mut.index >= cur->items.size()) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    const auto idx = static_cast<std::size_t>(mut.index);
                    check_expected(*cur->items[idx], mut.expected);
                    cur->items[idx] = parse_typed_input(ctx, mut.value, std::nullopt, active_field_id);
                    break;
                }
                case NestedMutationKind::map_insert:
                case NestedMutationKind::map_replace:
                case NestedMutationKind::map_upsert:
                case NestedMutationKind::map_erase: {
                    if (cur->resolved_type != ValueType::map) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    if (!is_map_set_key_scalar(static_cast<std::uint64_t>(mut.key.type))) {
                        return DocumentError{Code::unsupported_feature, 0, active_field_id};
                    }
                    auto key_node = parse_typed_input(ctx, mut.key, std::nullopt, active_field_id);
                    const auto target_can = canonical_mutable(*key_node, reader, limits);
                    auto match = std::ranges::find_if(cur->map_entries, [&](const MutableMapPair& pair) {
                        return canonical_mutable(*pair.key, reader, limits) == target_can;
                    });
                    if (mut.kind == NestedMutationKind::map_insert) {
                        if (match != cur->map_entries.end() || mut.expected) {
                            return DocumentError{Code::conflict, 0, active_field_id};
                        }
                        if (cur->map_entries.size() >= limits.max_fields / 2) {
                            return DocumentError{Code::resource_limit, 0, active_field_id};
                        }
                        auto val_node = parse_typed_input(ctx, mut.value, std::nullopt, active_field_id);
                        ctx.charge_mem(sizeof(MutableMapPair));
                        cur->map_entries.push_back(MutableMapPair{std::move(key_node), std::move(val_node)});
                    } else if (mut.kind == NestedMutationKind::map_replace) {
                        if (match == cur->map_entries.end()) {
                            return DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                        check_expected(*match->value, mut.expected);
                        match->value = parse_typed_input(ctx, mut.value, std::nullopt, active_field_id);
                    } else if (mut.kind == NestedMutationKind::map_upsert) {
                        if (match != cur->map_entries.end()) {
                            check_expected(*match->value, mut.expected);
                            match->value = parse_typed_input(ctx, mut.value, std::nullopt, active_field_id);
                        } else {
                            if (mut.expected) {
                                return DocumentError{Code::conflict, 0, active_field_id};
                            }
                            if (cur->map_entries.size() >= limits.max_fields / 2) {
                                return DocumentError{Code::resource_limit, 0, active_field_id};
                            }
                            auto val_node = parse_typed_input(ctx, mut.value, std::nullopt, active_field_id);
                            ctx.charge_mem(sizeof(MutableMapPair));
                            cur->map_entries.push_back(
                                MutableMapPair{std::move(key_node), std::move(val_node)});
                        }
                    } else {
                        if (match == cur->map_entries.end()) {
                            return DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                        check_expected(*match->value, mut.expected);
                        cur->map_entries.erase(match);
                    }
                    break;
                }
                case NestedMutationKind::set_insert:
                case NestedMutationKind::set_erase: {
                    if (cur->resolved_type != ValueType::set) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    if (!is_map_set_key_scalar(static_cast<std::uint64_t>(mut.value.type))) {
                        return DocumentError{Code::unsupported_feature, 0, active_field_id};
                    }
                    if (mut.expected) {
                        return DocumentError{Code::invalid_structure, 0, active_field_id};
                    }
                    auto elem_node = parse_typed_input(ctx, mut.value, std::nullopt, active_field_id);
                    const auto elem_can = canonical_mutable(*elem_node, reader, limits);
                    auto match = std::ranges::find_if(cur->items, [&](const auto& existing) {
                        return canonical_mutable(*existing, reader, limits) == elem_can;
                    });
                    if (mut.kind == NestedMutationKind::set_insert) {
                        if (match != cur->items.end()) {
                            return DocumentError{Code::conflict, 0, active_field_id};
                        }
                        if (cur->items.size() >= limits.max_fields) {
                            return DocumentError{Code::resource_limit, 0, active_field_id};
                        }
                        ctx.charge_mem(sizeof(std::unique_ptr<MutableNode>));
                        cur->items.push_back(std::move(elem_node));
                    } else {
                        if (match == cur->items.end()) {
                            return DocumentError{Code::invalid_structure, 0, active_field_id};
                        }
                        cur->items.erase(match);
                    }
                    break;
                }
                default:
                    return DocumentError{Code::unsupported_feature, 0, active_field_id};
            }
        }

        // Fixed-point width planning across untouched raw fields and mutated AST roots.
        const MetadataWidths current{info.id_width, info.type_width, info.length_width,
                                     info.ref_width, info.offset_width};
        bool has_opaque_feature = false;
        std::uint64_t features_bytes = 0;
        for (const auto& feature : reader.features()) {
            if (!feature.required || feature.id != detail::type_registry_feature) {
                has_opaque_feature = true;
            }
            if (!detail::checked_add_u64(features_bytes, detail::feature_envelope_header_size, max_output_bytes) ||
                !detail::checked_add_u64(features_bytes, feature.payload.size(), max_output_bytes)) {
                return DocumentError{Code::resource_limit, info.header_bytes, std::nullopt};
            }
        }

        MetadataWidths candidate = current;
        bool converged = false;
        bool saw_opaque = false;
        for (std::size_t iter = 0; iter < 16; ++iter) {
            detail::context_checkpoint(limits.context);
            if (limits.context) {
                detail::require_status(limits.context->charge_work(1));
            }
            MetadataMaxima maxima{};
            maxima.max_count = std::max<std::uint64_t>(registry.size(), fields.size());
            if (reader.type_registry()) {
                maxima.max_type = 256;
            }
            std::uint64_t header_bytes = detail::bootstrap_size;
            if (!detail::checked_add_u64(header_bytes, candidate.length, max_output_bytes)) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            for (const auto& decl : registry) {
                maxima.max_id = std::max(maxima.max_id, decl.id);
                maxima.max_type = std::max(maxima.max_type, decl.type_id);
                maxima.max_length = std::max<std::uint64_t>(maxima.max_length, decl.name.size());
                const auto entry_fixed = static_cast<std::uint64_t>(candidate.id) + candidate.type + candidate.length;
                if (!detail::checked_add_u64(header_bytes, entry_fixed, max_output_bytes) ||
                    !detail::checked_add_u64(header_bytes, decl.name.size(), max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 0, std::nullopt};
                }
            }
            if (!detail::checked_add_u64(header_bytes, features_bytes, max_output_bytes) ||
                header_bytes > detail::max_header_bytes_v1) {
                return DocumentError{Code::resource_limit, 14, std::nullopt};
            }

            std::uint64_t total_bytes = header_bytes;
            if (!detail::checked_add_u64(total_bytes, candidate.length, max_output_bytes)) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            saw_opaque = false;
            for (const auto& field : fields) {
                maxima.max_id = std::max(maxima.max_id, field.id);
                const auto entry_fixed = static_cast<std::uint64_t>(candidate.id) + candidate.length;
                if (!detail::checked_add_u64(total_bytes, entry_fixed, max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 0, field.id};
                }
                std::uint64_t field_size = 0;
                const auto edited_it = edited_roots.find(field.id);
                if (edited_it != edited_roots.end()) {
                    field_size = measure_mutable_node(
                        *edited_it->second, candidate, ctx.cap_depth, 0,
                        static_cast<std::uint64_t>(max_output_bytes) - total_bytes,
                        maxima, saw_opaque, limits.context);
                } else {
                    const auto* fdef = reader.field_definition(field.id);
                    const auto measured = detail::measure_reencoded_value(
                        reader, info, fdef->type_id, field.bytes, candidate,
                        limits.max_value_depth, 0,
                        static_cast<std::uint64_t>(max_output_bytes) - total_bytes,
                        maxima, saw_opaque, {}, {}, nullptr, limits.context);
                    if (const auto* err = std::get_if<DocumentError>(&measured)) {
                        return DocumentError{err->code, err->offset,
                                             err->field_id ? err->field_id : std::optional{field.id}};
                    }
                    field_size = std::get<std::uint64_t>(measured);
                }
                maxima.max_length = std::max(maxima.max_length, field_size);
                if (!detail::checked_add_u64(total_bytes, field_size, max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 0, field.id};
                }
            }

            const auto needed = detail::minimal_widths(maxima);
            auto next = detail::max_widths(current, needed);
            next.offset = current.offset;
            if (detail::widths_equal(next, candidate)) {
                converged = true;
                break;
            }
            candidate = next;
        }
        if (!converged) {
            return DocumentError{Code::invalid_width, 8, std::nullopt};
        }

        const bool widened = !detail::widths_equal(candidate, current);
        if (widened) {
            if (has_opaque_feature || saw_opaque) {
                return DocumentError{Code::unsupported_feature, info.header_bytes, std::nullopt};
            }
            if (policy == WidthGrowthPolicy::reject) {
                return DocumentError{Code::invalid_width, 8, std::nullopt};
            }
        }

        OperationContext::AllocationLease stage_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
            detail::require_status(status);
            stage_lease = std::move(acquired);
        }
        std::vector<std::vector<std::byte>> encoded_payloads;
        encoded_payloads.reserve(fields.size());
        std::vector<FieldInput> final_fields;
        final_fields.reserve(fields.size());

        std::size_t remaining = max_output_bytes;
        for (const auto& field : fields) {
            detail::context_checkpoint(limits.context);
            const auto edited_it = edited_roots.find(field.id);
            if (edited_it != edited_roots.end()) {
                auto& buf = encoded_payloads.emplace_back();
                serialize_mutable_node(
                    *edited_it->second, candidate, buf,
                    std::min(remaining, limits.max_value_bytes), 0, ctx.cap_depth,
                    limits.context, &stage_lease);
                if (buf.size() > remaining) {
                    return DocumentError{Code::resource_limit, 0, field.id};
                }
                remaining -= buf.size();
                final_fields.push_back({field.id, buf});
            } else if (widened) {
                detail::ValueReencoder engine(
                    reader, candidate, std::min(remaining, limits.max_value_bytes),
                    limits.max_value_depth, limits.context);
                const auto* fdef = reader.field_definition(field.id);
                auto res = engine.encode_raw(fdef->type_id, field.bytes);
                if (const auto* err = std::get_if<DocumentError>(&res)) {
                    return DocumentError{err->code, err->offset,
                                         err->field_id ? err->field_id : std::optional{field.id}};
                }
                const auto& saved = encoded_payloads.emplace_back(
                    std::get<std::vector<std::byte>>(std::move(res)));
                if (saved.size() > remaining) {
                    return DocumentError{Code::resource_limit, 0, field.id};
                }
                if (limits.context) {
                    detail::require_status(stage_lease.add(saved.size()));
                }
                remaining -= saved.size();
                final_fields.push_back({field.id, saved});
            } else {
                final_fields.push_back(field);
            }
        }

        std::vector<FieldDefinition> out_registry;
        out_registry.reserve(registry.size());
        for (const auto& def : registry) {
            out_registry.push_back(FieldDefinition{
                def.id, def.name, static_cast<ValueType>(def.type_id)});
        }

        return encode_fields(
            std::span<const FieldDefinition>(out_registry),
            std::span<const FieldInput>(final_fields),
            reader.features(), reader.version().minor, max_output_bytes, candidate,
            FieldValidation::standalone, limits.context);
    });
}

namespace {

template<class Visitor>
void visit_uint_runs(std::span<const std::uint64_t> values,
                     const std::shared_ptr<OperationContext>& context, Visitor visit) {
    for (std::size_t first = 0; first < values.size();) {
        detail::context_checkpoint(context);
        auto end = first + 1;
        while (end < values.size() && values[end] == values[first]) {
            detail::context_checkpoint(context);
            ++end;
        }
        visit(end - first, values[first]);
        first = end;
    }
}

struct PackedUIntMeasurement {
    PackedUIntPlan plan;
    std::uint16_t header;
    std::size_t count_width;
    std::size_t byte_width;
    std::size_t bits;
    std::size_t runs;
};

template<class Scan>
DocumentResult<PackedUIntMeasurement> measure_uint_runs(
    std::size_t entries, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, const std::shared_ptr<OperationContext>& context,
    std::optional<PackedUIntLayout> requested, Scan scan) {
    detail::context_checkpoint(context);
    if (requested && *requested != PackedUIntLayout::variable && *requested != PackedUIntLayout::fixed &&
        *requested != PackedUIntLayout::run_length && *requested != PackedUIntLayout::bit_packed) {
        return DocumentError{DocumentErrorCode::unsupported_feature, 0, std::nullopt};
    }
    if (context) {
        detail::require_status(context->charge_work(entries));
    }
    static constexpr auto overflow = std::numeric_limits<std::size_t>::max();
    const auto sum = [](std::size_t left, std::size_t right) {
        std::size_t result = overflow;
        return checked_add(left, right, result) == BinaryError::none ? result : overflow;
    };
    const auto product = [](std::size_t left, std::size_t right) {
        std::size_t result = overflow;
        return checked_mul(left, right, result) == BinaryError::none ? result : overflow;
    };
    const auto count_width = min_uint_width(entries);
    const auto measured_header =
        detail::measure_feature_envelopes(features, detail::bootstrap_size + count_width);
    if (const auto* err = std::get_if<DocumentError>(&measured_header)) {
        return *err;
    }
    const auto header = std::get<std::uint16_t>(measured_header);
    const auto descriptor = static_cast<std::size_t>(header) + 2 + count_width;
    std::uint64_t largest = 0;
    auto rle_bytes = descriptor + count_width;
    std::size_t runs = 0;
    auto variable_bytes = descriptor;
    const auto failure = scan([&](std::size_t count, std::uint64_t value) {
        largest = std::max(largest, value);
        variable_bytes = sum(variable_bytes, product(count, count_width + min_uint_width(value)));
        ++runs;
        rle_bytes = sum(rle_bytes, 2 * count_width + min_uint_width(value));
    });

    if (failure) return *failure;
    const auto byte_width = min_uint_width(largest);
    const auto bits = std::max<std::size_t>(1, static_cast<std::size_t>(std::bit_width(largest)));
    const auto fixed_bytes = sum(descriptor + count_width, product(entries, byte_width));
    const auto packed_prefix = descriptor + 1;
    std::size_t packed_payload = 0;
    const auto packed_bytes = packed_uint_size(entries, bits, packed_payload) == BinaryError::none
        ? sum(packed_prefix, packed_payload) : overflow;
    PackedUIntPlan plan{PackedUIntLayout::fixed, fixed_bytes, rle_bytes, packed_bytes, variable_bytes};
    const auto consider = [&](PackedUIntLayout layout, std::size_t size) {
        if (requested ? *requested == layout : size < plan.selected_bytes()) {
            plan.layout = layout;
        }
    };
    consider(PackedUIntLayout::bit_packed, packed_bytes);
    consider(PackedUIntLayout::run_length, rle_bytes);
    // Preserve fixed storage for the empty input in automatic mode.
    if (requested || entries != 0) {
        consider(PackedUIntLayout::variable, variable_bytes);
    }
    const auto length = plan.selected_bytes();
    if (length == overflow || length > max_output_bytes || length > std::vector<std::byte>{}.max_size()) {
        return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
    }
    detail::context_checkpoint(context);
    return PackedUIntMeasurement{plan, header, count_width, byte_width, bits, runs};
}

DocumentResult<PackedUIntMeasurement> measure_packed_uint(
    std::span<const std::uint64_t> values, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, const std::shared_ptr<OperationContext>& context,
    std::optional<PackedUIntLayout> requested) {
    return measure_uint_runs(values.size(), max_output_bytes, features, context, requested,
        [&](auto visit) -> std::optional<DocumentError> {
            visit_uint_runs(values, context, visit);
            return std::nullopt;
        });
}

}  // namespace

DocumentResult<PackedUIntPlan> plan_packed_uint(
    std::span<const std::uint64_t> values, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, std::shared_ptr<OperationContext> context,
    std::optional<PackedUIntLayout> requested) {
    return detail::translate_document_result([&]() -> DocumentResult<PackedUIntPlan> {
        const auto result = measure_packed_uint(values, max_output_bytes, features, context, requested);
        if (const auto* error = std::get_if<DocumentError>(&result)) return *error;
        return std::get<PackedUIntMeasurement>(result).plan;
    });
}

namespace {

template<class Visit>
std::optional<DocumentError> scan_reader_runs(const DocumentReader& reader, Visit visit) {
    std::uint64_t previous = 0;
    std::size_t count = 0;
    std::optional<DocumentError> failure;
    const auto error = reader.visit_list([&](std::uint64_t ordinal, const FieldValue& item) {
        std::uint64_t value = 0;
        if (item.type != ValueType::unsigned_integer ||
            narrow_uint_le(item.bytes, value) != BinaryError::none) {
            failure = DocumentError{DocumentErrorCode::unsupported_feature, 0, std::nullopt};
            failure->path.logical_index = ordinal;
            return false;
        }
        if (count && previous != value) {
            visit(count, previous);
            count = 0;
        }
        previous = value;
        ++count;
        return true;
    });
    if (error) return error;
    if (failure) return failure;
    if (count) visit(count, previous);
    return std::nullopt;
}

DocumentResult<PackedUIntMeasurement> measure_reader_uint(
    const DocumentReader& reader, std::size_t max_output_bytes, std::optional<PackedUIntLayout> requested) {
    const auto info = reader.info();
    const DocumentError unsupported{DocumentErrorCode::unsupported_feature, 0, std::nullopt};
    if (info.root != RootKind::list || !reader.features().empty() ||
        (info.profile != Profile::packed && info.profile != Profile::standard) ||
        (info.entry_count == 0 && reader.list_element_type() != ValueType::unsigned_integer)) {
        return unsupported;
    }
    if (info.entry_count > std::numeric_limits<std::size_t>::max()) {
        return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
    }
    return measure_uint_runs(static_cast<std::size_t>(info.entry_count), max_output_bytes, {},
        reader.operation_context(), requested, [&](auto visit) -> std::optional<DocumentError> {
            // Logical traversal cannot see unused dictionary entries.
            if (info.profile == Profile::packed) {
                if (const auto error = reader.validate_all()) return error;
            }
            return scan_reader_runs(reader, visit);
        });
}

template<class Scan>
DocumentResult<EncodedPackedUInt> emit_uint_runs(
    const PackedUIntMeasurement& measurement, std::size_t entries,
    std::span<const FeatureEnvelope> features, const std::shared_ptr<OperationContext>& context, Scan scan) {
    const auto& [plan, header, count_width, byte_width, bits, runs] = measurement;
    const auto length = plan.selected_bytes();
    std::vector<std::byte> output;
    OperationContext::AllocationLease alloc_lease;
    if (context) {
        auto [status, acquired] = OperationContext::AllocationLease::acquire(context, length);
        detail::require_status(status);
        alloc_lease = std::move(acquired);
    }
    output.resize(length);
    if (const auto err = detail::write_bootstrap(
            std::span{output}.first<detail::bootstrap_size>(), {1, 1}, Profile::packed, RootKind::list,
            MetadataWidths{1, 1, count_width, 1, 1}, header)) {
        return *err;
    }
    BinaryWriter writer(output);
    const auto error = [&]() {
        return DocumentError{DocumentErrorCode::invalid_structure, writer.position(), std::nullopt};
    };
    const auto put = [&](std::size_t width, std::uint64_t value) {
        return writer.write_uint_le(width, value) == BinaryError::none;
    };
    if (writer.seek(detail::bootstrap_size) != BinaryError::none || !put(count_width, 0)) {
        return error();
    }
    if (const auto err = detail::write_feature_envelopes(writer, features)) {
        return *err;
    }
    if (!put(1, static_cast<unsigned>(plan.layout)) ||
        !put(count_width, entries) || !put(1, static_cast<unsigned>(ValueType::unsigned_integer))) {
        return error();
    }
    const auto layout = plan.layout;
    if ((layout == PackedUIntLayout::fixed && !put(count_width, byte_width)) ||
        (layout == PackedUIntLayout::run_length && !put(count_width, runs)) ||
        (layout == PackedUIntLayout::bit_packed && !put(1, bits))) {
        return error();
    }
    auto data = std::span{output}.subspan(writer.position());
    std::size_t bit_count = 0;
    if (layout == PackedUIntLayout::bit_packed &&
        (checked_mul(entries, bits, bit_count) != BinaryError::none ||
         bit_count / 8 + (bit_count % 8 != 0) != data.size())) {
        return error();
    }
    std::size_t position = 0;
    std::size_t remaining = entries;
    std::size_t remaining_runs = runs;
    bool valid = true;
    const auto failure = scan([&](std::size_t count, std::uint64_t value) {
        if (!valid || !remaining_runs || !count || count > remaining) {
            valid = false;
            return;
        }
        --remaining_runs;
        remaining -= count;
        const auto width = min_uint_width(value);
        if (layout == PackedUIntLayout::run_length) {
            valid = put(count_width, count) && put(count_width, width) && put(width, value);
            return;
        }
        if (layout == PackedUIntLayout::bit_packed && bits < 64 && (value >> bits) != 0) {
            valid = false;
            return;
        }
        for (std::size_t index = 0; valid && index < count; ++index) {
            detail::context_checkpoint(context, writer.position());
            if (layout == PackedUIntLayout::bit_packed) {
                // The checked entry budget bounds position by bit_count.
                detail::append_uint_bits(data, position, value, bits);
            } else if (layout == PackedUIntLayout::fixed) {
                valid = put(byte_width, value);
            } else {
                valid = put(count_width, width) && put(width, value);
            }
        }
    });
    if (failure) return *failure;
    if (!valid || remaining || remaining_runs || position != bit_count ||
        (layout != PackedUIntLayout::bit_packed && writer.position() != length)) {
        return error();
    }
    detail::context_checkpoint(context);
    if (context) {
        detail::require_status(context->charge_output(output.size()));
    }
    return EncodedPackedUInt{plan, std::move(output)};
}

}  // namespace

DocumentResult<PackedUIntPlan> plan_packed_uint_list(
    const DocumentReader& reader, std::size_t max_output_bytes, std::optional<PackedUIntLayout> requested) {
    return detail::translate_document_result([&]() -> DocumentResult<PackedUIntPlan> {
        const auto result = measure_reader_uint(reader, max_output_bytes, requested);
        if (const auto* error = std::get_if<DocumentError>(&result)) return *error;
        return std::get<PackedUIntMeasurement>(result).plan;
    });
}

DocumentResult<EncodedPackedUInt> encode_packed_uint(
    std::span<const std::uint64_t> values, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, std::shared_ptr<OperationContext> context,
    std::optional<PackedUIntLayout> requested) {
    return detail::translate_document_result([&]() -> DocumentResult<EncodedPackedUInt> {
        const auto result = measure_packed_uint(values, max_output_bytes, features, context, requested);
        if (const auto* error = std::get_if<DocumentError>(&result)) return *error;
        return emit_uint_runs(std::get<PackedUIntMeasurement>(result), values.size(), features, context,
            [&](auto visit) -> std::optional<DocumentError> {
                visit_uint_runs(values, context, visit);
                return std::nullopt;
            });
    });
}

DocumentResult<EncodedPackedUInt> encode_packed_uint_list(
    const DocumentReader& reader, std::size_t max_output_bytes, std::optional<PackedUIntLayout> requested) {
    return detail::translate_document_result([&]() -> DocumentResult<EncodedPackedUInt> {
        const auto result = measure_reader_uint(reader, max_output_bytes, requested);
        if (const auto* error = std::get_if<DocumentError>(&result)) return *error;
        const auto entries = static_cast<std::size_t>(reader.info().entry_count);
        const auto context = reader.operation_context();
        if (context) detail::require_status(context->charge_work(entries));
        return emit_uint_runs(std::get<PackedUIntMeasurement>(result), entries, {}, context,
            [&](auto visit) { return scan_reader_runs(reader, visit); });
    });
}

}  // namespace ddm
