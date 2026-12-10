// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/writer.hpp"
#include "ddm/binary.hpp"
#include "error_boundary.hpp"
#include "reencode.hpp"
#include "list_registry.hpp"
#include "header.hpp"
#include "width_plan.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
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
    const std::shared_ptr<OperationContext>& context = {}) {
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
        const auto opened = DocumentReader::open_memory(output, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
            return *error;
        }
        detail::context_checkpoint(context);
        if (context) {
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
    std::size_t max_output_bytes, const ReadLimits& limits, FieldValidation validation) {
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
        if (detail::same_widths(info, widths)) {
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
                                          limits.max_value_depth, limits.context);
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

namespace {

DocumentResult<std::vector<std::byte>> apply_planned_standard_edit(
    detail::PlannedStandardEdit& edit, std::size_t max_output_bytes, const ReadLimits& limits,
    std::span<const std::uint64_t> replace_path = {},
    std::span<const std::byte> replacement_payload = {}) {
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
                                 limits.context);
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
                             FieldValidation::standalone, limits.context);
    });
}

}  // namespace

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
        return apply_planned_standard_edit(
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
        return apply_planned_standard_edit(edit, max_output_bytes, limits, path, replacement);
    });
}

DocumentResult<EncodedPackedUInt> encode_packed_uint(
    std::span<const std::uint64_t> values, std::size_t max_output_bytes,
    std::span<const FeatureEnvelope> features, std::shared_ptr<OperationContext> context) {
    return detail::translate_document_result([&]() -> DocumentResult<EncodedPackedUInt> {
        detail::context_checkpoint(context);
        constexpr auto overflow = std::numeric_limits<std::size_t>::max();
        const auto sum = [](std::size_t left, std::size_t right) {
            std::size_t result = overflow;
            return checked_add(left, right, result) == BinaryError::none ? result : overflow;
        };
        const auto product = [](std::size_t left, std::size_t right) {
            std::size_t result = overflow;
            return checked_mul(left, right, result) == BinaryError::none ? result : overflow;
        };
        const auto count_width = min_uint_width(values.size());
        const auto largest = values.empty() ? std::uint64_t{0} : *std::ranges::max_element(values);
        const auto byte_width = min_uint_width(largest);
        const auto bits = std::max<std::size_t>(1, static_cast<std::size_t>(std::bit_width(largest)));
        const auto measured_header =
            detail::measure_feature_envelopes(features, detail::bootstrap_size + count_width);
        if (const auto* err = std::get_if<DocumentError>(&measured_header)) {
            return *err;
        }
        const auto header = std::get<std::uint16_t>(measured_header);
        const auto descriptor = static_cast<std::size_t>(header) + 2 + count_width;
        const auto fixed_bytes = sum(descriptor + count_width, product(values.size(), byte_width));
        const auto packed_prefix = descriptor + 1;
        const auto bit_count = product(values.size(), bits);
        std::size_t packed_payload = overflow;
        if (bit_count != overflow) {
            static_cast<void>(checked_ceil_div<std::size_t>(bit_count, 8, packed_payload));
        }
        const auto packed_bytes = packed_payload == overflow ? overflow : sum(packed_prefix, packed_payload);
        auto rle_bytes = descriptor + count_width;
        std::size_t runs = 0;
        const auto each_run = [&](auto visit) {
            for (std::size_t first = 0; first < values.size();) {
                detail::context_checkpoint(context);
                auto end = first + 1;
                while (end < values.size() && values[end] == values[first]) {
                    ++end;
                }
                visit(end - first, values[first]);
                first = end;
            }
        };
        each_run([&](std::size_t, std::uint64_t value) {
            ++runs;
            rle_bytes = sum(rle_bytes, 2 * count_width + min_uint_width(value));
        });

        PackedUIntPlan plan{PackedUIntLayout::fixed, fixed_bytes, rle_bytes, packed_bytes};
        auto length = fixed_bytes;
        if (packed_bytes < length) {
            plan.layout = PackedUIntLayout::bit_packed;
            length = packed_bytes;
        }
        if (rle_bytes < length) {
            plan.layout = PackedUIntLayout::run_length;
            length = rle_bytes;
        }
        std::vector<std::byte> output;
        if (length == overflow || length > max_output_bytes || length > output.max_size()) {
            return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
        }
        if (context) {
            detail::require_status(context->charge_work(values.size()));
        }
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
            !put(count_width, values.size()) || !put(1, static_cast<unsigned>(ValueType::unsigned_integer))) {
            return error();
        }
        switch (plan.layout) {
            case PackedUIntLayout::fixed:
                if (!put(count_width, byte_width)) {
                    return error();
                }
                for (const auto value : values) {
                    detail::context_checkpoint(context, writer.position());
                    if (!put(byte_width, value)) {
                        return error();
                    }
                }
                break;
            case PackedUIntLayout::run_length: {
                auto ok = put(count_width, runs);
                each_run([&](std::size_t count, std::uint64_t value) {
                    const auto width = min_uint_width(value);
                    ok = ok && put(count_width, count) && put(count_width, width) && put(width, value);
                });
                if (!ok) {
                    return error();
                }
                break;
            }
            case PackedUIntLayout::bit_packed: {
                if (!put(1, bits)) {
                    return error();
                }
                auto data = std::span{output}.subspan(writer.position());
                std::size_t position = 0;
                for (auto value : values) {
                    detail::context_checkpoint(context, writer.position());
                    for (std::size_t i = 0; i < bits; ++i, ++position, value >>= 1) {
                        data[position / 8] |= static_cast<std::byte>((value & 1) << (position % 8));
                    }
                }
                break;
            }
        }
        detail::context_checkpoint(context);
        if (context) {
            detail::require_status(context->charge_output(output.size()));
        }
        return EncodedPackedUInt{plan, std::move(output)};
    });
}

}  // namespace ddm
