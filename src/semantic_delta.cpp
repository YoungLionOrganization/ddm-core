// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/semantic_delta.hpp"
#include "ddm/numeric.hpp"
#include "ddm/storage.hpp"
#include "error_boundary.hpp"

#include <algorithm>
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

std::optional<DocumentError> check_digest(std::span<const std::byte> bytes,
                                          const std::optional<Sha256Digest>& expected,
                                          const std::shared_ptr<OperationContext>& context) {
    if (!expected) return std::nullopt;
    if (context) detail::require_status(context->charge_work(bytes.size()));
    const auto actual = sha256(bytes);
    if (const auto* problem = std::get_if<TransformError>(&actual)) {
        return error(*problem == TransformError::provider_unavailable
                         ? Code::provider_unavailable : Code::io_error);
    }
    if (std::get<Sha256Digest>(actual) != *expected) return error(Code::integrity_failure);
    return std::nullopt;
}

DocumentResult<std::vector<std::byte>> apply_batch(
    std::span<const std::byte> source, std::span<const FieldDelta> changes,
    std::optional<Sha256Digest> expected_base, std::size_t max_bytes, const ReadLimits& limits,
    bool ordered_step) {
    return detail::translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
        detail::context_checkpoint(limits.context);
        // The snapshot API also bounds its variable-size scratch arrays
        // by max_bytes. An ordered step has at most one scratch entry.
        if (source.size() > limits.max_file_bytes || changes.size() > limits.max_fields ||
            (!ordered_step && changes.size() > max_bytes / (sizeof(FieldMutation) + sizeof(FieldValue)))) {
            return error(Code::resource_limit);
        }
        if (const auto problem = check_digest(source, expected_base, limits.context)) return *problem;
        const auto opened = DocumentReader::open_memory(source, limits);
        if (const auto* problem = std::get_if<DocumentError>(&opened)) {
            return *problem;
        }
        const auto& reader = std::get<DocumentReader>(opened);
        if (reader.profile() != Profile::standard || reader.root_kind() != RootKind::fields) {
            return error(Code::unsupported_feature);
        }
        if (!ordered_step && reader.info().entry_count != 0 && changes.size() > max_bytes / reader.info().entry_count) {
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

DocumentResult<std::vector<std::byte>> apply_step(
    std::span<const std::byte> source, const FieldTransactionStep* step,
    std::size_t cap, const ReadLimits& limits) {
    if (step) {
        if (const auto* nested = std::get_if<RecordFieldReplacement>(step)) {
            return replace_standard_record_field(source, nested->path, nested->replacement, cap, limits);
        }
        return apply_batch(source, std::span{&std::get<FieldDelta>(*step), 1}, std::nullopt, cap, limits, true);
    }
    return apply_batch(source, {}, std::nullopt, cap, limits, true);
}

template<class Step>
DocumentResult<std::vector<std::byte>> run_ordered(
    std::span<const std::byte> source, std::span<const Step> changes,
    const OrderedFieldDeltaOptions& options, const ReadLimits& limits) {
    using Bytes = std::vector<std::byte>;
    return detail::translate_document_result([&]() -> DocumentResult<Bytes> {
        const auto& context = limits.context;
        detail::context_checkpoint(context);
        if (changes.size() > options.max_operations || source.size() > limits.max_file_bytes)
            return error(Code::resource_limit);
        if (const auto problem = check_digest(source, options.expected_base, context)) return *problem;

        // Treat the empty batch as a validated copy. Each nonempty step
        // sees only the previous private snapshot, never a partially edited one.
        auto remaining = options.max_staged_bytes;
        OperationContext::RetainedLease retained;
        Bytes staged;
        const auto steps = std::max<std::size_t>(1, changes.size());
        for (std::size_t i = 0; i < steps; ++i) {
            const FieldTransactionStep step = changes.empty() ? FieldTransactionStep{} : changes[i];
            const auto cap = static_cast<std::size_t>(std::min<std::uint64_t>(remaining, limits.max_file_bytes));
            auto next = apply_step(source, changes.empty() ? nullptr : &step, cap, limits);
            // Writers check wire validity. Enforce tighter caller limits
            // on both kinds of private result before advancing.
            if (const auto* bytes = std::get_if<Bytes>(&next)) {
                const auto verified = DocumentReader::open_memory(*bytes, limits);
                if (const auto* problem = std::get_if<DocumentError>(&verified)) {
                    next = *problem;
                } else if (auto failure = std::get<DocumentReader>(verified).validate_all()) {
                    next = std::move(*failure);
                }
            }
            if (auto* problem = std::get_if<DocumentError>(&next)) {
                if (!changes.empty()) problem->path.logical_index = i;
                return std::move(*problem);
            }
            staged = std::get<Bytes>(std::move(next));
            remaining -= staged.size();
            source = staged;

            // The writer's output lease ends at return. Charge the retained
            // snapshot while the next step reads it and encodes its successor.
            retained = {};
            if (i + 1 < changes.size()) {
                auto [status, lease] = OperationContext::RetainedLease::acquire(context, staged.capacity());
                if (status != OperationStatus::ok) {
                    const auto* field = std::get_if<FieldDelta>(&step);
                    const auto id = field ? field->id : std::get<RecordFieldReplacement>(step).path.back();
                    auto problem = error(detail::from_operation_status(status), id);
                    problem.path.logical_index = i;
                    return problem;
                }
                retained = std::move(lease);
            }
        }
        detail::context_checkpoint(context);
        if (const auto problem = check_digest(staged, options.expected_target, context)) return *problem;
        detail::context_checkpoint(context);
        return staged;
    });
}

}  // namespace

DocumentResult<std::vector<std::byte>> apply_field_delta(
    std::span<const std::byte> source, std::span<const FieldDelta> changes,
    std::optional<Sha256Digest> expected_base, std::size_t max_bytes, ReadLimits limits) {
    return apply_batch(source, changes, expected_base, max_bytes, limits, false);
}

DocumentResult<std::vector<std::byte>> apply_ordered_field_delta(
    std::span<const std::byte> source, std::span<const FieldDelta> changes,
    OrderedFieldDeltaOptions options, ReadLimits limits) {
    return run_ordered(source, changes, options, limits);
}

std::optional<DocumentError> publish_field_transaction(
    std::span<const std::byte> source, std::span<const FieldTransactionStep> changes,
    const std::filesystem::path& target, OrderedFieldDeltaOptions options, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        auto candidate = run_ordered(source, changes, options, limits);
        if (const auto* problem = std::get_if<DocumentError>(&candidate)) return *problem;
        const auto& bytes = std::get<std::vector<std::byte>>(candidate);
        auto [status, lease] = OperationContext::RetainedLease::acquire(limits.context, bytes.capacity());
        detail::require_status(status);
        return publish_snapshot(target, bytes, limits);
    });
}

}  // namespace ddm
