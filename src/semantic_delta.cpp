// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/semantic_delta.hpp"
#include "ddm/numeric.hpp"
#include "error_boundary.hpp"

#include <unordered_set>

namespace ddm {
namespace {

using Code = DocumentErrorCode;

DocumentError error(Code code, std::optional<std::uint64_t> id = std::nullopt) {
    DocumentError err{code, 0, id};
    err.path.field_id = id;
    return err;
}

DocumentResult<FieldValue> arithmetic(
    const DocumentReader& reader, const FieldValue& value, const FieldDelta& edit) {
    const auto context = reader.operation_context();
    detail::context_checkpoint(context);
    const bool add = edit.operation == FieldDeltaKind::add;
    if (value.type == ValueType::decimal) {
        DecimalLimits dec_limits;
        dec_limits.integer.context = context;
        const FieldValue operand{value.type, {edit.payload.begin(), edit.payload.end()}};
        const auto left = decode_decimal(reader, value, dec_limits);
        const auto right = decode_decimal(reader, operand, dec_limits);
        if (const auto* problem = std::get_if<DocumentError>(&left)) {
            return error(problem->code, edit.id);
        }
        if (const auto* problem = std::get_if<DocumentError>(&right)) {
            return error(problem->code, edit.id);
        }
        Decimal result;
        const auto& lhs = std::get<Decimal>(left);
        const auto& rhs = std::get<Decimal>(right);
        const auto status = add ? lhs.add(rhs, result, dec_limits) : lhs.subtract(rhs, result, dec_limits);
        if (status != DecimalError::none) {
            return error(status == DecimalError::cancelled ? Code::cancelled
                       : status == DecimalError::resource_limit ? Code::resource_limit
                                                                : Code::constraint_violation,
                         edit.id);
        }
        return encode_decimal(result, reader.info().length_width, dec_limits);
    }
    IntegerLimits int_limits;
    int_limits.context = context;
    const auto left = decode_integer(value, int_limits);
    if (const auto* problem = std::get_if<DocumentError>(&left)) {
        return error(problem->code, edit.id);
    }
    const auto& lhs = std::get<Integer>(left);
    Integer operand(lhs.kind());
    auto status = Integer::from_bytes(edit.payload, lhs.kind(), operand, int_limits);
    if (status == IntegerError::none) {
        status = lhs.apply(add ? IntegerOperation::add : IntegerOperation::subtract, operand, operand, int_limits);
    }
    if (status != IntegerError::none) {
        return error(status == IntegerError::cancelled ? Code::cancelled
                   : status == IntegerError::resource_limit ? Code::resource_limit
                                                            : Code::constraint_violation,
                     edit.id);
    }
    return encode_integer(operand, int_limits);
}

}  // namespace

DocumentResult<std::vector<std::byte>> apply_field_delta(
    std::span<const std::byte> source, std::span<const FieldDelta> changes,
    std::optional<Sha256Digest> expected_base, std::size_t max_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        detail::context_checkpoint(limits.context);
        if (source.size() > limits.max_file_bytes || changes.size() > limits.max_fields ||
            changes.size() > max_bytes / (sizeof(FieldMutation) + sizeof(FieldValue))) {
            return error(Code::resource_limit);
        }
        if (expected_base) {
            if (limits.context) {
                detail::require_status(limits.context->charge_work(source.size()));
            }
            const auto actual = sha256(source);
            if (const auto* problem = std::get_if<TransformError>(&actual)) {
                return error(*problem == TransformError::provider_unavailable
                                 ? Code::provider_unavailable : Code::io_error);
            }
            if (std::get<Sha256Digest>(actual) != *expected_base) {
                return error(Code::integrity_failure);
            }
        }
        const auto opened = DocumentReader::open_memory(source, limits);
        if (const auto* problem = std::get_if<DocumentError>(&opened)) {
            return *problem;
        }
        const auto& reader = std::get<DocumentReader>(opened);
        if (reader.profile() != Profile::standard || reader.root_kind() != RootKind::fields) {
            return error(Code::unsupported_feature);
        }
        if (reader.info().entry_count != 0 && changes.size() > max_bytes / reader.info().entry_count) {
            return error(Code::resource_limit);
        }

        OperationContext::AllocationLease scratch_lease;
        if (limits.context) {
            auto [status, acquired] = OperationContext::AllocationLease::acquire(
                limits.context, changes.size() * (sizeof(FieldMutation) + sizeof(FieldValue)));
            detail::require_status(status);
            scratch_lease = std::move(acquired);
        }
        std::unordered_set<std::uint64_t> ids;
        std::vector<FieldMutation> mutations;
        std::vector<FieldValue> owned;
        mutations.reserve(changes.size());
        owned.reserve(changes.size());
        auto remaining = max_bytes;
        for (const auto& edit : changes) {
            detail::context_checkpoint(limits.context);
            if (limits.context) {
                detail::require_status(limits.context->charge_work(1));
            }
            const auto* field = reader.field_definition(edit.id);
            if (!field || !ids.insert(edit.id).second) {
                return error(Code::invalid_structure, edit.id);
            }
            if (edit.expectation != FieldExpectation::any && edit.expectation != FieldExpectation::missing &&
                edit.expectation != FieldExpectation::equal) {
                return error(Code::unsupported_feature, edit.id);
            }
            if (edit.payload.size() > limits.max_value_bytes ||
                edit.expected_payload.size() > limits.max_value_bytes) {
                return error(Code::resource_limit, edit.id);
            }
            const bool calculate =
                edit.operation == FieldDeltaKind::add || edit.operation == FieldDeltaKind::subtract;
            std::optional<FieldValue> current;
            if (edit.expectation != FieldExpectation::any || calculate) {
                auto read = reader.field(edit.id);
                if (const auto* problem = std::get_if<DocumentError>(&read)) {
                    return *problem;
                }
                current = std::get<std::optional<FieldValue>>(std::move(read));
            }
            if (edit.expectation == FieldExpectation::missing && current) {
                return error(Code::constraint_violation, edit.id);
            }
            if (edit.expectation == FieldExpectation::equal) {
                if (!current) {
                    return error(Code::constraint_violation, edit.id);
                }
                if (field->type_id == static_cast<unsigned>(ValueType::dynamic)) {
                    return error(Code::unsupported_feature, edit.id);
                }
                const FieldValue expected{current->type,
                                          {edit.expected_payload.begin(), edit.expected_payload.end()}};
                const auto match = reader.canonical_equal(*current, expected);
                if (const auto* problem = std::get_if<DocumentError>(&match)) {
                    return error(problem->code, edit.id);
                }
                if (!std::get<bool>(match)) {
                    return error(Code::constraint_violation, edit.id);
                }
            }

            if (edit.operation == FieldDeltaKind::remove) {
                if (!edit.payload.empty()) {
                    return error(Code::invalid_structure, edit.id);
                }
                mutations.push_back({edit.id, std::nullopt});
            } else if (edit.operation == FieldDeltaKind::set) {
                mutations.push_back({edit.id, edit.payload});
            } else if (calculate) {
                if (!current || field->type_id == static_cast<unsigned>(ValueType::dynamic)) {
                    return error(Code::constraint_violation, edit.id);
                }
                auto result = arithmetic(reader, *current, edit);
                if (const auto* problem = std::get_if<DocumentError>(&result)) {
                    return error(problem->code, edit.id);
                }
                const auto& saved = owned.emplace_back(std::get<FieldValue>(std::move(result)));
                if (saved.bytes.size() > remaining) {
                    return error(Code::resource_limit, edit.id);
                }
                if (limits.context) {
                    detail::require_status(scratch_lease.add(saved.bytes.capacity()));
                }
                remaining -= saved.bytes.size();
                mutations.push_back({edit.id, saved.bytes});
            } else {
                return error(Code::unsupported_feature, edit.id);
            }
        }
        return mutate_standard_fields(source, mutations, max_bytes, limits);
    });
}

}  // namespace ddm
