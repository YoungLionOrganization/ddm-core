// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/schema.hpp"
#include "ddm/binary.hpp"

#include <algorithm>

namespace ddm {
namespace {

using Code = DocumentErrorCode;

std::optional<DocumentError> check_field(
    const DocumentReader& reader, const std::optional<FieldValue>& value,
    const SchemaFieldConstraint& rule, DecimalLimits limits) {
    const DocumentError violation{Code::constraint_violation, 0, rule.id};
    if (!value) {
        return rule.required ? std::optional{violation} : std::nullopt;
    }
    if (value->type == ValueType::null) {
        return rule.nullable ? std::nullopt : std::optional{violation};
    }
    if ((!rule.allowed_types.empty() && std::ranges::find(rule.allowed_types, value->type) == rule.allowed_types.end()) ||
        (rule.minimum_bytes && value->bytes.size() < *rule.minimum_bytes) ||
        (rule.maximum_bytes && value->bytes.size() > *rule.maximum_bytes)) {
        return violation;
    }
    if (rule.minimum_items || rule.maximum_items) {
        switch (value->type) {
            case ValueType::list:
            case ValueType::tuple:
            case ValueType::map:
            case ValueType::set:
            case ValueType::record:
                break;
            default:
                return violation;
        }
        BinaryReader payload(value->bytes);
        std::uint64_t count = 0;
        if (payload.read_uint_le(reader.info().length_width, count) != BinaryError::none) {
            return DocumentError{Code::invalid_structure, 0, rule.id};
        }
        if ((rule.minimum_items && count < *rule.minimum_items) ||
            (rule.maximum_items && count > *rule.maximum_items)) {
            return violation;
        }
    }
    for (const auto* bound : {&rule.minimum_value, &rule.maximum_value}) {
        if (*bound) {
            auto compared = compare_numeric(reader, *value, **bound, limits);
            if (auto* problem = std::get_if<DocumentError>(&compared)) {
                problem->field_id = rule.id;
                return *problem;
            }
            const auto order = std::get<std::strong_ordering>(compared);
            if (bound == &rule.minimum_value ? order < 0 : order > 0) {
                return violation;
            }
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<DocumentError> validate_schema_record(
    const DocumentReader& reader, std::uint64_t ordinal, std::span<const SchemaFieldConstraint> rules,
    bool resolve_defaults, DecimalLimits limits) {
    if (!reader.schema_info() || ordinal >= reader.info().entry_count) {
        return DocumentError{Code::invalid_structure, 0, std::nullopt};
    }
    for (const auto& rule : rules) {
        if ((rule.minimum_bytes && rule.maximum_bytes && *rule.minimum_bytes > *rule.maximum_bytes) ||
            (rule.minimum_items && rule.maximum_items && *rule.minimum_items > *rule.maximum_items)) {
            return DocumentError{Code::invalid_structure, 0, rule.id};
        }
        const auto field = resolve_defaults ? reader.resolved_record_field(ordinal, rule.id)
                                            : reader.record_field(ordinal, rule.id);
        if (const auto* problem = std::get_if<DocumentError>(&field)) {
            return *problem;
        }
        if (const auto problem = check_field(reader, std::get<std::optional<FieldValue>>(field), rule, limits)) {
            return problem;
        }
    }
    return std::nullopt;
}

}  // namespace ddm
