// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/writer.hpp"
#include "ddm/storage.hpp"

#include "ddm/binary.hpp"
#include "ddm/transform.hpp"
#include "error_boundary.hpp"
#include "section_transform.hpp"
#include "list_registry.hpp"
#include "packed_bits.hpp"
#include "list_scratch.hpp"
#include "blob_codec.hpp"
#include "header.hpp"
#include "reencode.hpp"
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

    std::span<std::byte> zeroes(std::size_t count) {
        checkpoint();
        if (count > remaining()) {
            fail(DocumentErrorCode::resource_limit);
        }
        if (context_) {
            detail::require_status(alloc_lease_.add(count), position());
        }
        bytes_.resize(position() + count);
        return std::span{bytes_}.last(count);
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
        return finish_checked(std::move(limits));
    }

    std::vector<std::byte> finish_checked(ReadLimits limits) {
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

DocumentResult<std::vector<std::byte>> emit_directory(
    Profile profile, RootKind root, std::span<const ContainerSection> sections,
    MetadataWidths widths, std::size_t max_output_bytes, ReadLimits verification,
    std::span<const FeatureEnvelope> features = {}) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        const auto context = verification.context;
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

DocumentResult<std::vector<std::byte>> encode_directory(
    Profile profile, RootKind root, std::span<const ContainerSection> sections,
    std::size_t max_output_bytes, ReadLimits verification,
    std::span<const FeatureEnvelope> features = {},
    std::optional<MetadataWidths> current_widths = std::nullopt,
    WidthGrowthPolicy policy = WidthGrowthPolicy::reencode) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        const auto context = verification.context;
        detail::context_checkpoint(context);
        const auto plan = detail::plan_container_widths_impl(
            sections, features, current_widths, policy, max_output_bytes, context);
        if (const auto* error = std::get_if<DocumentError>(&plan)) {
            return *error;
        }
        const auto& outcome = std::get<WidthPlanOutcome>(plan);
        if (outcome.action == WidthPlanAction::reject) {
            return *outcome.reason;
        }
        return emit_directory(profile, root, sections, outcome.planned_widths,
                              max_output_bytes, std::move(verification), features);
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

namespace {

struct PreparedContainerMutation {
    DocumentReader reader;
    std::vector<ContainerSection> sections;
    WidthPlanOutcome outcome;
    OperationContext::AllocationLease scratch_lease;
};

DocumentResult<PreparedContainerMutation> prepare_container_mutation(
    std::span<const std::byte> source,
    std::span<const ContainerMutation> changes,
    std::span<const std::uint64_t> order,
    WidthGrowthPolicy policy,
    std::size_t max_output_bytes,
    const ReadLimits& verification) {
    return detail::translate_document_result([&]() -> DocumentResult<PreparedContainerMutation> {
        using Code = DocumentErrorCode;
        const auto context = verification.context;
        detail::context_checkpoint(context);
        if (changes.size() > verification.max_fields || order.size() > verification.max_fields) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        auto opened = DocumentReader::open_memory(source, verification);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        auto reader = std::get<DocumentReader>(std::move(opened));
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
        const auto info = reader.info();
        const MetadataWidths current{info.id_width, info.type_width, info.length_width,
                                     info.ref_width, info.offset_width};
        const auto planned = detail::plan_container_widths_impl(
            result, reader.features(), current, policy, max_output_bytes, context);
        if (const auto* err = std::get_if<DocumentError>(&planned)) {
            return *err;
        }
        return PreparedContainerMutation{
            std::move(reader),
            std::move(result),
            std::get<WidthPlanOutcome>(planned),
            std::move(scratch_lease),
        };
    });
}

}  // namespace

DocumentResult<WidthPlanOutcome> plan_container_mutation(
    std::span<const std::byte> source, std::span<const ContainerMutation> changes,
    std::span<const std::uint64_t> order, WidthGrowthPolicy policy,
    std::size_t max_output_bytes, ReadLimits verification) {
    return detail::translate_document_result([&]() -> DocumentResult<WidthPlanOutcome> {
        auto prepared = prepare_container_mutation(
            source, changes, order, policy, max_output_bytes, verification);
        if (const auto* error = std::get_if<DocumentError>(&prepared)) {
            return *error;
        }
        return std::move(std::get<PreparedContainerMutation>(prepared).outcome);
    });
}

DocumentResult<std::vector<std::byte>> mutate_container(
    std::span<const std::byte> source, std::span<const ContainerMutation> changes,
    std::span<const std::uint64_t> order, WidthGrowthPolicy policy,
    std::size_t max_output_bytes, ReadLimits verification) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        auto prepared_res = prepare_container_mutation(
            source, changes, order, policy, max_output_bytes, verification);
        if (const auto* error = std::get_if<DocumentError>(&prepared_res)) {
            return *error;
        }
        auto prepared = std::get<PreparedContainerMutation>(std::move(prepared_res));
        if (prepared.outcome.action == WidthPlanAction::reject) {
            return *prepared.outcome.reason;
        }
        return emit_directory(Profile::container, RootKind::sections, prepared.sections,
                              prepared.outcome.planned_widths, max_output_bytes,
                              std::move(verification), prepared.reader.features());
    });
}

DocumentResult<std::vector<std::byte>> mutate_container(
    std::span<const std::byte> source, std::span<const ContainerMutation> changes,
    std::span<const std::uint64_t> order, std::size_t max_output_bytes, ReadLimits verification) {
    return mutate_container(source, changes, order, WidthGrowthPolicy::reencode,
                            max_output_bytes, std::move(verification));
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

namespace {

void write_record_frames(ProfileOutput& output, std::span<const SchemaFieldInput> fields,
                         std::span<const RecordInput> records, SchemaLayout layout, MetadataWidths widths) {
    const bool hybrid = layout == SchemaLayout::hybrid_capacity;
    const bool presence = layout == SchemaLayout::presence_without_defaults || layout == SchemaLayout::presence || hybrid;
    const bool capacity = layout == SchemaLayout::capacity || hybrid;
    const bool offset_tail = layout == SchemaLayout::offset_tail;
    const bool variable = std::ranges::any_of(fields, [](const auto& field) { return field.fixed_width == 0; });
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
}

struct CheckedRow {
    DocumentReader reader;
    std::vector<RecordFieldExtent> extents;
    std::size_t position;

    SchemaValueRef reference(std::uint64_t row) const {
        const auto schema = *reader.schema_layout();
        const auto& field = schema.fields[position];
        const auto& extent = extents[position];
        if (reader.version() != FormatVersion{1, 1} || (schema.mode != 9 && schema.mode != 12)) {
            throw DocumentError{DocumentErrorCode::unsupported_feature, 0, field.id};
        }
        if (extent.storage != RecordStorage::payload || field.type_id == static_cast<unsigned>(ValueType::null)) {
            throw DocumentError{DocumentErrorCode::constraint_violation, 0, field.id};
        }
        // record_extents validates the marker, permission, padding and tail.
        // Only a validated spill can exceed the declared capacity.
        return {schema.logical, row, field.id, extent.length > field.width, extent.offset, extent.length};
    }
};

CheckedRow check_row(std::span<const std::byte> source, std::uint64_t row, std::uint64_t field_id,
                     const ReadLimits& limits) {
    auto opened = DocumentReader::open_memory(source, limits);
    if (auto* error = std::get_if<DocumentError>(&opened)) throw *error;
    auto& reader = std::get<DocumentReader>(opened);
    const auto schema = reader.schema_layout();
    if (!schema || schema->profile != Profile::schema) {
        throw DocumentError{DocumentErrorCode::unsupported_feature, 0, field_id};
    }
    if (auto error = reader.validate_all()) throw *error;
    const auto fields = schema->fields;
    const auto found = std::ranges::find(fields, field_id, &SchemaFieldLayout::id);
    if (row >= reader.info().entry_count || found == fields.end()) {
        throw DocumentError{DocumentErrorCode::constraint_violation, 0, field_id};
    }
    auto locations = reader.record_extents(row);
    if (auto* error = std::get_if<DocumentError>(&locations)) throw *error;
    const auto position = static_cast<std::size_t>(found - fields.begin());
    return {std::move(reader), std::get<std::vector<RecordFieldExtent>>(std::move(locations)), position};
}

struct PlacementGuard {
    SchemaValueRef expected;
    SchemaOverflowPolicy policy;
};

DocumentResult<std::vector<std::byte>> rewrite_schema_field(
    std::span<const std::byte> source, std::uint64_t row, std::uint64_t field_id,
    std::optional<RecordValueInput> replacement, std::size_t max_output_bytes, ReadLimits limits,
    std::optional<PlacementGuard> guard) {
    using Result = DocumentResult<std::vector<std::byte>>;
    return detail::translate_document_result([&]() -> Result {
        const auto checked = check_row(source, row, field_id, limits);
        const auto& reader = checked.reader;
        const auto schema = reader.schema_layout();
        const auto fields = schema->fields;
        if (guard) {
            using Code = DocumentErrorCode;
            const auto& field = fields[checked.position];
            const auto actual = checked.reference(row);
            const auto& expected = guard->expected;
            if (actual.schema.id != expected.schema.id || actual.schema.revision != expected.schema.revision ||
                actual.overflow != expected.overflow || actual.offset != expected.offset ||
                actual.length != expected.length) {
                return DocumentError{Code::conflict, actual.offset, field_id};
            }
            if (!replacement || replacement->type != static_cast<ValueType>(field.type_id)) {
                return DocumentError{Code::invalid_structure, actual.offset, field_id};
            }
            if (replacement->bytes.size() > limits.max_value_bytes) {
                return DocumentError{Code::resource_limit, actual.offset, field_id};
            }
            const bool spill = replacement->bytes.size() > field.width;
            const bool permitted = (field.flags & (schema->mode == 9 ? 1u : 8u)) != 0;
            if ((spill && !permitted) || (guard->policy == SchemaOverflowPolicy::overflow_ref && !spill) ||
                (guard->policy == SchemaOverflowPolicy::relocate && !actual.overflow)) {
                return DocumentError{Code::constraint_violation, actual.offset, field_id};
            }
        }
        constexpr auto per_field = sizeof(SchemaFieldInput) + sizeof(std::optional<RecordValueInput>);
        if (fields.size() > limits.max_reader_allocation_bytes / per_field) {
            return DocumentError{DocumentErrorCode::resource_limit, 0, field_id};
        }
        auto [status, lease] = OperationContext::AllocationLease::acquire(
            limits.context, fields.size() * per_field);
        detail::require_status(status);
        const auto layout = static_cast<SchemaLayout>(schema->mode);
        const bool capacity = layout == SchemaLayout::capacity;
        std::vector<SchemaFieldInput> descriptors;
        descriptors.reserve(fields.size());
        std::vector<std::optional<RecordValueInput>> cells(fields.size());
        for (std::size_t i = 0; i < fields.size(); ++i) {
            detail::context_checkpoint(limits.context);
            const auto& field = fields[i];
            const auto type = static_cast<ValueType>(field.type_id);
            std::size_t width = 0;
            if (narrow_to_size(field.width, width) != BinaryError::none) {
                return DocumentError{DocumentErrorCode::invalid_width, 0, field.id};
            }
            // Mode 9 uses bit 0 for overflow. Mode 12 uses it for presence.
            descriptors.push_back({field.id, type, width, !capacity && (field.flags & 1) != 0,
                                   (field.flags & 2) != 0, {}, (field.flags & (capacity ? 1u : 8u)) != 0});
            const auto& extent = checked.extents[i];
            if (field.id == field_id) {
                cells[i] = replacement;
            } else if (extent.storage == RecordStorage::null_value) {
                cells[i] = RecordValueInput{ValueType::null, {}};
            } else if (extent.storage == RecordStorage::payload) {
                cells[i] = RecordValueInput{type, source.subspan(
                    static_cast<std::size_t>(extent.offset), static_cast<std::size_t>(extent.length))};
            }
        }
        const auto boundary = [&](std::uint64_t index) {
            const auto offset = reader.record_boundary(index);
            if (const auto* problem = std::get_if<DocumentError>(&offset)) {
                throw *problem;
            }
            return static_cast<std::size_t>(std::get<std::uint64_t>(offset));
        };
        const auto start = boundary(row);
        const auto end = boundary(row + 1);
        const auto info = reader.info();
        const MetadataWidths widths{info.id_width, info.type_width, info.length_width,
                                    info.ref_width, info.offset_width};
        const auto limit = std::min<std::uint64_t>(max_output_bytes, limits.max_file_bytes);
        ProfileOutput output(static_cast<std::size_t>(limit), limits.context);
        output.work(source.size() - (end - start));
        output.append(source.first(start));
        const std::array records{RecordInput{cells}};
        write_record_frames(output, descriptors, records, layout, widths);
        output.append(source.subspan(end));
        return output.finish_checked(std::move(limits));
    });
}

}  // namespace

DocumentResult<SchemaValueRef> resolve_schema_value(
    std::span<const std::byte> source, std::uint64_t row, std::uint64_t field_id, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<SchemaValueRef> {
        return check_row(source, row, field_id, limits).reference(row);
    });
}

DocumentResult<std::vector<std::byte>> replace_schema_value(
    std::span<const std::byte> source, SchemaValueRef expected, RecordValueInput replacement,
    SchemaOverflowPolicy policy, std::size_t max_output_bytes, ReadLimits limits) {
    if (policy != SchemaOverflowPolicy::overflow_ref && policy != SchemaOverflowPolicy::relocate) {
        return DocumentError{DocumentErrorCode::invalid_structure, 0, expected.field_id};
    }
    return rewrite_schema_field(source, expected.row, expected.field_id, replacement, max_output_bytes,
                                std::move(limits), PlacementGuard{expected, policy});
}

DocumentResult<std::vector<std::byte>> replace_schema_field(
    std::span<const std::byte> source, std::uint64_t row, std::uint64_t field_id,
    std::optional<RecordValueInput> replacement, std::size_t max_output_bytes, ReadLimits limits) {
    return rewrite_schema_field(source, row, field_id, replacement, max_output_bytes, std::move(limits), std::nullopt);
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

        write_record_frames(output, fields, records, layout, widths);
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

void write_declaration(ProfileOutput& output, const FieldDefinition& entry,
                       MetadataWidths widths, std::size_t header_cap) {
    output.work(1);
    output.number(widths.id, entry.id);
    output.number(widths.type, static_cast<unsigned>(entry.type));
    output.number(widths.length, entry.name.size());
    if (output.position() > header_cap || entry.name.size() > header_cap - output.position())
        output.fail(DocumentErrorCode::resource_limit);
    output.append(std::as_bytes(std::span{entry.name}));
}

void write_declarations(ProfileOutput& output, std::span<const FieldDefinition> registry,
                        MetadataWidths widths, std::size_t header_cap) {
    for (const auto& entry : registry) {
        write_declaration(output, entry, widths, header_cap);
    }
    if (output.position() > header_cap) {
        output.fail(DocumentErrorCode::resource_limit);
    }
}

void write_list_registry(ProfileOutput& output, std::span<const FieldDefinition> registry,
                         MetadataWidths widths, std::size_t header_cap) {
    output.number(2, detail::list_registry_feature);
    output.number(1, 1);
    const auto extent = output.position();
    output.number(4, 0);
    const auto start = output.position();
    output.number(1, detail::list_registry_version);
    output.number(widths.length, registry.size());
    write_declarations(output, registry, widths, header_cap);
    output.patch_number(extent, 4, output.position() - start);
    output.patch_number(14, 2, output.position());
}

DocumentResult<std::vector<std::byte>> encode_sequence_body(
    Profile profile, SequenceLayout layout, ValueType element_type,
    std::span<const RecordValueInput> values, std::span<const FieldDefinition> registry,
    MetadataWidths widths, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {},
    FormatVersion version = {1, 1},
    ReadLimits verification = {},
    std::span<const FeatureEnvelope> preceding_registry = {}) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        ProfileOutput output(max_output_bytes, std::move(context));
        const bool heterogeneous = layout == SequenceLayout::heterogeneous;
        const bool offsets = layout == SequenceLayout::offsets;
        const bool plain = layout == SequenceLayout::variable || layout == SequenceLayout::fixed ||
                           layout == SequenceLayout::adaptive;
        if (!((profile == Profile::standard && (plain || heterogeneous || offsets)) ||
              (profile == Profile::packed && (plain || layout == SequenceLayout::run_length ||
                                               layout == SequenceLayout::bit_packed || layout == SequenceLayout::dictionary)))) {
            output.fail(DocumentErrorCode::unsupported_feature);
        }

        const auto null = [&](const RecordValueInput& value) {
            return offsets && element_type != ValueType::null && value.type == ValueType::null;
        };
        output.bootstrap(profile, RootKind::list, widths, version);
        if (!registry.empty()) {
            output.feature_envelopes(preceding_registry);
            write_list_registry(output, registry, widths, detail::max_header_bytes_v1);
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
                    while (end < values.size()) {
                        const auto next = values[end].bytes;
                        if (!adaptive) output.work();
                        if (next.size() != bytes.size()) break;
                        if (!adaptive) {
                            output.work(bytes.size());
                            if (!std::ranges::equal(next, bytes)) break;
                        }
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
            case SequenceLayout::bit_packed: {
                if (element_type != ValueType::unsigned_integer) {
                    output.fail(DocumentErrorCode::invalid_structure);
                }
                const auto read_uint = [&](const RecordValueInput& item) {
                    output.work(item.bytes.size());
                    std::uint64_t value = 0;
                    if (narrow_uint_le(item.bytes, value) != BinaryError::none) {
                        output.fail(DocumentErrorCode::invalid_width);
                    }
                    return value;
                };
                std::uint64_t largest = 0;
                for (const auto& item : values) {
                    largest = std::max(largest, read_uint(item));
                }
                const auto bits = std::max<std::size_t>(1, static_cast<std::size_t>(std::bit_width(largest)));
                std::size_t extent = 0, bytes = 0;
                if (checked_mul(values.size(), bits, extent) != BinaryError::none ||
                    checked_ceil_div<std::size_t>(extent, 8, bytes) != BinaryError::none) {
                    output.fail(DocumentErrorCode::resource_limit);
                }
                output.number(1, bits);
                output.work(extent);
                auto packed = output.zeroes(bytes);
                std::size_t position = 0;
                for (const auto& item : values) {
                    detail::append_uint_bits(packed, position, read_uint(item), bits);
                }
                break;
            }
            case SequenceLayout::dictionary: {
                using Bytes = std::span<const std::byte>;
                // Bound each tree comparison before inspecting a common prefix,
                // including lookups during the index emission pass.
                const auto compare = [&output](Bytes left, Bytes right) {
                    output.work();
                    output.work(std::min(left.size(), right.size()));
                    return std::ranges::lexicographical_compare(left, right);
                };
                OperationContext::AllocationLease dict_lease;
                std::map<Bytes, std::size_t, decltype(compare)> indices(compare);
                if (output.context()) {
                    auto [status, acquired] = OperationContext::AllocationLease::acquire(output.context(), 0);
                    detail::require_status(status, output.position());
                    dict_lease = std::move(acquired);
                }
                const auto count_offset = output.position();
                output.number(length, 0);
                for (const auto& value : values) {
                    output.work(1);
                    const auto next = indices.lower_bound(value.bytes);
                    if (next == indices.end() || compare(value.bytes, next->first)) {
                        if (output.context()) {
                            constexpr auto node = sizeof(decltype(indices)::value_type) + 4 * sizeof(void*);
                            detail::require_status(dict_lease.add(node), output.position());
                        }
                        indices.emplace_hint(next, value.bytes, indices.size());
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
        return output.finish(std::move(verification));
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

DocumentResult<std::vector<std::byte>> edit_list_registry(
    std::span<const std::byte> source, std::span<const FieldDefinition> declarations,
    std::span<const FieldRename> renames, std::size_t max_output_bytes, ReadLimits limits) {
    using Code = DocumentErrorCode;
    using Result = DocumentResult<std::vector<std::byte>>;
    return detail::translate_document_result([&]() -> Result {
        detail::context_checkpoint(limits.context);
        const auto opened = DocumentReader::open_memory(source, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) return *error;
        const auto& reader = std::get<DocumentReader>(opened);
        const auto info = reader.info();
        if (reader.version() != FormatVersion{1, 1} || info.root != RootKind::list ||
            (info.profile != Profile::standard && info.profile != Profile::packed) || reader.schema_info())
            return DocumentError{Code::unsupported_feature, 13, std::nullopt};
        if (const auto error = reader.validate_all()) return *error;

        const auto ceiling = std::min<std::uint64_t>(max_output_bytes, limits.max_file_bytes);
        ProfileOutput output(static_cast<std::size_t>(ceiling), limits.context);
        if (declarations.empty() && renames.empty()) {
            output.append(source);
            return std::move(output).take();
        }

        const auto features = reader.features();
        const auto slot = std::ranges::find(features, detail::list_registry_feature, &FeatureEnvelope::id);
        if (slot != features.end() && !slot->required)
            return DocumentError{Code::unsupported_feature, info.header_bytes, std::nullopt};

        const auto original = reader.field_registry();
        const auto header_cap = std::min(limits.max_header_bytes, detail::max_header_bytes_v1);
        const auto entry_size = info.id_width + info.type_width + info.length_width;
        if (declarations.size() > limits.max_fields - original.size() ||
            declarations.size() > header_cap / entry_size || renames.size() > limits.max_fields)
            output.fail(Code::resource_limit);
        const auto count = original.size() + declarations.size();
        if (count > header_cap / entry_size) output.fail(Code::resource_limit);

        auto [status, lease] = OperationContext::AllocationLease::acquire(
            limits.context, count * sizeof(FieldDefinition) + original.size());
        detail::require_status(status);
        std::vector<FieldDefinition> fields;
        fields.reserve(count);
        for (const auto& field : original) {
            output.work();
            fields.push_back({field.id, field.name, static_cast<ValueType>(field.type_id)});
        }
        std::vector<unsigned char> renamed(original.size());
        for (const auto& rename : renames) {
            output.work();
            const auto* entry = reader.field_definition(rename.id);
            if (!entry) return DocumentError{Code::invalid_structure, 0, rename.id};
            const auto index = static_cast<std::size_t>(entry - original.data());
            if (renamed[index]) return DocumentError{Code::invalid_structure, 0, rename.id};
            renamed[index] = 1;
            fields[index].name = rename.name;
        }
        fields.insert(fields.end(), declarations.begin(), declarations.end());

        // Split at the existing required envelope, or append a new one.
        // Copy the mode and all frames verbatim, including noncanonical widths.
        const auto before = static_cast<std::size_t>(slot - features.begin());
        const MetadataWidths widths{info.id_width, info.type_width, info.length_width,
                                    info.ref_width, info.offset_width};
        output.bootstrap(info.profile, info.root, widths, reader.version());
        output.feature_envelopes(features.first(before));
        write_list_registry(output, fields, widths, header_cap);
        if (slot != features.end()) output.feature_envelopes(features.subspan(before + 1));
        if (output.position() > header_cap) output.fail(Code::resource_limit);
        output.append(source.subspan(static_cast<std::size_t>(info.header_bytes)));
        // The normal parser checks duplicate IDs, names and custom references
        // in the final declaration context before any bytes are returned.
        return output.finish_checked(std::move(limits));
    });
}

namespace {

DocumentReader type_edit_root(std::span<const std::byte> source, ReadLimits limits) {
    using Code = DocumentErrorCode;
    detail::context_checkpoint(limits.context);
    auto opened = DocumentReader::open_memory(source, std::move(limits));
    if (const auto* error = std::get_if<DocumentError>(&opened)) throw *error;
    const auto& reader = std::get<DocumentReader>(opened);
    const auto info = reader.info();
    if (reader.version() != FormatVersion{1, 1} || info.profile != Profile::standard ||
        info.root != RootKind::fields)
        throw DocumentError{Code::unsupported_feature, 13, std::nullopt};
    if (const auto error = reader.validate_all()) throw *error;
    if (info.type_width < 2) throw DocumentError{Code::invalid_width, 9, std::nullopt};
    return std::get<DocumentReader>(std::move(opened));
}

DocumentReader type_edit_destination(std::span<const std::byte> source,
                                     std::optional<TypeRegistryIdentity> expected,
                                     TypeRegistryIdentity target, const ReadLimits& limits) {
    using Code = DocumentErrorCode;
    auto reader = type_edit_root(source, limits);
    const auto info = reader.info();
    const auto current = reader.type_registry();
    const auto features = reader.features();
    const auto slot = std::ranges::find(features, detail::type_registry_feature, &FeatureEnvelope::id);
    if (slot != features.end() && !slot->required)
        throw DocumentError{Code::unsupported_feature, info.header_bytes, std::nullopt};
    if (current.has_value() != expected.has_value() ||
        (current && (expected->id != current->id || expected->revision != current->revision ||
                     target.id != current->id)))
        throw DocumentError{Code::conflict, info.header_bytes, std::nullopt};
    return reader;
}

std::vector<std::byte> write_type_update(
    std::span<const std::byte> source, const DocumentReader& reader, TypeRegistryIdentity target,
    std::span<const TypeDefinition> additions, std::span<const StandardField> fields,
    std::size_t max_output_bytes, ReadLimits limits) {
    using Code = DocumentErrorCode;
    const auto info = reader.info();
    const auto features = reader.features();
    const auto ceiling = std::min<std::uint64_t>(max_output_bytes, limits.max_file_bytes);
    ProfileOutput output(static_cast<std::size_t>(ceiling), limits.context);
    const auto old_types = reader.type_definitions();
    const auto original = reader.field_registry();
    const auto cap = std::min(limits.max_header_bytes, detail::max_header_bytes_v1);
    if (additions.size() > limits.max_fields - old_types.size() ||
        fields.size() > limits.max_fields - original.size() ||
        additions.size() > cap / detail::type_entry_bytes || fields.size() > cap / 3)
        output.fail(Code::resource_limit);

    // Both inputs must be ordered for merge. The registry encoder rejects
    // duplicate local IDs and identity tuples across the combined table.
    const auto count = old_types.size() + additions.size();
    output.work(count);
    if (!std::ranges::is_sorted(additions, {}, &TypeDefinition::local_id))
        output.fail(Code::invalid_structure);
    auto [status, lease] = OperationContext::AllocationLease::acquire(
        limits.context, count * sizeof(TypeDefinition));
    detail::require_status(status);
    std::vector<TypeDefinition> types(count);
    std::ranges::merge(old_types, additions, types.begin(), {},
                       &TypeDefinition::local_id, &TypeDefinition::local_id);
    auto encoded = detail::stage_type_registry(target, types, cap, lease);
    if (const auto* error = std::get_if<DocumentError>(&encoded)) throw *error;
    const auto& table = std::get<FeatureEnvelope>(encoded);

    const MetadataWidths widths{info.id_width, info.type_width, info.length_width,
                                info.ref_width, info.offset_width};
    output.bootstrap(info.profile, info.root, widths, reader.version());
    output.patch_number(detail::bootstrap_size, widths.length, original.size() + fields.size());
    for (const auto& field : original)
        write_declaration(output, {field.id, field.name, static_cast<ValueType>(field.type_id)}, widths, cap);
    for (const auto& field : fields)
        write_declaration(output, {field.id, field.name, field.type}, widths, cap);

    for (const auto& feature : features) {
        const auto& entry = feature.id == table.id ? table : feature;
        output.feature_envelopes(std::span{&entry, 1});
    }
    if (!reader.type_registry()) output.feature_envelopes(std::span{&table, 1});
    if (output.position() > cap) output.fail(Code::resource_limit);

    // Full source validation proves the count and extent of the old frames.
    output.number(widths.length, info.entry_count + fields.size());
    output.append(source.subspan(static_cast<std::size_t>(info.header_bytes) + widths.length));
    for (const auto& field : fields) {
        output.work();
        if (field.bytes.size() > limits.max_value_bytes) output.fail(Code::resource_limit);
        output.number(widths.id, field.id);
        output.number(widths.length, field.bytes.size());
        output.append(field.bytes);
    }
    return output.finish_checked(std::move(limits));
}

}  // namespace

DocumentResult<std::vector<std::byte>> declare_standard_types(
    std::span<const std::byte> source, std::optional<TypeRegistryIdentity> expected,
    TypeRegistryIdentity target, std::span<const TypeDefinition> additions,
    std::span<const StandardField> fields, std::size_t max_output_bytes, ReadLimits limits) {
    using Code = DocumentErrorCode;
    using Result = DocumentResult<std::vector<std::byte>>;
    return detail::translate_document_result([&]() -> Result {
        const auto reader = type_edit_destination(source, expected, target, limits);
        if (additions.empty()) return DocumentError{Code::invalid_structure, 0, std::nullopt};
        return write_type_update(source, reader, target, additions, fields, max_output_bytes, std::move(limits));
    });
}

DocumentResult<std::vector<std::byte>> merge_standard_types(
    std::span<const std::byte> destination, std::span<const std::byte> donor,
    ScalarRegistryMerge request, std::size_t max_output_bytes, ReadLimits limits) {
    using Code = DocumentErrorCode;
    using Result = DocumentResult<std::vector<std::byte>>;
    return detail::translate_document_result([&]() -> Result {
        const auto reader = type_edit_destination(destination, request.expected_destination, request.target, limits);
        auto donor_limits = limits;
        donor_limits.index_fields = !request.fields.empty();
        const auto incoming = type_edit_root(donor, std::move(donor_limits));
        const auto registry = incoming.type_registry();
        if (!registry || incoming.features().size() != 1)
            return DocumentError{Code::unsupported_feature, incoming.info().header_bytes, std::nullopt};
        if (registry->id != request.expected_donor.id || registry->revision != request.expected_donor.revision)
            return DocumentError{Code::conflict, incoming.info().header_bytes, std::nullopt};

        const auto types = incoming.type_definitions();
        if (request.types.size() != types.size() || request.fields.size() > incoming.field_registry().size())
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        if (request.fields.size() > limits.max_fields - reader.field_registry().size())
            return DocumentError{Code::resource_limit, 0, std::nullopt};

        // Both counts are bounded by the donor's validated 16-bit header.
        const auto bytes = types.size() * sizeof(TypeDefinition) +
                           request.fields.size() * (sizeof(StandardField) + sizeof(ByteView));
        auto [status, lease] = OperationContext::AllocationLease::acquire(limits.context, bytes);
        detail::require_status(status);
        std::vector<TypeDefinition> additions;
        additions.reserve(types.size());
        for (std::size_t i = 0; i < types.size(); ++i) {
            detail::context_checkpoint(limits.context);
            if (limits.context) detail::require_status(limits.context->charge_work(1));
            auto type = types[i];
            const auto mapping = request.types[i];
            if (mapping.donor != type.local_id || mapping.destination < 256)
                return DocumentError{Code::invalid_structure, 0, std::nullopt};
            if (type.base > ValueType::duration)
                return DocumentError{Code::unsupported_feature, 0, std::nullopt};
            if (const auto* existing = reader.type_definition(mapping.destination)) {
                if (existing->name_space != type.name_space || existing->stable_id != type.stable_id ||
                    existing->revision != type.revision || existing->base != type.base)
                    return DocumentError{Code::conflict, 0, std::nullopt};
            } else {
                type.local_id = mapping.destination;
                additions.push_back(type);
            }
        }
        // The shared encoder also checks duplicate destinations and identities
        // across the sorted additions and the existing destination table.
        std::ranges::sort(additions, {}, &TypeDefinition::local_id);

        std::vector<ByteView> payloads;
        std::vector<StandardField> fields;
        payloads.reserve(request.fields.size());
        fields.reserve(request.fields.size());
        for (std::size_t i = 0; i < request.fields.size(); ++i) {
            const auto mapping = request.fields[i];
            detail::context_checkpoint(limits.context);
            if (limits.context) detail::require_status(limits.context->charge_work(1));
            const auto* field = incoming.field_definition(mapping.donor);
            if (!field || (i != 0 && mapping.donor <= request.fields[i - 1].donor))
                return DocumentError{Code::invalid_structure, 0, mapping.donor};
            const auto* type = incoming.type_definition(field->type_id);
            if (!type || (type->base == ValueType::decimal &&
                          incoming.info().length_width != reader.info().length_width))
                return DocumentError{Code::unsupported_feature, 0, mapping.donor};
            auto result = incoming.field_view(mapping.donor);
            if (const auto* error = std::get_if<DocumentError>(&result)) return *error;
            auto& value = std::get<std::optional<FieldValueView>>(result);
            if (!value) return DocumentError{Code::invalid_structure, 0, mapping.donor};
            const auto index = static_cast<std::size_t>(type - types.data());
            const auto mapped = static_cast<ValueType>(request.types[index].destination);
            payloads.push_back(std::move(value->payload));
            fields.push_back({mapping.destination, field->name, mapped, payloads.back().bytes()});
        }
        return write_type_update(destination, reader, request.target, additions, fields,
                                 max_output_bytes, std::move(limits));
    });
}

DocumentResult<std::vector<std::byte>> remove_unused_fields(
    std::span<const std::byte> source, std::span<const std::uint64_t> ids,
    std::size_t max_output_bytes, ReadLimits limits) {
    using Code = DocumentErrorCode;
    using Result = DocumentResult<std::vector<std::byte>>;
    return detail::translate_document_result([&]() -> Result {
        detail::context_checkpoint(limits.context);
        const auto opened = DocumentReader::open_memory(source, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) return *error;
        const auto& reader = std::get<DocumentReader>(opened);
        const auto info = reader.info();
        const bool fields = info.profile == Profile::standard && info.root == RootKind::fields;
        const bool list = reader.version() == FormatVersion{1, 1} && info.root == RootKind::list &&
                          (info.profile == Profile::standard || info.profile == Profile::packed);
        if ((!fields && !list) || reader.schema_info())
            return DocumentError{Code::unsupported_feature, 13, std::nullopt};
        if (const auto error = reader.validate_all()) return *error;

        const auto ceiling = std::min<std::uint64_t>(max_output_bytes, limits.max_file_bytes);
        ProfileOutput output(static_cast<std::size_t>(ceiling), limits.context);
        if (ids.empty()) {
            output.append(source);
            return std::move(output).take();
        }
        // Opaque features may depend on a declaration even if no value uses it.
        const auto features = reader.features();
        for (const auto& feature : features) {
            output.work();
            if (!feature.required || (feature.id != detail::type_registry_feature &&
                                      feature.id != detail::list_registry_feature))
                return DocumentError{Code::unsupported_feature, info.header_bytes, std::nullopt};
        }

        if (ids.size() > limits.max_fields) output.fail(Code::resource_limit);
        const auto original = reader.field_registry();
        // Each slot occupies at least three bytes in the validated 16-bit header.
        auto [status, lease] = OperationContext::AllocationLease::acquire(
            limits.context, original.size() * (sizeof(FieldDefinition) + 1));
        detail::require_status(status);
        std::vector<unsigned char> removed(original.size());
        for (const auto id : ids) {
            output.work();
            const auto* entry = reader.field_definition(id);
            if (!entry) return DocumentError{Code::invalid_structure, 0, id};
            const auto index = static_cast<std::size_t>(entry - original.data());
            if (removed[index]) return DocumentError{Code::invalid_structure, 0, id};
            removed[index] = 1;
        }
        std::vector<FieldDefinition> keep;
        keep.reserve(original.size() - ids.size());
        for (std::size_t i = 0; i < original.size(); ++i) {
            output.work();
            if (removed[i]) continue;
            const auto& field = original[i];
            keep.push_back({field.id, field.name, static_cast<ValueType>(field.type_id)});
        }

        const MetadataWidths widths{info.id_width, info.type_width, info.length_width,
                                    info.ref_width, info.offset_width};
        output.bootstrap(info.profile, info.root, widths, reader.version());
        if (fields) {
            output.patch_number(detail::bootstrap_size, widths.length, keep.size());
            write_declarations(output, keep, widths, limits.max_header_bytes);
            output.patch_number(14, 2, output.position());
        }
        for (const auto& feature : features) {
            if (feature.id != detail::list_registry_feature)
                output.feature_envelopes(std::span{&feature, 1});
            else if (!keep.empty())
                write_list_registry(output, keep, widths, limits.max_header_bytes);
        }
        // The unchanged body must still resolve every ID, including RECORD
        // members below dynamic values. Validate it before charging output.
        output.append(source.subspan(static_cast<std::size_t>(info.header_bytes)));
        return output.finish_checked(std::move(limits));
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
    return repack_sequence_bounded(source, target, layout,
                                   {max_output_bytes, max_output_bytes}, std::move(context));
}

DocumentResult<std::vector<std::byte>> repack_sequence_bounded(
    const DocumentReader& source, Profile target, SequenceLayout layout, SequenceBudgets budgets,
    std::shared_ptr<OperationContext> context) {
    const auto max_output_bytes = budgets.max_output_bytes;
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
        detail::ListScratch scratch;
        const auto decoded = scratch.load(source, budgets.max_materialized_bytes, context);
        if (const auto* error = std::get_if<DocumentError>(&decoded)) {
            return *error;
        }
        const auto& stored = std::get<std::vector<FieldValue>>(decoded);
        detail::context_checkpoint(context);

        // A validity bitmap can hide every payload. Do not convert a typed
        // nullable sequence into an untyped list of NULL values.
        const auto first_present = std::ranges::find_if(stored, [](const FieldValue& item) {
            return item.type != ValueType::null;
        });
        const auto type = first_present == stored.end()
            ? source.list_element_type().value_or(ValueType::null)
            : first_present->type;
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

DocumentResult<std::vector<std::byte>> mutate_standard_list(
    std::span<const std::byte> source,
    std::span<const ListMutation> mutations,
    WidthGrowthPolicy policy,
    std::size_t max_output_bytes,
    ReadLimits limits) {
    return mutate_standard_list_bounded(source, mutations, {max_output_bytes, max_output_bytes},
                                        policy, std::move(limits));
}

static DocumentResult<std::vector<std::byte>> edit_standard_list(
    std::span<const std::byte> source, std::span<const ListMutation> mutations,
    SequenceBudgets budgets, WidthGrowthPolicy policy, ReadLimits limits,
    std::optional<SequenceLayout> target) {
    const auto max_output_bytes = budgets.max_output_bytes;
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        using Code = DocumentErrorCode;
        detail::context_checkpoint(limits.context);
        if (mutations.size() > limits.max_fields) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        const auto opened = DocumentReader::open_memory(source, limits);
        if (const auto* err = std::get_if<DocumentError>(&opened)) {
            return *err;
        }
        const auto& reader = std::get<DocumentReader>(opened);
        if (reader.profile() != Profile::standard || reader.root_kind() != RootKind::list) {
            return DocumentError{Code::unsupported_feature, 13, std::nullopt};
        }
        if (const auto err = reader.validate_all()) {
            return *err;
        }
        const auto info = reader.info();
        if (info.header_bytes >= source.size()) {
            return DocumentError{Code::truncated_input, info.header_bytes, std::nullopt};
        }
        const auto raw_mode = std::to_integer<unsigned>(source[static_cast<std::size_t>(info.header_bytes)]);
        SequenceLayout target_layout{};
        switch (raw_mode) {
            case 0: target_layout = SequenceLayout::heterogeneous; break;
            case 1: target_layout = SequenceLayout::variable; break;
            case 2: target_layout = SequenceLayout::fixed; break;
            case 3: target_layout = SequenceLayout::adaptive; break;
            case 4: target_layout = SequenceLayout::offsets; break;
            default: return DocumentError{Code::unsupported_feature, info.header_bytes, std::nullopt};
        }

        if (target && (*target < SequenceLayout::heterogeneous || *target > SequenceLayout::offsets))
            return DocumentError{Code::unsupported_feature, info.header_bytes, std::nullopt};
        // Explicit conversions accept mixed intermediate states. Apply
        // the requested layout after the last edit and guard.
        if (target) target_layout = SequenceLayout::heterogeneous;
        auto declared_type = reader.list_element_type().value_or(ValueType::null);
        detail::ListScratch scratch;
        const auto loaded = scratch.load(reader, budgets.max_materialized_bytes);
        if (const auto* err = std::get_if<DocumentError>(&loaded)) {
            return *err;
        }
        const auto& stored = std::get<std::vector<FieldValue>>(loaded);

        // Reserve once at the batch high-water mark. Erase and clear
        // retain capacity, so later inserts can reuse those slots.
        std::size_t count = stored.size(), peak = count;
        const auto work = [&](std::size_t units) {
            if (limits.context) detail::require_status(limits.context->charge_work(units));
        };
        work(mutations.size());
        for (const auto& edit : mutations) {
            detail::context_checkpoint(limits.context);
            switch (edit.kind) {
                case ListMutationKind::append:
                case ListMutationKind::insert:
                    if (count >= limits.max_fields || count == std::numeric_limits<std::size_t>::max())
                        return DocumentError{Code::resource_limit, 0, std::nullopt};
                    peak = std::max(peak, ++count);
                    break;
                case ListMutationKind::erase:
                    if (count) --count;
                    break;
                case ListMutationKind::clear: count = 0; break;
                case ListMutationKind::move:
                case ListMutationKind::replace: break;
                default: return DocumentError{Code::invalid_structure, 0, std::nullopt};
            }
        }

        std::vector<RecordValueInput> items;
        if (peak > items.max_size()) return DocumentError{Code::resource_limit, 0, std::nullopt};
        auto [status, list_lease] = OperationContext::AllocationLease::acquire(
            limits.context, peak * sizeof(RecordValueInput));
        detail::require_status(status);
        items.reserve(peak);
        for (const auto& entry : stored) {
            items.push_back(RecordValueInput{entry.type, entry.bytes});
        }

        const bool minor_0 = reader.version().minor == 0;
        const auto check_type_admitted = [&](ValueType type) -> std::optional<DocumentError> {
            const auto raw = static_cast<std::uint64_t>(type);
            if (raw > 0xff) {
                const auto* custom = reader.type_definition(raw);
                if (!custom || minor_0 ||
                    custom->base == ValueType::record || custom->base == ValueType::list ||
                    custom->base == ValueType::tuple || custom->base == ValueType::set ||
                    custom->base == ValueType::map || custom->base == ValueType::union_value) {
                    return DocumentError{Code::unsupported_feature, 0, std::nullopt};
                }
                return std::nullopt;
            }
            switch (type) {
                case ValueType::null:
                case ValueType::boolean:
                case ValueType::integer:
                case ValueType::unsigned_integer:
                case ValueType::string:
                case ValueType::bytes:
                case ValueType::reference:
                    return std::nullopt;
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
                        return DocumentError{Code::unsupported_feature, 0, std::nullopt};
                    }
                    return std::nullopt;
            }
            return DocumentError{Code::unsupported_feature, 0, std::nullopt};
        };

        const auto validate_item = [&](const RecordValueInput& item) -> std::optional<DocumentError> {
            if (item.bytes.size() > limits.max_value_bytes) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            if (const auto err = check_type_admitted(item.type)) {
                return err;
            }
            return reader.visit_composite_iterative(
                BorrowedFieldValue{item.type, item.bytes},
                [](const CompositeNodeView&) { return true; });
        };

        const auto check_expected_item = [&](std::size_t idx,
                                             const std::optional<RecordValueInput>& expected)
            -> std::optional<DocumentError> {
            if (!expected) {
                return std::nullopt;
            }
            if (expected->bytes.size() > limits.max_value_bytes) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            const auto& current_item = items[idx];
            const auto exp_can = reader.canonical_bytes(
                FieldValue{expected->type, {expected->bytes.begin(), expected->bytes.end()}});
            if (const auto* err = std::get_if<DocumentError>(&exp_can)) {
                return *err;
            }
            const auto cur_can = reader.canonical_bytes(
                FieldValue{current_item.type, {current_item.bytes.begin(), current_item.bytes.end()}});
            if (const auto* err = std::get_if<DocumentError>(&cur_can)) {
                return *err;
            }
            if (std::get<std::vector<std::byte>>(cur_can) !=
                std::get<std::vector<std::byte>>(exp_can)) {
                return DocumentError{Code::conflict, 0, std::nullopt};
            }
            return std::nullopt;
        };

        const auto check_homogeneous = [&](const RecordValueInput& item,
                                           bool allow_conversion) -> std::optional<DocumentError> {
            if (target_layout == SequenceLayout::heterogeneous) {
                return std::nullopt;
            }
            if (item.type == declared_type) {
                return std::nullopt;
            }
            if (target_layout == SequenceLayout::offsets && declared_type != ValueType::null &&
                item.type == ValueType::null) {
                if (!item.bytes.empty()) {
                    return DocumentError{Code::invalid_structure, 0, std::nullopt};
                }
                return std::nullopt;
            }
            if (allow_conversion) {
                target_layout = SequenceLayout::heterogeneous;
                return std::nullopt;
            }
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        };

        for (const auto& mut : mutations) {
            detail::context_checkpoint(limits.context);
            if (limits.context) {
                detail::require_status(limits.context->charge_work(1));
            }
            switch (mut.kind) {
                case ListMutationKind::append: {
                    if (mut.expected) {
                        return DocumentError{Code::invalid_structure, 0, std::nullopt};
                    }
                    if (items.size() >= limits.max_fields) {
                        return DocumentError{Code::resource_limit, 0, std::nullopt};
                    }
                    if (const auto err = validate_item(mut.value)) {
                        return *err;
                    }
                    if (const auto err = check_homogeneous(mut.value, mut.allow_heterogeneous_conversion)) {
                        return *err;
                    }
                    items.push_back(mut.value);
                    break;
                }
                case ListMutationKind::insert: {
                    if (mut.expected || mut.index > items.size()) {
                        return DocumentError{Code::invalid_structure, 0, std::nullopt};
                    }
                    if (items.size() >= limits.max_fields) {
                        return DocumentError{Code::resource_limit, 0, std::nullopt};
                    }
                    if (const auto err = validate_item(mut.value)) {
                        return *err;
                    }
                    if (const auto err = check_homogeneous(mut.value, mut.allow_heterogeneous_conversion)) {
                        return *err;
                    }
                    work(items.size() - static_cast<std::size_t>(mut.index));
                    items.insert(items.begin() + static_cast<std::ptrdiff_t>(mut.index), mut.value);
                    break;
                }
                case ListMutationKind::replace: {
                    if (mut.index >= items.size()) {
                        return DocumentError{Code::invalid_structure, 0, std::nullopt};
                    }
                    const auto idx = static_cast<std::size_t>(mut.index);
                    if (const auto err = check_expected_item(idx, mut.expected)) {
                        return *err;
                    }
                    if (const auto err = validate_item(mut.value)) {
                        return *err;
                    }
                    if (const auto err = check_homogeneous(mut.value, mut.allow_heterogeneous_conversion)) {
                        return *err;
                    }
                    items[idx] = mut.value;
                    break;
                }
                case ListMutationKind::erase: {
                    if (mut.index >= items.size()) {
                        return DocumentError{Code::invalid_structure, 0, std::nullopt};
                    }
                    const auto idx = static_cast<std::size_t>(mut.index);
                    if (const auto err = check_expected_item(idx, mut.expected)) {
                        return *err;
                    }
                    work(items.size() - idx - 1);
                    items.erase(items.begin() + static_cast<std::ptrdiff_t>(idx));
                    break;
                }
                case ListMutationKind::move: {
                    if (mut.index >= items.size() || mut.destination >= items.size()) {
                        return DocumentError{Code::invalid_structure, 0, std::nullopt};
                    }
                    const auto src_idx = static_cast<std::size_t>(mut.index);
                    const auto dst_idx = static_cast<std::size_t>(mut.destination);
                    if (const auto err = check_expected_item(src_idx, mut.expected)) {
                        return *err;
                    }
                    if (src_idx != dst_idx) {
                        const auto [lo, hi] = std::minmax(src_idx, dst_idx);
                        work(hi - lo);
                        const auto first = items.begin() + static_cast<std::ptrdiff_t>(lo);
                        const auto last = items.begin() + static_cast<std::ptrdiff_t>(hi) + 1;
                        std::rotate(first, src_idx == lo ? first + 1 : last - 1, last);
                    }
                    break;
                }
                case ListMutationKind::clear: {
                    if (mut.expected) {
                        return DocumentError{Code::invalid_structure, 0, std::nullopt};
                    }
                    items.clear();
                    break;
                }
            }
        }

        if (target) {
            // Only the final sequence needs to fit the requested layout.
            // A later edit may remove a transient mismatch.
            target_layout = *target;
            work(items.size());
            bool present = false, has_null = false;
            for (const auto& item : items) {
                detail::context_checkpoint(limits.context);
                if (item.type == ValueType::null) {
                    has_null = true;
                    continue;
                }
                if (!present) declared_type = item.type;
                present = true;
                if (const auto err = check_homogeneous(item, false)) return *err;
            }
            if (!present && target_layout == SequenceLayout::heterogeneous && reader.list_element_type())
                return DocumentError{Code::invalid_structure, info.header_bytes, std::nullopt};
            if (target_layout != SequenceLayout::heterogeneous && target_layout != SequenceLayout::offsets &&
                declared_type != ValueType::null && has_null)
                return DocumentError{Code::invalid_structure, info.header_bytes, std::nullopt};
        }

        std::vector<FieldDefinition> out_registry;
        const auto& stored_registry = reader.field_registry();
        if (limits.context) {
            detail::require_status(list_lease.add(stored_registry.size() * sizeof(FieldDefinition)));
            detail::require_status(list_lease.add(items.size() * sizeof(std::uint64_t)));
        }
        out_registry.reserve(stored_registry.size());
        for (const auto& def : stored_registry) {
            out_registry.push_back(FieldDefinition{
                def.id, def.name, static_cast<ValueType>(def.type_id)});
        }

        bool has_opaque_feature = false;
        const auto features = reader.features();
        std::size_t registry_index = features.size();
        std::uint64_t extra_features_bytes = 0;
        for (std::size_t i = 0; i < features.size(); ++i) {
            const auto& feature = features[i];
            if (feature.required && feature.id == detail::list_registry_feature) {
                registry_index = i;
                continue;
            }
            if (!feature.required || feature.id != detail::type_registry_feature) {
                has_opaque_feature = true;
            }
            if (!detail::checked_add_u64(extra_features_bytes, detail::feature_envelope_header_size, max_output_bytes) ||
                !detail::checked_add_u64(extra_features_bytes, feature.payload.size(), max_output_bytes)) {
                return DocumentError{Code::resource_limit, info.header_bytes, std::nullopt};
            }
        }

        const MetadataWidths current{info.id_width, info.type_width, info.length_width,
                                     info.ref_width, info.offset_width};
        MetadataWidths candidate = current;
        bool converged = false;
        bool saw_opaque = false;
        std::vector<std::uint64_t> item_sizes(items.size(), 0);

        for (std::size_t iter = 0; iter < 16; ++iter) {
            detail::context_checkpoint(limits.context);
            if (limits.context) {
                detail::require_status(limits.context->charge_work(1));
            }
            MetadataMaxima maxima{};
            maxima.max_count = items.size();
            if (reader.type_registry()) {
                maxima.max_type = 256;
            }
            if (target_layout != SequenceLayout::heterogeneous) {
                maxima.max_type = std::max(maxima.max_type, static_cast<std::uint64_t>(declared_type));
            }

            std::uint64_t header_bytes = detail::bootstrap_size;
            if (!detail::checked_add_u64(header_bytes, candidate.length, max_output_bytes)) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            if (!out_registry.empty()) {
                maxima.max_count = std::max<std::uint64_t>(maxima.max_count, out_registry.size());
                const std::uint64_t list_reg_fixed =
                    static_cast<std::uint64_t>(detail::feature_envelope_header_size) + 1u + candidate.length;
                if (!detail::checked_add_u64(header_bytes, list_reg_fixed, max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 14, std::nullopt};
                }
                for (const auto& def : out_registry) {
                    maxima.max_id = std::max(maxima.max_id, def.id);
                    maxima.max_type = std::max(maxima.max_type, static_cast<std::uint64_t>(def.type));
                    maxima.max_length = std::max<std::uint64_t>(maxima.max_length, def.name.size());
                    const auto entry_fixed = static_cast<std::uint64_t>(candidate.id) + candidate.type + candidate.length;
                    if (!detail::checked_add_u64(header_bytes, entry_fixed, max_output_bytes) ||
                        !detail::checked_add_u64(header_bytes, def.name.size(), max_output_bytes)) {
                        return DocumentError{Code::resource_limit, 14, std::nullopt};
                    }
                }
            }
            if (!detail::checked_add_u64(header_bytes, extra_features_bytes, max_output_bytes) ||
                header_bytes > detail::max_header_bytes_v1) {
                return DocumentError{Code::resource_limit, 14, std::nullopt};
            }

            std::uint64_t total_bytes = header_bytes;
            const std::uint64_t list_prefix = 1u + candidate.length +
                (target_layout == SequenceLayout::heterogeneous ? 0u : candidate.type);
            if (!detail::checked_add_u64(total_bytes, list_prefix, max_output_bytes)) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }

            saw_opaque = false;
            std::uint64_t total_payload_bytes = 0;
            for (std::size_t i = 0; i < items.size(); ++i) {
                maxima.max_type = std::max(maxima.max_type, static_cast<std::uint64_t>(items[i].type));
                const auto measured = detail::measure_reencoded_value(
                    reader, info, static_cast<std::uint64_t>(items[i].type), items[i].bytes,
                    candidate, limits.max_value_depth, 0,
                    static_cast<std::uint64_t>(max_output_bytes) - total_bytes,
                    maxima, saw_opaque, {}, {}, nullptr, limits.context);
                if (const auto* err = std::get_if<DocumentError>(&measured)) {
                    return *err;
                }
                item_sizes[i] = std::get<std::uint64_t>(measured);
                maxima.max_length = std::max(maxima.max_length, item_sizes[i]);
                if (!detail::checked_add_u64(total_payload_bytes, item_sizes[i], max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 0, std::nullopt};
                }
            }

            if (target_layout == SequenceLayout::fixed) {
                const auto stride = items.empty() ? std::uint64_t{1} : item_sizes.front();
                if (stride == 0) {
                    return DocumentError{Code::invalid_width, 0, std::nullopt};
                }
                for (const auto sz : item_sizes) {
                    if (sz != stride) {
                        return DocumentError{Code::invalid_width, 0, std::nullopt};
                    }
                }
                maxima.max_length = std::max(maxima.max_length, stride);
                if (!detail::checked_add_u64(total_bytes, candidate.length, max_output_bytes) ||
                    !detail::checked_add_u64(total_bytes, total_payload_bytes, max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 0, std::nullopt};
                }
            } else if (target_layout == SequenceLayout::adaptive) {
                std::uint64_t blocks = 0;
                for (std::size_t first = 0; first < items.size();) {
                    const auto sz = item_sizes[first];
                    if (sz == 0) {
                        return DocumentError{Code::invalid_width, 0, std::nullopt};
                    }
                    auto end = first + 1;
                    while (end < items.size() && item_sizes[end] == sz) {
                        ++end;
                    }
                    const auto run_len = static_cast<std::uint64_t>(end - first);
                    maxima.max_length = std::max(maxima.max_length, run_len);
                    ++blocks;
                    if (!detail::checked_add_u64(total_bytes, static_cast<std::uint64_t>(candidate.length) * 2u, max_output_bytes)) {
                        return DocumentError{Code::resource_limit, 0, std::nullopt};
                    }
                    first = end;
                }
                maxima.max_count = std::max(maxima.max_count, blocks);
                if (!detail::checked_add_u64(total_bytes, candidate.length, max_output_bytes) ||
                    !detail::checked_add_u64(total_bytes, total_payload_bytes, max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 0, std::nullopt};
                }
            } else if (target_layout == SequenceLayout::offsets) {
                const bool nullable = std::ranges::any_of(items, [&](const RecordValueInput& v) {
                    return declared_type != ValueType::null && v.type == ValueType::null;
                });
                const std::uint64_t bitmap_bytes = nullable ? (items.size() + 7u) / 8u : 0u;
                std::uint64_t offset_table = 0;
                if (checked_mul<std::uint64_t>(items.size() + 1u, candidate.offset, offset_table) != BinaryError::none ||
                    !detail::checked_add_u64(total_bytes, 1u + bitmap_bytes, max_output_bytes) ||
                    !detail::checked_add_u64(total_bytes, offset_table, max_output_bytes) ||
                    !detail::checked_add_u64(total_bytes, total_payload_bytes, max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 0, std::nullopt};
                }
                maxima.max_offset = std::max(maxima.max_offset, total_payload_bytes);
            } else {
                const std::uint64_t per_item = target_layout == SequenceLayout::heterogeneous
                                                   ? static_cast<std::uint64_t>(candidate.type) + candidate.length
                                                   : static_cast<std::uint64_t>(candidate.length);
                std::uint64_t item_headers = 0;
                if (checked_mul<std::uint64_t>(items.size(), per_item, item_headers) != BinaryError::none ||
                    !detail::checked_add_u64(total_bytes, item_headers, max_output_bytes) ||
                    !detail::checked_add_u64(total_bytes, total_payload_bytes, max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 0, std::nullopt};
                }
            }

            const auto needed = detail::minimal_widths(maxima);
            const auto next = detail::max_widths(current, needed);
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

        std::vector<std::vector<std::byte>> reencoded_items;
        OperationContext::AllocationLease reencode_lease;
        if (widened && !items.empty()) {
            if (limits.context) {
                auto [status, acquired] = OperationContext::AllocationLease::acquire(limits.context, 0);
                detail::require_status(status);
                reencode_lease = std::move(acquired);
            }
            reencoded_items.reserve(items.size());
            std::size_t remaining = max_output_bytes;
            for (std::size_t i = 0; i < items.size(); ++i) {
                detail::context_checkpoint(limits.context);
                if (target_layout == SequenceLayout::offsets && declared_type != ValueType::null &&
                    items[i].type == ValueType::null) {
                    reencoded_items.emplace_back();
                    continue;
                }
                detail::ValueReencoder engine(
                    reader, candidate, std::min(remaining, limits.max_value_bytes),
                    limits.max_value_depth, limits.context);
                auto res = engine.encode_raw(static_cast<std::uint64_t>(items[i].type), items[i].bytes);
                if (const auto* err = std::get_if<DocumentError>(&res)) {
                    return *err;
                }
                const auto& saved = reencoded_items.emplace_back(
                    std::get<std::vector<std::byte>>(std::move(res)));
                if (saved.size() > remaining) {
                    return DocumentError{Code::resource_limit, 0, std::nullopt};
                }
                if (limits.context) {
                    detail::require_status(reencode_lease.add(saved.size()));
                }
                remaining -= saved.size();
                items[i].bytes = saved;
            }
        }

        // Only width changes require rebuilding the descriptor. Split the
        // validated header around its original slot without copying payloads.
        if (widened && registry_index < features.size()) {
            return encode_sequence_body(
                Profile::standard, target_layout, declared_type, items, out_registry,
                candidate, max_output_bytes, features.subspan(registry_index + 1),
                limits.context, reader.version(), limits, features.first(registry_index));
        }
        return encode_sequence_body(
            Profile::standard, target_layout, declared_type, items, {},
            candidate, max_output_bytes, features, limits.context, reader.version(), limits);
    });
}

DocumentResult<std::vector<std::byte>> mutate_standard_list_bounded(
    std::span<const std::byte> source, std::span<const ListMutation> mutations,
    SequenceBudgets budgets, WidthGrowthPolicy policy, ReadLimits limits) {
    return edit_standard_list(source, mutations, budgets, policy, std::move(limits), std::nullopt);
}

DocumentResult<std::vector<std::byte>> mutate_standard_list_as(
    std::span<const std::byte> source, std::span<const ListMutation> mutations,
    SequenceLayout target, SequenceBudgets budgets, WidthGrowthPolicy policy, ReadLimits limits) {
    return edit_standard_list(source, mutations, budgets, policy, std::move(limits), target);
}

}  // namespace ddm
