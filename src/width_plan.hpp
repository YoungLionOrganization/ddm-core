// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/binary.hpp"
#include "ddm/writer.hpp"
#include "error_boundary.hpp"
#include "header.hpp"
#include "list_registry.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ddm::detail {

[[nodiscard]] inline MetadataWidths minimal_widths(MetadataMaxima maxima) noexcept {
    return MetadataWidths{
        min_uint_width(maxima.max_id),
        min_uint_width(maxima.max_type),
        min_uint_width(std::max(maxima.max_length, maxima.max_count)),
        min_uint_width(maxima.max_reference),
        min_uint_width(maxima.max_offset),
    };
}

[[nodiscard]] inline bool widths_equal(MetadataWidths lhs, MetadataWidths rhs) noexcept {
    return lhs.id == rhs.id && lhs.type == rhs.type && lhs.length == rhs.length &&
           lhs.reference == rhs.reference && lhs.offset == rhs.offset;
}

[[nodiscard]] inline MetadataWidths max_widths(MetadataWidths lhs, MetadataWidths rhs) noexcept {
    return MetadataWidths{
        std::max(lhs.id, rhs.id),
        std::max(lhs.type, rhs.type),
        std::max(lhs.length, rhs.length),
        std::max(lhs.reference, rhs.reference),
        std::max(lhs.offset, rhs.offset),
    };
}

[[nodiscard]] inline bool checked_add_u64(std::uint64_t& total, std::uint64_t delta,
                                          std::uint64_t limit) noexcept {
    std::uint64_t next = 0;
    if (checked_add(total, delta, next) != BinaryError::none || next > limit) {
        return false;
    }
    total = next;
    return true;
}

[[nodiscard]] inline DocumentResult<std::uint64_t> measure_reencoded_value(
    const DocumentReader& source, const DocumentInfo& info, std::uint64_t raw_type,
    std::span<const std::byte> input, MetadataWidths target, std::size_t max_depth,
    std::size_t depth, std::uint64_t budget, MetadataMaxima& maxima, bool& saw_opaque,
    std::span<const std::uint64_t> replace_path = {},
    std::span<const std::byte> replacement_payload = {},
    const std::unordered_map<std::uint64_t, std::uint64_t>* field_types = nullptr,
    const std::shared_ptr<OperationContext>& context = {}) {
    using Code = DocumentErrorCode;
    context_checkpoint(context);
    if (context) {
        if (const auto status = context->check_recursion(depth); status != OperationStatus::ok) {
            return DocumentError{from_operation_status(status), 0, std::nullopt};
        }
        if (const auto status = context->charge_work(1); status != OperationStatus::ok) {
            return DocumentError{from_operation_status(status), 0, std::nullopt};
        }
    }
    const auto cap_depth = std::min<std::size_t>(max_depth, 256);

    ValueType resolved = static_cast<ValueType>(raw_type);
    if (const auto* custom = source.type_definition(raw_type)) {
        resolved = custom->base;
    } else if (raw_type > 0xff) {
        return DocumentError{Code::unsupported_feature, 0, std::nullopt};
    }

    if (resolved == ValueType::dynamic) {
        BinaryReader reader(input);
        std::uint64_t actual = 0;
        if (reader.read_uint_le(info.type_width, actual) != BinaryError::none ||
            actual == static_cast<std::uint64_t>(ValueType::dynamic)) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        maxima.max_type = std::max(maxima.max_type, actual);
        if (budget < target.type) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        const auto inner = measure_reencoded_value(
            source, info, actual, input.subspan(reader.position()), target, cap_depth, depth,
            budget - target.type, maxima, saw_opaque, replace_path, replacement_payload, field_types,
            context);
        if (const auto* err = std::get_if<DocumentError>(&inner)) {
            return *err;
        }
        std::uint64_t total = target.type;
        if (!checked_add_u64(total, std::get<std::uint64_t>(inner), budget)) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        return total;
    }

    if (resolved == ValueType::decimal) {
        if (!replace_path.empty()) {
            return DocumentError{Code::invalid_structure, 0, replace_path.front()};
        }
        BinaryReader reader(input);
        std::uint64_t total = 0;
        for (int part = 0; part < 2; ++part) {
            std::uint64_t part_len = 0;
            std::size_t part_size = 0;
            std::span<const std::byte> component;
            if (reader.read_uint_le(info.length_width, part_len) != BinaryError::none ||
                narrow_to_size(part_len, part_size) != BinaryError::none ||
                reader.read_bytes(part_size, component) != BinaryError::none) {
                return DocumentError{Code::truncated_input, 0, std::nullopt};
            }
            maxima.max_length = std::max<std::uint64_t>(maxima.max_length, part_len);
            if (!checked_add_u64(total, target.length, budget) ||
                !checked_add_u64(total, part_len, budget)) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
        }
        if (!reader.at_end()) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        return total;
    }

    if (resolved == ValueType::record || resolved == ValueType::list || resolved == ValueType::tuple ||
        resolved == ValueType::set || resolved == ValueType::map || resolved == ValueType::union_value) {
        if (depth >= cap_depth) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        if (!replace_path.empty() && resolved != ValueType::record) {
            return DocumentError{Code::invalid_structure, 0, replace_path.front()};
        }
        BinaryReader reader(input);
        std::uint64_t count = 1;
        std::uint64_t total = 0;
        if (resolved != ValueType::union_value) {
            if (reader.read_uint_le(info.length_width, count) != BinaryError::none) {
                return DocumentError{Code::truncated_input, 0, std::nullopt};
            }
            maxima.max_count = std::max(maxima.max_count, count);
            if (!checked_add_u64(total, target.length, budget)) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
        }
        std::uint64_t entries = count;
        if (resolved == ValueType::map) {
            if (count > input.size() / 2 || checked_mul<std::uint64_t>(count, 2, entries) != BinaryError::none) {
                return DocumentError{Code::invalid_structure, 0, std::nullopt};
            }
        }
        bool replaced_member = false;
        for (std::uint64_t i = 0; i < entries; ++i) {
            context_checkpoint(context);
            std::uint64_t child_id = 0;
            std::uint64_t child_raw_type = 0;
            std::size_t tag_width = target.type;
            if (resolved == ValueType::record) {
                if (reader.read_uint_le(info.id_width, child_id) != BinaryError::none) {
                    return DocumentError{Code::truncated_input, 0, std::nullopt};
                }
                if (field_types) {
                    const auto it = field_types->find(child_id);
                    if (it != field_types->end()) {
                        child_raw_type = it->second;
                    } else if (const auto* def = source.field_definition(child_id)) {
                        child_raw_type = def->type_id;
                    } else {
                        return DocumentError{Code::invalid_structure, 0, child_id};
                    }
                } else {
                    const auto* def = source.field_definition(child_id);
                    if (!def) {
                        return DocumentError{Code::invalid_structure, 0, child_id};
                    }
                    child_raw_type = def->type_id;
                }
                maxima.max_id = std::max(maxima.max_id, child_id);
                tag_width = target.id;
            } else {
                if (reader.read_uint_le(info.type_width, child_raw_type) != BinaryError::none) {
                    return DocumentError{Code::truncated_input, 0, std::nullopt};
                }
                maxima.max_type = std::max(maxima.max_type, child_raw_type);
            }
            std::uint64_t payload_len = 0;
            std::size_t payload_size = 0;
            std::span<const std::byte> child_payload;
            if (reader.read_uint_le(info.length_width, payload_len) != BinaryError::none ||
                narrow_to_size(payload_len, payload_size) != BinaryError::none ||
                reader.read_bytes(payload_size, child_payload) != BinaryError::none) {
                return DocumentError{Code::truncated_input, 0, std::nullopt};
            }
            const auto header_part = static_cast<std::uint64_t>(tag_width) + target.length;
            if (!checked_add_u64(total, header_part, budget)) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            std::span<const std::uint64_t> sub_path{};
            std::span<const std::byte> measure_bytes = child_payload;
            if (resolved == ValueType::record && !replace_path.empty() && child_id == replace_path.front()) {
                replaced_member = true;
                if (replace_path.size() == 1) {
                    measure_bytes = replacement_payload;
                } else {
                    sub_path = replace_path.subspan(1);
                }
            }
            const auto child_measured = measure_reencoded_value(
                source, info, child_raw_type, measure_bytes, target, cap_depth, depth + 1,
                budget - total, maxima, saw_opaque, sub_path, replacement_payload, field_types, context);
            if (const auto* err = std::get_if<DocumentError>(&child_measured)) {
                return *err;
            }
            const auto child_size = std::get<std::uint64_t>(child_measured);
            maxima.max_length = std::max(maxima.max_length, child_size);
            if (!checked_add_u64(total, child_size, budget)) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
        }
        if (!reader.at_end()) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        if (resolved == ValueType::record && !replace_path.empty() && !replaced_member) {
            return DocumentError{Code::invalid_structure, 0, replace_path.front()};
        }
        return total;
    }

    if (!replace_path.empty()) {
        return DocumentError{Code::invalid_structure, 0, replace_path.front()};
    }
    if (resolved == ValueType::reference) {
        if (input.size() != info.ref_width) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        BinaryReader reader(input);
        std::uint64_t ref_id = 0;
        if (reader.read_uint_le(info.ref_width, ref_id) != BinaryError::none) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        maxima.max_reference = std::max(maxima.max_reference, ref_id);
        if (target.reference > budget) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        return static_cast<std::uint64_t>(target.reference);
    }
    if (resolved == ValueType::opaque) {
        saw_opaque = true;
    }
    if (input.size() > budget) {
        return DocumentError{Code::resource_limit, 0, std::nullopt};
    }
    return static_cast<std::uint64_t>(input.size());
}

struct PlannedStandardEdit {
    OperationContext::AllocationLease allocation;
    std::vector<FieldDefinition> registry;
    std::vector<FieldInput> values;
    WidthPlanOutcome outcome;
    std::uint8_t minor = 1;
    std::optional<DocumentReader> reader;
    std::unordered_map<std::uint64_t, std::uint64_t> type_by_id;
};

[[nodiscard]] DocumentResult<std::vector<std::byte>> apply_planned_standard_edit(
    PlannedStandardEdit& edit, std::size_t max_output_bytes, const ReadLimits& limits,
    std::span<const std::uint64_t> replace_path = {},
    std::span<const std::byte> replacement_payload = {},
    OperationContext::AllocationLease* output_lease = nullptr);

[[nodiscard]] inline DocumentResult<PlannedStandardEdit> plan_standard_fields_edit(
    std::span<const std::byte> source,
    std::span<const FieldDefinition> declarations,
    std::span<const FieldRename> renames,
    std::span<const FieldMutation> changes,
    WidthGrowthPolicy policy,
    std::size_t max_output_bytes,
    ReadLimits limits,
    std::span<const std::uint64_t> replace_path = {},
    std::span<const std::byte> replacement_payload = {},
    std::optional<ValueGrowthPolicy> growth = std::nullopt) {
    return translate_document_result([&]() -> DocumentResult<PlannedStandardEdit> {
        using Code = DocumentErrorCode;
        context_checkpoint(limits.context);
        if (changes.size() > limits.max_fields || declarations.size() > limits.max_fields ||
            renames.size() > limits.max_fields) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        auto opened = DocumentReader::open_memory(source, limits);
        if (const auto* err = std::get_if<DocumentError>(&opened)) {
            return *err;
        }
        auto reader = std::get<DocumentReader>(std::move(opened));
        if (reader.profile() != Profile::standard || reader.root_kind() != RootKind::fields) {
            return DocumentError{Code::unsupported_feature, 13, std::nullopt};
        }
        if (const auto err = reader.validate_all()) {
            return *err;
        }
        const auto info = reader.info();
        const auto original = reader.field_registry();
        std::vector<FieldDefinition> registry;
        if (declarations.size() > limits.max_fields - original.size() ||
            original.size() > registry.max_size() ||
            declarations.size() > registry.max_size() - original.size()) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        OperationContext::AllocationLease alloc_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(
                limits.context, (original.size() + declarations.size()) * sizeof(FieldDefinition));
            require_status(status);
            alloc_lease = std::move(acquired);
        }
        std::unordered_map<std::uint64_t, std::string_view> renamed;
        for (const auto& rename : renames) {
            context_checkpoint(limits.context);
            if (!reader.field_definition(rename.id) || !renamed.emplace(rename.id, rename.name).second) {
                return DocumentError{Code::invalid_structure, 0, rename.id};
            }
        }
        registry.reserve(original.size() + declarations.size());
        for (const auto& field : original) {
            const auto name_it = renamed.find(field.id);
            registry.push_back({field.id, name_it == renamed.end() ? std::string_view(field.name) : name_it->second,
                                static_cast<ValueType>(field.type_id)});
        }
        std::unordered_set<std::uint64_t> added;
        for (const auto& declaration : declarations) {
            context_checkpoint(limits.context);
            if (reader.field_definition(declaration.id) || !added.insert(declaration.id).second) {
                return DocumentError{Code::invalid_structure, 0, declaration.id};
            }
            registry.push_back(declaration);
        }
        std::unordered_map<std::uint64_t, std::uint64_t> type_by_id;
        for (const auto& field : registry) {
            type_by_id.emplace(field.id, static_cast<std::uint64_t>(field.type));
        }

        std::unordered_map<std::uint64_t, const FieldMutation*> pending;
        for (const auto& change : changes) {
            context_checkpoint(limits.context);
            if (!type_by_id.contains(change.id) || !pending.emplace(change.id, &change).second) {
                return DocumentError{Code::invalid_structure, 0, change.id};
            }
            if (growth) {
                if (!change.replacement) return DocumentError{Code::invalid_structure, 0, change.id};
                const auto type = type_by_id.at(change.id);
                if (type != static_cast<std::uint64_t>(ValueType::string) &&
                    type != static_cast<std::uint64_t>(ValueType::bytes)) {
                    return DocumentError{Code::unsupported_feature, 0, change.id};
                }
            }
            if (change.replacement && change.replacement->size() > limits.max_value_bytes) {
                return DocumentError{Code::resource_limit, 0, change.id};
            }
        }

        if (!replace_path.empty()) {
            if (replace_path.size() < 2) {
                return DocumentError{Code::invalid_structure, 0, std::nullopt};
            }
            if (replace_path.size() - 1 > std::min<std::size_t>(limits.max_value_depth, 256) ||
                replacement_payload.size() > limits.max_value_bytes) {
                return DocumentError{Code::resource_limit, 0, replace_path.back()};
            }
            if (!reader.field_definition(replace_path.front())) {
                return DocumentError{Code::invalid_structure, 0, replace_path.front()};
            }
        }

        BinaryReader body(source.subspan(static_cast<std::size_t>(info.header_bytes)));
        std::uint64_t count = 0;
        if (body.read_uint_le(info.length_width, count) != BinaryError::none) {
            return DocumentError{Code::truncated_input, info.header_bytes, std::nullopt};
        }
        std::vector<FieldInput> values;
        if (limits.context) {
            require_status(alloc_lease.add((count + changes.size()) * sizeof(FieldInput)), info.header_bytes);
        }
        bool found_replace_root = false;
        for (std::uint64_t i = 0; i < count; ++i) {
            context_checkpoint(limits.context, info.header_bytes + body.position());
            std::uint64_t id = 0;
            std::uint64_t length = 0;
            std::span<const std::byte> bytes;
            const auto offset = info.header_bytes + body.position();
            if (body.read_uint_le(info.id_width, id) != BinaryError::none ||
                body.read_uint_le(info.length_width, length) != BinaryError::none ||
                length > source.size() ||
                body.read_bytes(static_cast<std::size_t>(length), bytes) != BinaryError::none) {
                return DocumentError{Code::truncated_input, offset, std::nullopt};
            }
            if (!replace_path.empty() && id == replace_path.front()) {
                found_replace_root = true;
            }
            const auto change = pending.extract(id);
            if (change.empty()) {
                values.push_back({id, bytes});
            } else if (change.mapped()->replacement) {
                if (growth == ValueGrowthPolicy::strict && change.mapped()->replacement->size() > length) {
                    return DocumentError{Code::constraint_violation, offset, id};
                }
                values.push_back({id, *change.mapped()->replacement});
            }
        }
        if (!replace_path.empty() && !found_replace_root) {
            return DocumentError{Code::invalid_structure, 0, replace_path.front()};
        }
        for (const auto& change : changes) {
            if (pending.contains(change.id) && change.replacement) {
                if (growth) return DocumentError{Code::invalid_structure, info.header_bytes, change.id};
                values.push_back({change.id, *change.replacement});
            }
        }
        if (values.size() > limits.max_fields) {
            return DocumentError{Code::resource_limit, info.header_bytes, std::nullopt};
        }

        const MetadataWidths current{info.id_width, info.type_width, info.length_width, info.ref_width, info.offset_width};
        bool has_opaque_feature = false;
        std::uint64_t features_bytes = 0;
        for (const auto& feature : reader.features()) {
            if (!feature.required || feature.id != detail::type_registry_feature) {
                has_opaque_feature = true;
            }
            if (!checked_add_u64(features_bytes, detail::feature_envelope_header_size, max_output_bytes) ||
                !checked_add_u64(features_bytes, feature.payload.size(), max_output_bytes)) {
                return DocumentError{Code::resource_limit, info.header_bytes, std::nullopt};
            }
        }

        MetadataWidths candidate = current;
        for (std::size_t iter = 0; iter < 16; ++iter) {
            context_checkpoint(limits.context);
            if (limits.context) {
                require_status(limits.context->charge_work(1));
            }
            MetadataMaxima maxima{};
            maxima.max_count = std::max<std::uint64_t>(registry.size(), values.size());
            if (reader.type_registry()) {
                maxima.max_type = 256;
            }
            std::uint64_t header_bytes = detail::bootstrap_size;
            if (!checked_add_u64(header_bytes, candidate.length, max_output_bytes)) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            for (const auto& decl : registry) {
                context_checkpoint(limits.context);
                const auto tid = static_cast<std::uint64_t>(decl.type);
                maxima.max_id = std::max(maxima.max_id, decl.id);
                maxima.max_type = std::max(maxima.max_type, tid);
                maxima.max_length = std::max<std::uint64_t>(maxima.max_length, decl.name.size());
                const auto entry_fixed = static_cast<std::uint64_t>(candidate.id) + candidate.type + candidate.length;
                if (!checked_add_u64(header_bytes, entry_fixed, max_output_bytes) ||
                    !checked_add_u64(header_bytes, decl.name.size(), max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 0, std::nullopt};
                }
            }
            if (!checked_add_u64(header_bytes, features_bytes, max_output_bytes) ||
                header_bytes > detail::max_header_bytes_v1) {
                return DocumentError{Code::resource_limit, 14, std::nullopt};
            }

            std::uint64_t total_bytes = header_bytes;
            if (!checked_add_u64(total_bytes, candidate.length, max_output_bytes)) {
                return DocumentError{Code::resource_limit, 0, std::nullopt};
            }
            bool saw_opaque = false;
            for (const auto& field : values) {
                context_checkpoint(limits.context);
                maxima.max_id = std::max(maxima.max_id, field.id);
                const auto entry_fixed = static_cast<std::uint64_t>(candidate.id) + candidate.length;
                if (!checked_add_u64(total_bytes, entry_fixed, max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 0, field.id};
                }
                const auto path = (!replace_path.empty() && field.id == replace_path.front())
                                      ? replace_path.subspan(1)
                                      : std::span<const std::uint64_t>{};
                const auto measured = measure_reencoded_value(
                    reader, info, type_by_id.at(field.id), field.bytes, candidate,
                    limits.max_value_depth, 0, static_cast<std::uint64_t>(max_output_bytes) - total_bytes,
                    maxima, saw_opaque, path, replacement_payload, &type_by_id, limits.context);
                if (const auto* err = std::get_if<DocumentError>(&measured)) {
                    return DocumentError{err->code, err->offset, err->field_id ? err->field_id : std::optional{field.id}};
                }
                const auto value_size = std::get<std::uint64_t>(measured);
                maxima.max_length = std::max(maxima.max_length, value_size);
                if (!checked_add_u64(total_bytes, value_size, max_output_bytes)) {
                    return DocumentError{Code::resource_limit, 0, field.id};
                }
            }

            const auto needed = minimal_widths(maxima);
            auto next = max_widths(current, needed);
            next.offset = current.offset;
            if (widths_equal(next, candidate)) {
                WidthPlanOutcome outcome{};
                outcome.current_widths = current;
                outcome.planned_widths = next;
                outcome.header_bytes = header_bytes;
                outcome.total_bytes = total_bytes;
                outcome.id_widened = next.id > current.id;
                outcome.type_widened = next.type > current.type;
                outcome.length_widened = next.length > current.length;
                outcome.reference_widened = next.reference > current.reference;
                outcome.offset_widened = next.offset > current.offset;
                if (widths_equal(next, current)) {
                    outcome.action = WidthPlanAction::unchanged;
                } else if (has_opaque_feature || saw_opaque) {
                    outcome.action = WidthPlanAction::reject;
                    outcome.reason = DocumentError{Code::unsupported_feature, info.header_bytes, std::nullopt};
                } else if (policy == WidthGrowthPolicy::reject) {
                    outcome.action = WidthPlanAction::reject;
                    outcome.reason = DocumentError{Code::invalid_width, 8, std::nullopt};
                } else {
                    outcome.action = WidthPlanAction::reencode;
                }
                const auto minor = reader.version().minor;
                return PlannedStandardEdit{std::move(alloc_lease), std::move(registry), std::move(values), std::move(outcome),
                                           minor, std::move(reader), std::move(type_by_id)};
            }
            candidate = next;
        }
        return DocumentError{Code::invalid_width, 8, std::nullopt};
    });
}

template<class Section, class Length>
[[nodiscard]] inline DocumentResult<WidthPlanOutcome> plan_container_extents(
    std::span<const Section> sections, Length length_of,
    std::span<const FeatureEnvelope> features,
    std::optional<MetadataWidths> current_widths,
    WidthGrowthPolicy policy,
    std::size_t max_output_bytes,
    const std::shared_ptr<OperationContext>& context = {}) {
    return translate_document_result([&]() -> DocumentResult<WidthPlanOutcome> {
        using Code = DocumentErrorCode;
        context_checkpoint(context);
        if (current_widths && !detail::valid_widths(*current_widths)) {
            return DocumentError{Code::invalid_width, 8, std::nullopt};
        }
        std::unordered_set<std::uint64_t> seen;
        for (const auto& section : sections) {
            context_checkpoint(context);
            if (length_of(section) == 0 || !seen.insert(section.id).second) {
                return DocumentError{Code::invalid_structure, 0, section.id};
            }
        }
        if (!features.empty()) {
            const auto precheck = detail::measure_feature_envelopes(features, detail::bootstrap_size);
            if (const auto* err = std::get_if<DocumentError>(&precheck)) {
                return *err;
            }
        }

        const MetadataWidths baseline = current_widths.value_or(MetadataWidths{1, 1, 1, 1, 1});
        MetadataWidths candidate = baseline;
        for (std::size_t iter = 0; iter < 16; ++iter) {
            context_checkpoint(context);
            if (context) {
                require_status(context->charge_work(1));
            }
            const auto measured_header =
                detail::measure_feature_envelopes(features, detail::bootstrap_size + candidate.length);
            if (const auto* err = std::get_if<DocumentError>(&measured_header)) {
                return *err;
            }
            const std::uint64_t header_bytes = std::get<std::uint16_t>(measured_header);
            if (header_bytes > max_output_bytes) {
                return DocumentError{Code::resource_limit, 14, std::nullopt};
            }
            const std::uint64_t entry_width =
                static_cast<std::uint64_t>(candidate.id) + 2u + candidate.offset + candidate.length;
            std::uint64_t directory_bytes = 0;
            if (checked_mul<std::uint64_t>(sections.size(), entry_width, directory_bytes) != BinaryError::none) {
                return DocumentError{Code::resource_limit, header_bytes, std::nullopt};
            }
            std::uint64_t start = header_bytes;
            if (!checked_add_u64(start, candidate.length, max_output_bytes) ||
                !checked_add_u64(start, directory_bytes, max_output_bytes)) {
                return DocumentError{Code::resource_limit, header_bytes, std::nullopt};
            }

            std::uint64_t max_id = 0;
            std::uint64_t max_length = sections.size();
            std::uint64_t max_offset = 0;
            std::vector<std::uint64_t> affected;
            for (const auto& section : sections) {
                context_checkpoint(context, start);
                if (context) {
                    require_status(context->charge_work(1), start);
                }
                max_id = std::max(max_id, section.id);
                max_length = std::max<std::uint64_t>(max_length, length_of(section));
                max_offset = std::max<std::uint64_t>(max_offset, start);
                if (min_uint_width(section.id) > baseline.id ||
                    min_uint_width(length_of(section)) > baseline.length ||
                    min_uint_width(start) > baseline.offset) {
                    affected.push_back(section.id);
                }
                if (!checked_add_u64(start, length_of(section), max_output_bytes)) {
                    return DocumentError{Code::resource_limit, start, section.id};
                }
            }

            const auto needed = minimal_widths(
                MetadataMaxima{max_id, 1, max_length, 1, max_offset, sections.size()});
            MetadataWidths next = current_widths
                ? max_widths(*current_widths, needed)
                : MetadataWidths{needed.id, 1, needed.length, 1, needed.offset};
            if (widths_equal(next, candidate)) {
                WidthPlanOutcome outcome{};
                outcome.current_widths = baseline;
                outcome.planned_widths = next;
                outcome.header_bytes = header_bytes;
                outcome.total_bytes = start;
                outcome.id_widened = next.id > baseline.id;
                outcome.type_widened = next.type > baseline.type;
                outcome.length_widened = next.length > baseline.length;
                outcome.reference_widened = next.reference > baseline.reference;
                outcome.offset_widened = next.offset > baseline.offset;
                if (!widths_equal(next, baseline) && affected.empty()) {
                    for (const auto& section : sections) {
                        affected.push_back(section.id);
                    }
                }
                outcome.affected_sections = std::move(affected);
                if (widths_equal(next, baseline)) {
                    outcome.action = WidthPlanAction::unchanged;
                } else if (policy == WidthGrowthPolicy::reject) {
                    outcome.action = WidthPlanAction::reject;
                    outcome.reason = DocumentError{Code::invalid_width, 8, std::nullopt};
                } else {
                    outcome.action = WidthPlanAction::reencode;
                }
                return outcome;
            }
            candidate = next;
        }
        return DocumentError{Code::invalid_width, 8, std::nullopt};
    });
}

[[nodiscard]] inline DocumentResult<WidthPlanOutcome> plan_container_widths_impl(
    std::span<const ContainerSection> sections,
    std::span<const FeatureEnvelope> features,
    std::optional<MetadataWidths> current_widths,
    WidthGrowthPolicy policy,
    std::size_t max_output_bytes,
    const std::shared_ptr<OperationContext>& context = {}) {
    return plan_container_extents(sections, [](const auto& section) { return section.document.size(); },
                                  features, current_widths, policy, max_output_bytes, context);
}

}  // namespace ddm::detail
