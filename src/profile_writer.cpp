// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/writer.hpp"
#include "ddm/storage.hpp"

#include "ddm/binary.hpp"
#include "ddm/transform.hpp"
#include "error_boundary.hpp"
#include "section_transform.hpp"
#include "list_registry.hpp"
#include "blob_codec.hpp"
#include "header.hpp"
#include "width_plan.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <functional>
#include <limits>
#include <map>
#include <unordered_map>

namespace ddm {
namespace {

class ProfileOutput {
public:
    explicit ProfileOutput(std::size_t limit, std::shared_ptr<OperationContext> context = {})
        : context_(std::move(context)), limit_(std::min(limit, bytes_.max_size())) {
        detail::context_checkpoint(context_);
        if (context_) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(context_, 0);
            detail::require_status(status);
            alloc_lease_ = std::move(acquired);
        }
    }

    [[nodiscard]] std::size_t position() const noexcept { return bytes_.size(); }
    [[nodiscard]] std::size_t remaining() const noexcept { return limit_ - position(); }
    [[nodiscard]] const std::shared_ptr<OperationContext>& context() const noexcept { return context_; }

    void checkpoint() const { detail::context_checkpoint(context_, position()); }

    void work(std::uint64_t units = 1) const {
        checkpoint();
        if (context_) {
            detail::require_status(context_->charge_work(units), position());
        }
    }

    [[noreturn]] void fail(DocumentErrorCode code) const {
        throw DocumentError{code, position(), std::nullopt};
    }

    void append(std::span<const std::byte> data) {
        checkpoint();
        if (data.size() > remaining()) {
            fail(DocumentErrorCode::resource_limit);
        }
        if (context_) {
            detail::require_status(alloc_lease_.add(data.size()), position());
        }
        bytes_.insert(bytes_.end(), data.begin(), data.end());
    }

    void zeroes(std::size_t count) {
        checkpoint();
        if (count > remaining()) {
            fail(DocumentErrorCode::resource_limit);
        }
        if (context_) {
            detail::require_status(alloc_lease_.add(count), position());
        }
        bytes_.resize(position() + count);
    }

    void number(std::size_t width, std::uint64_t value) {
        std::array<std::byte, 8> data{};
        BinaryWriter writer(data);
        if (writer.write_uint_le(width, value) != BinaryError::none) {
            fail(DocumentErrorCode::invalid_width);
        }
        append(std::span{data}.first(width));
    }

    void patch_number(std::size_t position, std::size_t width, std::uint64_t value) {
        BinaryWriter writer(std::span{bytes_}.subspan(position, width));
        if (writer.write_uint_le(width, value) != BinaryError::none) {
            fail(DocumentErrorCode::invalid_width);
        }
    }

    void bootstrap(Profile profile, RootKind root, MetadataWidths widths,
                   FormatVersion version = {1, 1}) {
        if (!detail::valid_widths(widths)) {
            fail(DocumentErrorCode::invalid_width);
        }
        std::array<std::byte, detail::bootstrap_size> prefix{};
        if (const auto problem = detail::write_bootstrap(
                prefix, version, profile, root, widths,
                static_cast<std::uint16_t>(detail::bootstrap_size + widths.length))) {
            throw *problem;
        }
        append(prefix);
        number(widths.length, 0);
    }

    void feature_envelopes(std::span<const FeatureEnvelope> features,
                           std::span<const std::uint16_t> reserved_ids = {}) {
        if (features.empty()) {
            return;
        }
        const auto measured = detail::measure_feature_envelopes(features, position(), reserved_ids);
        if (const auto* problem = std::get_if<DocumentError>(&measured)) {
            throw *problem;
        }
        const auto total_header = std::get<std::uint16_t>(measured);
        for (const auto& feature : features) {
            work(1);
            number(2, feature.id);
            number(1, feature.required ? 1u : 0u);
            number(4, feature.payload.size());
            append(feature.payload);
        }
        patch_number(14, 2, total_header);
    }

    std::vector<std::byte> finish(ReadLimits limits = {}) {
        checkpoint();
        limits.max_value_bytes = limit_;
        limits.context.reset();
        const auto reader = DocumentReader::open_memory(bytes_, limits);
        if (const auto* error = std::get_if<DocumentError>(&reader)) {
            throw *error;
        }
        if (const auto error = std::get<DocumentReader>(reader).validate_all()) {
            throw *error;
        }
        checkpoint();
        if (context_) {
            detail::require_status(context_->charge_output(bytes_.size()), position());
        }
        alloc_lease_.release();
        return std::move(bytes_);
    }

    std::vector<std::byte> take() && {
        checkpoint();
        if (context_) {
            detail::require_status(context_->charge_output(bytes_.size()), position());
        }
        alloc_lease_.release();
        return std::move(bytes_);
    }

private:
    std::shared_ptr<OperationContext> context_;
    OperationContext::AllocationLease alloc_lease_;
    std::vector<std::byte> bytes_;
    std::size_t limit_;
};

DocumentResult<std::vector<std::byte>> encode_directory(
    Profile profile, RootKind root, std::span<const ContainerSection> sections,
    std::size_t max_output_bytes, ReadLimits verification,
    std::span<const FeatureEnvelope> features = {}) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        const auto context = verification.context;
        detail::context_checkpoint(context);
        const auto plan = detail::plan_container_widths_impl(
            sections, features, std::nullopt, WidthGrowthPolicy::reencode, max_output_bytes, context);
        if (const auto* error = std::get_if<DocumentError>(&plan)) {
            return *error;
        }
        const auto widths = std::get<WidthPlanOutcome>(plan).planned_widths;
        ProfileOutput output(max_output_bytes, context);
        output.bootstrap(profile, root, widths);
        output.feature_envelopes(features);
        output.number(widths.length, sections.size());
        const auto entry_width = widths.id + 2 + widths.offset + widths.length;
        if (sections.size() > output.remaining() / entry_width) {
            output.fail(DocumentErrorCode::resource_limit);
        }
        auto start = output.position() + sections.size() * entry_width;
        for (const auto& section : sections) {
            output.work(1);
            if (section.document.empty()) {
                output.fail(DocumentErrorCode::invalid_structure);
            }
            if (section.document.size() > max_output_bytes - start) {
                output.fail(DocumentErrorCode::resource_limit);
            }
            output.number(widths.id, section.id);
            output.number(1, section.profile);
            output.number(1, (section.required ? 1u : 0u) | (section.encrypted ? 2u : 0u));
            output.number(widths.offset, start);
            output.number(widths.length, section.document.size());
            start += section.document.size();
        }
        for (const auto& section : sections) {
            output.work(1);
            output.append(section.document);
        }
        return output.finish(std::move(verification));
    });
}

}  // namespace

MetadataWidths plan_minimal_widths(MetadataMaxima maxima) noexcept {
    return detail::minimal_widths(maxima);
}

DocumentResult<WidthPlanOutcome> plan_container_widths(
    std::span<const ContainerSection> sections,
    std::span<const FeatureEnvelope> features,
    std::optional<MetadataWidths> current_widths,
    WidthGrowthPolicy policy,
    std::size_t max_output_bytes,
    std::shared_ptr<OperationContext> context) {
    return detail::plan_container_widths_impl(
        sections, features, current_widths, policy, max_output_bytes, std::move(context));
}

DocumentResult<std::vector<std::byte>> encode_container(
    std::span<const ContainerSection> sections, std::size_t max_output_bytes, ReadLimits verification,
    std::span<const FeatureEnvelope> features) {
    return encode_directory(Profile::container, RootKind::sections, sections,
                            max_output_bytes, std::move(verification), features);
}

DocumentResult<std::vector<std::byte>> mutate_container(
    std::span<const std::byte> source, std::span<const ContainerMutation> changes,
    std::span<const std::uint64_t> order, std::size_t max_output_bytes, ReadLimits verification) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        using Code = DocumentErrorCode;
        const auto context = verification.context;
        detail::context_checkpoint(context);
        if (changes.size() > verification.max_fields || order.size() > verification.max_fields) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        const auto opened = DocumentReader::open_memory(source, verification);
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
        std::unordered_map<std::uint64_t, const ContainerMutation*> pending;
        for (const auto& change : changes) {
            detail::context_checkpoint(context);
            if (context) {
                detail::require_status(context->charge_work(1));
            }
            if ((change.replacement && change.replacement->id != change.id) ||
                !pending.emplace(change.id, &change).second) {
                return DocumentError{Code::invalid_structure, 0, std::nullopt};
            }
        }
        OperationContext::AllocationLease scratch_lease;
        if (context) {
            const auto est_sections = reader.sections().size() + changes.size();
            auto [status, acquired] = OperationContext::AllocationLease::acquire(
                context, est_sections * sizeof(ContainerSection));
            detail::require_status(status);
            scratch_lease = std::move(acquired);
        }
        std::vector<ContainerSection> result;
        for (const auto& section : reader.sections()) {
            detail::context_checkpoint(context);
            if (context) {
                detail::require_status(context->charge_work(1));
            }
            const auto change = pending.extract(section.id);
            if (change.empty()) {
                const auto offset = static_cast<std::size_t>(section.offset);
                const auto length = static_cast<std::size_t>(section.length);
                result.push_back({section.id, static_cast<std::uint8_t>(section.profile), section.required,
                                  source.subspan(offset, length), section.encrypted});
            } else if (change.mapped()->replacement) {
                result.push_back(*change.mapped()->replacement);
            }
        }
        for (const auto& change : changes) {
            detail::context_checkpoint(context);
            if (!pending.contains(change.id)) {
                continue;
            }
            if (!change.replacement) {
                return DocumentError{Code::invalid_structure, 0, std::nullopt};
            }
            result.push_back(*change.replacement);
        }
        if (result.size() > verification.max_fields) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        if (!order.empty()) {
            if (order.size() != result.size()) {
                return DocumentError{Code::invalid_structure, 0, std::nullopt};
            }
            std::unordered_map<std::uint64_t, std::size_t> indices;
            for (std::size_t index = 0; index < result.size(); ++index) {
                detail::context_checkpoint(context);
                if (context) {
                    detail::require_status(context->charge_work(1));
                }
                indices.emplace(result[index].id, index);
            }
            std::vector<ContainerSection> reordered;
            reordered.reserve(result.size());
            for (const auto id : order) {
                detail::context_checkpoint(context);
                if (context) {
                    detail::require_status(context->charge_work(1));
                }
                const auto index = indices.extract(id);
                if (index.empty()) {
                    return DocumentError{Code::invalid_structure, 0, std::nullopt};
                }
                reordered.push_back(result[index.mapped()]);
            }
            result = std::move(reordered);
        }
        return encode_directory(Profile::container, RootKind::sections, result,
                                max_output_bytes, std::move(verification), reader.features());
    });
}

DocumentResult<std::vector<std::byte>> encode_standard_mixed(
    std::span<const std::byte> fields, std::span<const std::byte> list,
    std::size_t max_output_bytes, ReadLimits verification,
    std::span<const FeatureEnvelope> features) {
    constexpr auto standard = static_cast<std::uint8_t>(Profile::standard);
    const std::array sections{ContainerSection{0, standard, true, fields},
                              ContainerSection{1, standard, true, list}};
    return encode_directory(Profile::standard, RootKind::mixed, sections,
                            max_output_bytes, std::move(verification), features);
}

DocumentResult<std::vector<std::byte>> encode_encrypted_section(
    ContainerSection plaintext, std::uint64_t key_id, const Aes256Key& key,
    std::size_t max_output_bytes, std::shared_ptr<OperationContext> context) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        ProfileOutput output(max_output_bytes, std::move(context));
        if (plaintext.encrypted || plaintext.document.empty()) {
            output.fail(DocumentErrorCode::invalid_structure);
        }
        if (output.remaining() < detail::encrypted_section_overhead) {
            output.fail(DocumentErrorCode::resource_limit);
        }
        OperationContext::AllocationLease cipher_lease;
        if (output.context()) {
            detail::require_status(output.context()->charge_work(plaintext.document.size()), output.position());
            auto [status, acquired] =
                OperationContext::AllocationLease::acquire(output.context(), plaintext.document.size());
            detail::require_status(status, output.position());
            cipher_lease = std::move(acquired);
        }
        const auto aad = detail::section_aad(plaintext.id, plaintext.profile, plaintext.required, key_id);
        auto encrypted = encrypt_aes256_gcm(plaintext.document, key, aad,
                                           output.remaining() - detail::encrypted_section_overhead);
        if (const auto* error = std::get_if<TransformError>(&encrypted)) {
            output.fail(*error == TransformError::provider_unavailable ? DocumentErrorCode::provider_unavailable
                      : *error == TransformError::resource_limit ? DocumentErrorCode::resource_limit
                                                                  : DocumentErrorCode::integrity_failure);
        }
        const auto& block = std::get<AesGcmBlock>(encrypted);
        output.number(8, key_id);
        output.append(block.nonce);
        output.append(block.tag);
        output.append(block.ciphertext);
        cipher_lease.release();
        return std::move(output).take();
    });
}

namespace {

template<class Chunk, class SelectCodec>
DocumentResult<std::vector<std::byte>> encode_blob_chunks(
    std::span<const Chunk> chunks, std::size_t max_output_bytes, SelectCodec select_codec,
    const detail::BlobSeal* seal = nullptr, std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {}) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        ProfileOutput output(max_output_bytes, std::move(context));
        const auto length = min_uint_width(max_output_bytes);
        output.bootstrap(Profile::blob, RootKind::list, MetadataWidths{1, 1, length, 1, 1});
        output.feature_envelopes(features);
        output.number(1, seal ? 13 : 10);
        output.number(length, chunks.size());
        if (seal) {
            if (chunks.empty()) {
                output.fail(DocumentErrorCode::invalid_structure);
            }
            output.append(seal->identity);
            output.number(8, seal->key_id);
        }
        std::uint64_t logical_offset = 0;
        for (const auto& chunk : chunks) {
            output.work(1);
            if (chunk.bytes.empty()) {
                output.fail(DocumentErrorCode::invalid_structure);
            }
            if (chunk.bytes.size() > max_output_bytes) {
                output.fail(DocumentErrorCode::resource_limit);
            }
            const auto codec = std::invoke(select_codec, chunk);
            const auto wire_id = detail::blob_codec_id(codec);
            if (!wire_id) {
                output.fail(DocumentErrorCode::unsupported_feature);
            }
            std::vector<std::byte> compressed;
            auto stored = chunk.bytes;
            OperationContext::AllocationLease transform_lease;
            if (codec != CompressionCodec::none) {
                if (output.context()) {
                    detail::require_status(
                        output.context()->charge_work(chunk.bytes.size()), output.position());
                }
                auto transformed = compress(codec, chunk.bytes, output.remaining());
                if (const auto* error = std::get_if<TransformError>(&transformed)) {
                    output.fail(*error == TransformError::provider_unavailable
                                    ? DocumentErrorCode::provider_unavailable
                                    : *error == TransformError::resource_limit
                                        ? DocumentErrorCode::resource_limit
                                        : DocumentErrorCode::integrity_failure);
                }
                compressed = std::get<std::vector<std::byte>>(std::move(transformed));
                if (output.context()) {
                    auto [status, acquired] =
                        OperationContext::AllocationLease::acquire(output.context(), compressed.capacity());
                    detail::require_status(status, output.position());
                    transform_lease = std::move(acquired);
                }
                stored = compressed;
            }
            if (chunk.bytes.size() > std::numeric_limits<std::uint64_t>::max() - logical_offset) {
                output.fail(DocumentErrorCode::resource_limit);
            }
            AesGcmBlock block;
            OperationContext::AllocationLease cipher_lease;
            if (seal) {
                if (output.remaining() < detail::blob_auth_overhead) {
                    output.fail(DocumentErrorCode::resource_limit);
                }
                if (output.context()) {
                    detail::require_status(output.context()->charge_work(stored.size()), output.position());
                    auto [status, acquired] =
                        OperationContext::AllocationLease::acquire(output.context(), stored.size());
                    detail::require_status(status, output.position());
                    cipher_lease = std::move(acquired);
                }
                const auto aad = detail::blob_aad(seal->identity, *wire_id, seal->key_id, chunks.size(),
                                                  logical_offset, stored.size(), chunk.bytes.size());
                auto encrypted = encrypt_aes256_gcm(stored, seal->key, aad,
                                                    output.remaining() - detail::blob_auth_overhead);
                if (const auto* error = std::get_if<TransformError>(&encrypted)) {
                    output.fail(*error == TransformError::provider_unavailable ? DocumentErrorCode::provider_unavailable
                        : *error == TransformError::resource_limit ? DocumentErrorCode::resource_limit
                                                                   : DocumentErrorCode::integrity_failure);
                }
                block = std::get<AesGcmBlock>(std::move(encrypted));
                stored = block.ciphertext;
            }
            output.number(1, *wire_id);
            output.number(length, stored.size());
            output.number(length, chunk.bytes.size());
            output.number(4, crc32c(stored));
            if (seal) {
                output.append(block.nonce);
                output.append(block.tag);
            }
            output.append(stored);
            logical_offset += chunk.bytes.size();
        }
        ReadLimits limits;
        if (seal) {
            limits.blob_key = [seal](std::uint64_t id) {
                return id == seal->key_id ? std::optional{seal->key} : std::nullopt;
            };
        }
        return output.finish(std::move(limits));
    });
}

}  // namespace

DocumentResult<std::vector<std::byte>> encode_blob(
    std::span<const BlobChunkInput> chunks, std::size_t max_output_bytes,
    std::shared_ptr<OperationContext> context) {
    return encode_blob_chunks(chunks, max_output_bytes, [](const BlobChunkInput& chunk) {
        return chunk.compress ? CompressionCodec::zstd : CompressionCodec::none;
    }, nullptr, {}, std::move(context));
}

DocumentResult<std::vector<std::byte>> encode_blob_with_codecs(
    std::span<const BlobCodecChunk> chunks, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, std::shared_ptr<OperationContext> context) {
    return encode_blob_chunks(chunks, max_output_bytes, &BlobCodecChunk::codec, nullptr, features,
                              std::move(context));
}

DocumentResult<std::vector<std::byte>> encode_authenticated_blob(
    std::span<const BlobCodecChunk> chunks, const BlobIdentity& identity, std::uint64_t key_id,
    const Aes256Key& key, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, std::shared_ptr<OperationContext> context) {
    const detail::BlobSeal seal{identity, key, key_id};
    return encode_blob_chunks(chunks, max_output_bytes, &BlobCodecChunk::codec, &seal, features,
                              std::move(context));
}

DocumentResult<std::vector<std::byte>> encode_record_sequence(
    Profile profile, SchemaInfo schema, std::span<const SchemaFieldInput> fields, std::span<const RecordInput> records,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, std::shared_ptr<OperationContext> context) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        ProfileOutput output(max_output_bytes, std::move(context));
        const bool hybrid = layout == SchemaLayout::hybrid_capacity;
        const bool defaults_allowed = layout == SchemaLayout::presence || hybrid;
        const bool presence = defaults_allowed || layout == SchemaLayout::presence_without_defaults;
        if (layout != SchemaLayout::inline_fields && !presence &&
            layout != SchemaLayout::offset_tail && layout != SchemaLayout::capacity) {
            output.fail(DocumentErrorCode::unsupported_feature);
        }
        if (profile != Profile::schema &&
            ((profile != Profile::standard && profile != Profile::packed) ||
             layout != SchemaLayout::inline_fields)) {
            output.fail(DocumentErrorCode::unsupported_feature);
        }
        output.bootstrap(profile, RootKind::list, widths);
        output.feature_envelopes(features);
        output.number(1, static_cast<unsigned>(layout));
        output.number(widths.length, records.size());
        output.number(widths.id, schema.id);
        output.number(widths.length, schema.revision);
        output.number(widths.length, fields.size());
        const bool offset_tail = layout == SchemaLayout::offset_tail;
        const bool capacity = layout == SchemaLayout::capacity || hybrid;
        const bool variable = std::ranges::any_of(fields, [](const SchemaFieldInput& field) {
            return field.fixed_width == 0;
        });
        if (fields.empty() || (offset_tail && !variable) || (profile == Profile::packed && variable)) {
            output.fail(DocumentErrorCode::invalid_structure);
        }
        for (const auto& field : fields) {
            output.work(1);
            output.number(widths.id, field.id);
            output.number(widths.type, static_cast<unsigned>(field.type));
            output.number(widths.length, field.fixed_width);
            if (field.allow_overflow && !capacity) {
                output.fail(DocumentErrorCode::invalid_structure);
            }
            if (presence) {
                output.number(1, (field.optional ? 1u : 0u) | (field.nullable ? 2u : 0u) |
                                     (field.default_value ? 4u : 0u) | (field.allow_overflow ? 8u : 0u));
                if (const auto& fallback = field.default_value) {
                    if (!defaults_allowed || !field.optional || fallback->type != field.type) {
                        output.fail(DocumentErrorCode::invalid_structure);
                    }
                    output.number(widths.length, fallback->bytes.size());
                    output.append(fallback->bytes);
                }
            } else {
                if (field.optional || field.nullable || field.default_value) {
                    output.fail(DocumentErrorCode::invalid_structure);
                }
                if (capacity) {
                    output.number(1, field.allow_overflow);
                }
            }
        }

        std::size_t bitmap_size = 0;
        if (checked_ceil_div<std::size_t>(fields.size(), 8, bitmap_size) != BinaryError::none) {
            output.fail(DocumentErrorCode::resource_limit);
        }
        OperationContext::AllocationLease bitmap_lease;
        if (presence && output.context()) {
            if (bitmap_size > std::numeric_limits<std::size_t>::max() / 2) {
                output.fail(DocumentErrorCode::resource_limit);
            }
            auto [status, acquired] = OperationContext::AllocationLease::acquire(output.context(), 2 * bitmap_size);
            detail::require_status(status, output.position());
            bitmap_lease = std::move(acquired);
        }
        for (const auto record : records) {
            output.work(1);
            if (record.size() != fields.size()) {
                output.fail(DocumentErrorCode::invalid_structure);
            }
            const auto length_offset = output.position();
            const bool envelope = variable || presence || capacity;
            if (envelope) {
                output.number(widths.length, 0);
            }
            const auto record_start = output.position();
            std::vector<std::byte> present(presence ? bitmap_size : 0);
            std::vector<std::byte> valid(presence ? bitmap_size : 0);
            for (std::size_t i = 0; i < fields.size(); ++i) {
                output.checkpoint();
                const auto& field = fields[i];
                const auto& value = record[i];
                if (!value) {
                    if (!presence || !field.optional) {
                        output.fail(DocumentErrorCode::invalid_structure);
                    }
                    continue;
                }
                const bool null = value->type == ValueType::null && field.type != ValueType::null;
                if (null) {
                    if (!presence || !field.nullable || !value->bytes.empty()) {
                        output.fail(DocumentErrorCode::invalid_structure);
                    }
                } else if (value->type != field.type ||
                           (!capacity && field.fixed_width != 0 && value->bytes.size() != field.fixed_width)) {
                    output.fail(DocumentErrorCode::invalid_structure);
                }
                if (presence) {
                    const auto bit = static_cast<std::byte>(1u << (i % 8));
                    present[i / 8] |= bit;
                    if (!null) {
                        valid[i / 8] |= bit;
                    }
                }
            }
            output.append(present);
            output.append(valid);
            if (capacity) {
                const auto payload = [&](std::size_t i) -> std::span<const std::byte> {
                    if (hybrid && (valid[i / 8] & static_cast<std::byte>(1u << (i % 8))) == std::byte{0}) {
                        return {};
                    }
                    return record[i].value().bytes;
                };
                std::size_t tail = 0;
                for (std::size_t i = 0; i < fields.size(); ++i) {
                    output.checkpoint();
                    const auto bytes = payload(i);
                    const auto available = fields[i].fixed_width;
                    const bool overflow = bytes.size() > available;
                    if (overflow && !fields[i].allow_overflow) {
                        output.fail(DocumentErrorCode::invalid_width);
                    }
                    output.number(1, overflow);
                    output.number(widths.length, bytes.size());
                    output.number(widths.offset, overflow ? tail : 0);
                    if (overflow) {
                        if (bytes.size() > std::numeric_limits<std::size_t>::max() - tail) {
                            output.fail(DocumentErrorCode::resource_limit);
                        }
                        tail += bytes.size();
                        output.zeroes(available);
                    } else {
                        output.append(bytes);
                        output.zeroes(available - bytes.size());
                    }
                }
                for (std::size_t i = 0; i < fields.size(); ++i) {
                    output.checkpoint();
                    const auto bytes = payload(i);
                    if (bytes.size() > fields[i].fixed_width) {
                        output.append(bytes);
                    }
                }
            } else if (offset_tail) {
                for (std::size_t i = 0; i < fields.size(); ++i) {
                    output.checkpoint();
                    if (fields[i].fixed_width != 0) {
                        output.append(record[i].value().bytes);
                    }
                }
                std::size_t extent = 0;
                output.number(widths.offset, extent);
                for (std::size_t i = 0; i < fields.size(); ++i) {
                    output.checkpoint();
                    if (fields[i].fixed_width == 0) {
                        const auto size = record[i].value().bytes.size();
                        if (size > output.remaining() || extent > output.remaining() - size) {
                            output.fail(DocumentErrorCode::resource_limit);
                        }
                        extent += size;
                        output.number(widths.offset, extent);
                    }
                }
                for (std::size_t i = 0; i < fields.size(); ++i) {
                    output.checkpoint();
                    if (fields[i].fixed_width == 0) {
                        output.append(record[i].value().bytes);
                    }
                }
            } else {
                for (std::size_t i = 0; i < fields.size(); ++i) {
                    output.checkpoint();
                    if (!record[i] || (presence && (valid[i / 8] & static_cast<std::byte>(1u << (i % 8))) ==
                                                      std::byte{0})) {
                        continue;
                    }
                    const auto bytes = record[i].value().bytes;
                    if (fields[i].fixed_width == 0) {
                        output.number(widths.length, bytes.size());
                    }
                    output.append(bytes);
                }
            }
            if (envelope) {
                output.patch_number(length_offset, widths.length, output.position() - record_start);
            }
        }
        bitmap_lease.release();
        return output.finish();
    });
}

DocumentResult<std::vector<std::byte>> encode_schema_records(
    SchemaInfo schema, std::span<const SchemaFieldInput> fields, std::span<const RecordInput> records,
    SchemaLayout layout, MetadataWidths widths, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, std::shared_ptr<OperationContext> context) {
    return encode_record_sequence(Profile::schema, schema, fields, records, layout, widths, max_output_bytes,
                                  features, std::move(context));
}

namespace {

DocumentResult<std::vector<std::byte>> encode_sequence_body(
    Profile profile, SequenceLayout layout, ValueType element_type,
    std::span<const RecordValueInput> values, std::span<const FieldDefinition> registry,
    MetadataWidths widths, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {}) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        ProfileOutput output(max_output_bytes, std::move(context));
        const bool heterogeneous = layout == SequenceLayout::heterogeneous;
        const bool offsets = layout == SequenceLayout::offsets;
        const bool plain = layout == SequenceLayout::variable || layout == SequenceLayout::fixed ||
                           layout == SequenceLayout::adaptive;
        if (!((profile == Profile::standard && (plain || heterogeneous || offsets)) ||
              (profile == Profile::packed && (plain || layout == SequenceLayout::run_length ||
                                               layout == SequenceLayout::dictionary)))) {
            output.fail(DocumentErrorCode::unsupported_feature);
        }

        const auto null = [&](const RecordValueInput& value) {
            return offsets && element_type != ValueType::null && value.type == ValueType::null;
        };
        output.bootstrap(profile, RootKind::list, widths);
        if (!registry.empty()) {
            output.number(2, detail::list_registry_feature);
            output.number(1, 1);
            const auto extent = output.position();
            output.number(4, 0);
            const auto start = output.position();
            output.number(1, detail::list_registry_version);
            output.number(widths.length, registry.size());
            for (const auto& entry : registry) {
                output.work(1);
                output.number(widths.id, entry.id);
                output.number(widths.type, static_cast<unsigned>(entry.type));
                output.number(widths.length, entry.name.size());
                output.append(std::as_bytes(std::span{entry.name}));
            }
            if (output.position() > detail::max_header_bytes_v1) {
                output.fail(DocumentErrorCode::resource_limit);
            }
            output.patch_number(extent, 4, output.position() - start);
            output.patch_number(14, 2, output.position());
            const std::array reserved{detail::list_registry_feature};
            output.feature_envelopes(features, reserved);
        } else {
            output.feature_envelopes(features);
        }
        output.number(1, static_cast<unsigned>(layout));
        output.number(widths.length, values.size());
        if (!heterogeneous) {
            output.number(widths.type, static_cast<unsigned>(element_type));
            for (const auto& value : values) {
                output.checkpoint();
                if (null(value) ? !value.bytes.empty() : value.type != element_type) {
                    output.fail(DocumentErrorCode::invalid_structure);
                }
            }
        }

        const auto length = widths.length;
        switch (layout) {
            case SequenceLayout::heterogeneous:
            case SequenceLayout::variable:
                for (const auto& value : values) {
                    output.work(1);
                    if (heterogeneous) {
                        output.number(widths.type, static_cast<unsigned>(value.type));
                    }
                    output.number(length, value.bytes.size());
                    output.append(value.bytes);
                }
                break;
            case SequenceLayout::fixed: {
                const auto stride = values.empty() ? std::size_t{1} : values.front().bytes.size();
                if (stride == 0) {
                    output.fail(DocumentErrorCode::invalid_width);
                }
                output.number(length, stride);
                for (const auto& value : values) {
                    output.work(1);
                    if (value.bytes.size() != stride) {
                        output.fail(DocumentErrorCode::invalid_width);
                    }
                    output.append(value.bytes);
                }
                break;
            }
            case SequenceLayout::adaptive:
            case SequenceLayout::run_length: {
                const bool adaptive = layout == SequenceLayout::adaptive;
                const auto count_offset = output.position();
                output.number(length, 0);
                std::size_t count = 0;
                for (std::size_t first = 0; first < values.size();) {
                    output.work(1);
                    const auto bytes = values[first].bytes;
                    auto end = first + 1;
                    while (end < values.size() &&
                           (adaptive ? values[end].bytes.size() == bytes.size()
                                     : std::ranges::equal(values[end].bytes, bytes))) {
                        ++end;
                    }
                    if (adaptive && bytes.empty()) {
                        output.fail(DocumentErrorCode::invalid_width);
                    }
                    output.number(length, end - first);
                    output.number(length, bytes.size());
                    if (adaptive) {
                        for (; first < end; ++first) {
                            output.work(1);
                            output.append(values[first].bytes);
                        }
                    } else {
                        output.append(bytes);
                        first = end;
                    }
                    ++count;
                }
                output.patch_number(count_offset, length, count);
                break;
            }
            case SequenceLayout::offsets: {
                const bool nullable = std::ranges::any_of(values, null);
                output.number(1, nullable);
                if (nullable) {
                    for (std::size_t first = 0; first < values.size();) {
                        output.work(1);
                        const auto count = std::min<std::size_t>(8, values.size() - first);
                        unsigned bitmap = 0;
                        for (std::size_t i = 0; i < count; ++i) {
                            bitmap |= static_cast<unsigned>(!null(values[first + i])) << i;
                        }
                        output.number(1, bitmap);
                        first += count;
                    }
                }
                std::size_t offset = 0;
                output.number(widths.offset, 0);
                for (const auto& value : values) {
                    output.work(1);
                    if (checked_add(offset, value.bytes.size(), offset) != BinaryError::none) {
                        output.fail(DocumentErrorCode::resource_limit);
                    }
                    output.number(widths.offset, offset);
                }
                for (const auto& value : values) {
                    output.work(1);
                    output.append(value.bytes);
                }
                break;
            }
            case SequenceLayout::dictionary: {
                using Bytes = std::span<const std::byte>;
                const auto compare = [](Bytes left, Bytes right) {
                    return std::ranges::lexicographical_compare(left, right);
                };
                std::map<Bytes, std::size_t, decltype(compare)> indices(compare);
                OperationContext::AllocationLease dict_lease;
                if (output.context()) {
                    auto [status, acquired] = OperationContext::AllocationLease::acquire(output.context(), 0);
                    detail::require_status(status, output.position());
                    dict_lease = std::move(acquired);
                }
                const auto count_offset = output.position();
                output.number(length, 0);
                for (const auto& value : values) {
                    output.work(1);
                    if (indices.emplace(value.bytes, indices.size()).second) {
                        if (output.context()) {
                            detail::require_status(
                                dict_lease.add(sizeof(Bytes) + sizeof(std::size_t) * 4), output.position());
                        }
                        output.number(length, value.bytes.size());
                        output.append(value.bytes);
                    }
                }
                output.patch_number(count_offset, length, indices.size());
                for (const auto& value : values) {
                    output.work(1);
                    output.number(widths.id, indices.at(value.bytes));
                }
                break;
            }
        }
        return output.finish();
    });
}

}  // namespace

DocumentResult<std::vector<std::byte>> encode_sequence(
    Profile profile, SequenceLayout layout, ValueType element_type,
    std::span<const RecordValueInput> values, MetadataWidths widths, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, std::shared_ptr<OperationContext> context) {
    return encode_sequence_body(profile, layout, element_type, values, {}, widths, max_output_bytes,
                                features, std::move(context));
}

DocumentResult<std::vector<std::byte>> encode_registered_sequence(
    Profile profile, SequenceLayout layout, ValueType element_type,
    std::span<const RecordValueInput> values, std::span<const FieldDefinition> registry,
    MetadataWidths widths, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, std::shared_ptr<OperationContext> context) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        detail::context_checkpoint(context);
        if (registry.empty()) {
            return DocumentError{DocumentErrorCode::invalid_structure, 0, std::nullopt};
        }
        return encode_sequence_body(profile, layout, element_type, values, registry, widths, max_output_bytes,
                                    features, std::move(context));
    });
}

DocumentResult<std::vector<std::byte>> encode_delta_document(
    DeltaInfo info, std::span<const DeltaEdit> edits, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, std::shared_ptr<OperationContext> context) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        ProfileOutput output(max_output_bytes, std::move(context));
        const auto length_width = min_uint_width(max_output_bytes);
        const auto offset_width = min_uint_width(std::max(info.base_bytes, info.target_bytes));
        output.bootstrap(Profile::delta, RootKind::list,
                         MetadataWidths{1, 1, length_width, 1, offset_width});
        output.feature_envelopes(features);
        output.number(1, 11);
        output.number(length_width, edits.size());
        output.number(offset_width, info.base_bytes);
        output.number(offset_width, info.target_bytes);
        output.append(info.base_digest);
        output.append(info.target_digest);
        for (const auto& edit : edits) {
            output.work(1);
            output.number(offset_width, edit.offset);
            output.number(offset_width, edit.remove_bytes);
            output.number(length_width, edit.inserted.size());
            output.append(edit.inserted);
        }
        return output.finish();
    });
}

DocumentResult<std::vector<std::byte>> repack_sequence(
    const DocumentReader& source, Profile target, SequenceLayout layout, std::size_t max_output_bytes,
    std::shared_ptr<OperationContext> context) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        if (!context) {
            context = source.operation_context();
        }
        detail::context_checkpoint(context);
        const auto info = source.info();
        if (info.root != RootKind::list || source.schema_info() || source.delta_info() ||
            source.blob_size()) {
            return DocumentError{DocumentErrorCode::unsupported_feature, 0, std::nullopt};
        }
        for (const auto& feature : source.features()) {
            if (!feature.required) {
                continue;
            }
            if (feature.id == detail::list_registry_feature ||
                (feature.id == detail::type_registry_feature && target == Profile::standard)) {
                continue;
            }
            return DocumentError{DocumentErrorCode::unsupported_feature, info.header_bytes, std::nullopt};
        }
        const auto decoded = source.list_values(max_output_bytes);
        if (const auto* error = std::get_if<DocumentError>(&decoded)) {
            return *error;
        }
        const auto& stored = std::get<std::vector<FieldValue>>(decoded);
        detail::context_checkpoint(context);

        auto type = stored.empty() ? ValueType::null : stored.front().type;
        if (layout == SequenceLayout::offsets) {
            const auto value = std::ranges::find_if(stored, [](const FieldValue& item) {
                return item.type != ValueType::null;
            });
            if (value != stored.end()) {
                type = value->type;
            }
        }
        OperationContext::AllocationLease values_lease;
        if (context) {
            detail::require_status(context->charge_work(std::max<std::size_t>(1, stored.size())));
            if (stored.size() > std::numeric_limits<std::size_t>::max() / sizeof(RecordValueInput)) {
                return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
            }
            auto [status, acquired] = OperationContext::AllocationLease::acquire(
                context, stored.size() * sizeof(RecordValueInput));
            detail::require_status(status);
            values_lease = std::move(acquired);
        }
        std::vector<RecordValueInput> values;
        values.reserve(stored.size());
        for (const auto& value : stored) {
            detail::context_checkpoint(context);
            values.push_back(RecordValueInput{value.type, value.bytes});
        }
        const MetadataWidths widths{info.id_width, info.type_width, info.length_width,
                                    info.ref_width, info.offset_width};
        return encode_sequence(target, layout, type, values, widths, max_output_bytes,
                               source.features(), std::move(context));
    });
}

}  // namespace ddm
