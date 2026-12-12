// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/schema.hpp"
#include "ddm/semantic_delta.hpp"

#include "../src/float_bits.hpp"
#include "float_environment.hpp"
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstdio>

#define CHECK_FLOAT(expr) do { if (!(expr)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #expr); return EXIT_FAILURE; } } while (false)

int main() {
    using namespace ddm;
    using B = std::byte;
    constexpr auto header = std::to_array<unsigned char>({
        'D', 'D', 'M', 0, 1, 1, 1, 0, 1, 1, 2, 1, 1, 0, 18, 0, 0, 0, 0, 0,
    });
    const auto context = std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(std::span{header})));
    Decimal decimal;
    if (Decimal::parse("18446744073709551616.00", decimal) != DecimalError::none) {
        return EXIT_FAILURE;
    }
    const auto encoded_decimal = std::get<FieldValue>(encode_decimal(decimal, 2));
    const auto int_payload = FieldValue{ValueType::unsigned_integer,
        {B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{0}, B{1}, B{0}}};
    const auto integer = std::get<Integer>(decode_integer(int_payload));
    if (integer.bit_width() != 65 ||
        std::get<FieldValue>(encode_integer(integer)).bytes.size() != 9 ||
        !std::get<Decimal>(decode_decimal(context, encoded_decimal)).same_representation(decimal) ||
        std::get<std::strong_ordering>(compare_numeric(context, encoded_decimal, int_payload)) != 0) {
        return EXIT_FAILURE;
    }
    const auto negative = FieldValue{ValueType::integer, {B{0xff}, B{0xff}}};
    if (std::get<std::strong_ordering>(compare_numeric(context, negative, int_payload)) >= 0 ||
        std::get<DocumentError>(decode_integer(int_payload, {64, 1024})).code != DocumentErrorCode::resource_limit ||
        std::get<DocumentError>(encode_decimal(decimal, 0)).code != DocumentErrorCode::invalid_width ||
        std::get<DocumentError>(decode_decimal(context, {ValueType::decimal, {B{1}}})).code !=
            DocumentErrorCode::truncated_input) {
        return EXIT_FAILURE;
    }
    constexpr auto schema = std::to_array<unsigned char>({
        'D', 'D', 'M', 0, 1, 1, 2, 0, 1, 1, 1, 1, 1, 1, 17, 0, 0,
        6, 2, 7, 1, 2, 4, 3, 2, 1, 6, 5, 0, 2,
        3, 2, 2, 0, 4, 3, 1, 0, 0,
    });
    const auto records = std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(std::span{schema})));
    constexpr std::array allowed{ValueType::unsigned_integer};
    std::array rules{SchemaFieldConstraint{.id = 4, .required = true, .allowed_types = allowed},
                     SchemaFieldConstraint{.id = 6, .required = true, .nullable = true, .maximum_bytes = 0}};
    const auto missing = validate_schema_record(records, 0, rules);
    if (!missing || missing->code != DocumentErrorCode::constraint_violation || missing->field_id != 4 ||
        validate_schema_record(records, 1, rules)) {
        return EXIT_FAILURE;
    }
    rules[0].required = false;
    rules[1].nullable = false;
    rules[0].minimum_value = std::get<FieldValue>(encode_integer(Integer::from_signed(-1)));
    if (validate_schema_record(records, 0, rules) ||
        validate_schema_record(records, 1, rules)->field_id != 6) {
        return EXIT_FAILURE;
    }
    rules[1].nullable = true;
    rules[0].minimum_value = std::get<FieldValue>(encode_integer(Integer::from_unsigned(1)));
    const auto below_minimum = validate_schema_record(records, 1, rules);
    if (!below_minimum || below_minimum->code != DocumentErrorCode::constraint_violation ||
        below_minimum->field_id != 4) {
        return EXIT_FAILURE;
    }
    const std::array target{
        SchemaFieldInput{6, ValueType::string, 0, false, true},
        SchemaFieldInput{4, ValueType::unsigned_integer, 3, true},
        SchemaFieldInput{9, ValueType::boolean, 1, true},
    };
    const auto upgraded = std::get<std::vector<B>>(migrate_schema_records(
        records, {7, 2}, target, SchemaLayout::presence, {1, 1, 1, 1, 1}));
    const auto migrated = std::get<DocumentReader>(DocumentReader::open_memory(upgraded));
    const auto missing_value = std::get<std::optional<FieldValue>>(migrated.record_field(0, 4));
    const auto empty = std::get<std::optional<FieldValue>>(migrated.record_field(0, 6));
    const auto nullable = std::get<std::optional<FieldValue>>(migrated.record_field(1, 6));
    const auto grown = std::get<std::optional<FieldValue>>(migrated.record_field(1, 4));
    if (migrated.schema_info()->revision != 2 || missing_value || !empty ||
        empty->type != ValueType::string || !empty->bytes.empty() || !nullable ||
        nullable->type != ValueType::null || !grown || grown->bytes != std::vector<B>(3)) {
        return EXIT_FAILURE;
    }
    const auto dropped = migrate_schema_records(
        records, {7, 2}, std::span{target}.first(1), SchemaLayout::presence, {1, 1, 1, 1, 1});
    if (std::get<DocumentError>(dropped).code != DocumentErrorCode::constraint_violation) {
        return EXIT_FAILURE;
    }
    // The nested decimal retains its sign extension and scale when both
    // the tuple framing and the component lengths grow.
    constexpr auto old_tuple = std::to_array<B>(
        {B{1}, B{7}, B{6}, B{2}, B{0x2a}, B{0}, B{2}, B{0xff}, B{0xff}});
    constexpr auto wide_tuple = std::to_array<B>(
        {B{1}, B{0}, B{7}, B{0}, B{8}, B{0}, B{2}, B{0}, B{0x2a}, B{0}, B{2}, B{0}, B{0xff}, B{0xff}});
    const std::array old_desc{SchemaFieldInput{5, ValueType::tuple, 0, true, false,
        RecordValueInput{ValueType::tuple, old_tuple}}};
    const std::array new_desc{SchemaFieldInput{5, ValueType::tuple, 0, true, false,
        RecordValueInput{ValueType::tuple, wide_tuple}}};
    const std::array<std::optional<RecordValueInput>, 1> absent{};
    const std::array present{std::optional{RecordValueInput{ValueType::tuple, old_tuple}}};
    const std::array tuple_rows{RecordInput{absent}, RecordInput{present}};
    const auto old_schema = std::get<std::vector<B>>(encode_schema_records(
        {45, 1}, old_desc, tuple_rows, SchemaLayout::presence, {1, 1, 1, 1, 1}));
    const auto old_reader = std::get<DocumentReader>(DocumentReader::open_memory(old_schema));
    const auto wide_schema = migrate_schema_records(
        old_reader, {45, 2}, new_desc, SchemaLayout::presence, {2, 2, 2, 2, 2});
    const auto* wide_bytes = std::get_if<std::vector<B>>(&wide_schema);
    if (!wide_bytes) {
        return EXIT_FAILURE;
    }
    const auto wide_reader = std::get<DocumentReader>(DocumentReader::open_memory(*wide_bytes));
    const auto raw = std::get<std::optional<FieldValue>>(wide_reader.record_field(1, 5));
    const auto resolved = std::get<std::optional<FieldValue>>(wide_reader.resolved_record_field(0, 5));
    if (wide_reader.validate_all() || !raw || !resolved ||
        std::get<std::optional<FieldValue>>(wide_reader.record_field(0, 5)) ||
        !std::ranges::equal(raw->bytes, wide_tuple) || !std::ranges::equal(resolved->bytes, wide_tuple)) {
        return EXIT_FAILURE;
    }
    const auto incompatible = migrate_schema_records(
        old_reader, {45, 2}, old_desc, SchemaLayout::presence, {2, 2, 2, 2, 2});
    if (std::get<DocumentError>(incompatible).code != DocumentErrorCode::constraint_violation) {
        return EXIT_FAILURE;
    }
    const std::array schema_extra{FeatureEnvelope{610, false, {B{0x42}, B{0x99}}}};
    const auto featured_schema = std::get<std::vector<B>>(encode_schema_records(
        {46, 1}, old_desc, tuple_rows, SchemaLayout::presence, {1, 1, 1, 1, 1}, 64 * 1024, schema_extra));
    const auto featured_reader = std::get<DocumentReader>(DocumentReader::open_memory(featured_schema));
    const auto preserved_migration = migrate_schema_records(
        featured_reader, {46, 2}, old_desc, SchemaLayout::presence, {1, 1, 1, 1, 1});
    if (std::holds_alternative<DocumentError>(preserved_migration)) {
        return EXIT_FAILURE;
    }
    const auto preserved_reader = std::get<DocumentReader>(
        DocumentReader::open_memory(std::get<std::vector<B>>(preserved_migration)));
    if (preserved_reader.validate_all() || preserved_reader.features().size() != 1 ||
        preserved_reader.features()[0].id != 610) {
        return EXIT_FAILURE;
    }
    const auto widened_with_features = migrate_schema_records(
        featured_reader, {46, 2}, new_desc, SchemaLayout::presence, {2, 2, 2, 2, 2});
    if (std::get<DocumentError>(widened_with_features).code != DocumentErrorCode::unsupported_feature) {
        return EXIT_FAILURE;
    }
    constexpr std::array age{B{20}};
    constexpr std::array padded_age{B{20}, B{0}};
    constexpr std::array increment{B{2}};
    constexpr std::array label{B{'a'}};
    const std::array base_fields{
        StandardField{1, "age", ValueType::unsigned_integer, age},
        StandardField{2, "label", ValueType::string, label},
    };
    const auto base = std::get<std::vector<B>>(encode_standard_fields(base_fields));
    const std::array changes{
        FieldDelta{1, FieldDeltaKind::add, increment, FieldExpectation::equal, padded_age},
        FieldDelta{2, FieldDeltaKind::set, {}, FieldExpectation::equal, label},
    };
    const auto changed = std::get<std::vector<B>>(apply_field_delta(base, changes));
    const auto updated = std::get<DocumentReader>(DocumentReader::open_memory(changed));
    const auto age_after = std::get<std::optional<FieldValue>>(updated.field(1));
    const auto label_after = std::get<std::optional<FieldValue>>(updated.field(2));
    if (!age_after || age_after->bytes != std::vector{B{22}} || !label_after ||
        label_after->type != ValueType::string || !label_after->bytes.empty()) {
        return EXIT_FAILURE;
    }
    const auto conflict = apply_field_delta(changed, changes);
    if (std::get<DocumentError>(conflict).code != DocumentErrorCode::constraint_violation) {
        return EXIT_FAILURE;
    }
    const std::array unknown_guard{
        FieldDelta{2, FieldDeltaKind::remove, {}, static_cast<FieldExpectation>(99)},
    };
    const auto rejected = apply_field_delta(changed, unknown_guard);
    if (std::get<DocumentError>(rejected).code != DocumentErrorCode::unsupported_feature) {
        return EXIT_FAILURE;
    }
    const std::array removal{FieldDelta{2, FieldDeltaKind::remove, {}, FieldExpectation::equal, {}}};
    const auto removed = std::get<std::vector<B>>(apply_field_delta(changed, removal));
    const auto final = std::get<DocumentReader>(DocumentReader::open_memory(removed));
    if (std::get<std::optional<FieldValue>>(final.field(2)) || !final.field_definition(2)) {
        return EXIT_FAILURE;
    }

    auto num_ctx = OperationContext::create();
    IntegerLimits int_lim{65'536, 64 * 1024 * 1024, num_ctx};
    const auto lhs_int = Integer::from_unsigned(42);
    const auto rhs_int = Integer::from_unsigned(8);
    Integer sum_int;
    if (lhs_int.apply(IntegerOperation::add, rhs_int, sum_int, int_lim) != IntegerError::none ||
        num_ctx->usage().work == 0) {
        return EXIT_FAILURE;
    }
    const auto work_before_dec = num_ctx->usage().work;
    DecimalLimits dec_lim{int_lim, 65'536};
    Decimal parsed_dec;
    std::string dec_str;
    if (Decimal::parse("12.34", parsed_dec, dec_lim) != DecimalError::none ||
        parsed_dec.to_string(dec_str, dec_lim) != DecimalError::none ||
        !std::holds_alternative<std::strong_ordering>(
            compare_numeric(context, encoded_decimal, int_payload, dec_lim)) ||
        num_ctx->usage().work <= work_before_dec) {
        return EXIT_FAILURE;
    }

    OperationLimits tight_work_lim;
    tight_work_lim.max_work = 0;
    auto tight_work_ctx = OperationContext::create(tight_work_lim);
    IntegerLimits tight_int_lim{65'536, 64 * 1024 * 1024, tight_work_ctx};
    DecimalLimits tight_dec_lim{tight_int_lim, 65'536};
    if (lhs_int.apply(IntegerOperation::add, rhs_int, sum_int, tight_int_lim) != IntegerError::resource_limit ||
        Decimal::parse("1.23", parsed_dec, tight_dec_lim) != DecimalError::resource_limit) {
        return EXIT_FAILURE;
    }

    CancellationToken num_token;
    num_token.cancel();
    auto cancelled_num_ctx = OperationContext::create({}, num_token);
    IntegerLimits cancelled_int_lim{65'536, 64 * 1024 * 1024, cancelled_num_ctx};
    DecimalLimits cancelled_dec_lim{cancelled_int_lim, 65'536};
    OperationLimits expired_lim;
    expired_lim.deadline = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    IntegerLimits expired_int_lim{65'536, 64 * 1024 * 1024, OperationContext::create(expired_lim)};
    DecimalLimits expired_dec_lim{expired_int_lim, 65'536};
    if (lhs_int.apply(IntegerOperation::add, rhs_int, sum_int, cancelled_int_lim) != IntegerError::cancelled ||
        Decimal::parse("1.23", parsed_dec, cancelled_dec_lim) != DecimalError::cancelled ||
        lhs_int.apply(IntegerOperation::add, rhs_int, sum_int, expired_int_lim) != IntegerError::cancelled ||
        Decimal::parse("1.23", parsed_dec, expired_dec_lim) != DecimalError::cancelled) {
        return EXIT_FAILURE;
    }

    CancellationToken schema_token;
    auto schema_ctx = OperationContext::create({}, schema_token);
    const auto ctx_records = std::get<DocumentReader>(
        DocumentReader::open_memory(std::as_bytes(std::span{schema}), {.context = schema_ctx}));
    const std::array diag_rules{SchemaFieldConstraint{.id = 4, .required = true}};
    const auto diag_err = validate_schema_record(ctx_records, 0, diag_rules);
    if (!diag_err || diag_err->code != DocumentErrorCode::constraint_violation || diag_err->field_id != 4 ||
        diag_err->path.field_id != 4 || diag_err->path.logical_index != 0 ||
        diag_err->path.profile != Profile::schema || diag_err->path.version != FormatVersion{1, 1} ||
        !diag_err->path.schema || diag_err->path.schema->id != 7 || diag_err->path.schema->revision != 1) {
        return EXIT_FAILURE;
    }
    schema_token.cancel();
    const auto cancelled_schema_err = validate_schema_record(ctx_records, 0, diag_rules);
    if (!cancelled_schema_err || cancelled_schema_err->code != DocumentErrorCode::cancelled) {
        return EXIT_FAILURE;
    }

    auto mig_ctx = OperationContext::create();
    {
        const auto mig_records = std::get<DocumentReader>(
            DocumentReader::open_memory(std::as_bytes(std::span{schema}), {.context = mig_ctx}));
        const auto mig_res = migrate_schema_records(
            mig_records, {7, 2}, target, SchemaLayout::presence, {1, 1, 1, 1, 1}, 64 * 1024 * 1024, mig_ctx);
        if (!std::holds_alternative<std::vector<B>>(mig_res) ||
            mig_ctx->usage().output_bytes == 0 || mig_ctx->usage().work == 0 ||
            mig_ctx->usage().allocated_bytes == 0) {
            return EXIT_FAILURE;
        }
        mig_ctx->cancel();
        if (std::get<DocumentError>(migrate_schema_records(
                mig_records, {7, 2}, target, SchemaLayout::presence, {1, 1, 1, 1, 1}, 64 * 1024 * 1024, mig_ctx))
                .code != DocumentErrorCode::cancelled) {
            return EXIT_FAILURE;
        }
    }
    if (mig_ctx->usage().live_allocated_bytes != 0) {
        return EXIT_FAILURE;
    }

    constexpr std::array counter_val{B{10}};
    const std::array ctx_base_fields{StandardField{1, "counter", ValueType::unsigned_integer, counter_val}};
    const auto delta_base = std::get<std::vector<B>>(encode_standard_fields_v1_1(ctx_base_fields));
    constexpr std::array five{B{5}};
    constexpr std::array twenty{B{20}};
    const std::array add_delta{FieldDelta{1, FieldDeltaKind::add, five}};
    const std::array sub_underflow{FieldDelta{1, FieldDeltaKind::subtract, twenty}};
    auto delta_ctx = OperationContext::create();
    const auto delta_ok = apply_field_delta(delta_base, add_delta, std::nullopt, 64 * 1024, {.context = delta_ctx});
    if (!std::holds_alternative<std::vector<B>>(delta_ok) ||
        delta_ctx->usage().input_bytes == 0 || delta_ctx->usage().output_bytes == 0 ||
        delta_ctx->usage().work == 0 || delta_ctx->usage().live_allocated_bytes != 0) {
        return EXIT_FAILURE;
    }
    if (std::get<DocumentError>(apply_field_delta(delta_base, sub_underflow, std::nullopt, 64 * 1024,
                                                  {.context = delta_ctx})).code !=
        DocumentErrorCode::constraint_violation) {
        return EXIT_FAILURE;
    }
    delta_ctx->cancel();
    if (std::get<DocumentError>(apply_field_delta(delta_base, add_delta, std::nullopt, 64 * 1024,
                                                  {.context = delta_ctx})).code != DocumentErrorCode::cancelled) {
        return EXIT_FAILURE;
    }
    const auto ft = ValueType::floating;
    CHECK_FLOAT(std::get<FloatBits>(decode_float({ft, {B{}, B{}, B{128}, B{63}}})) == FloatBits{0x3f800000u});
    CHECK_FLOAT(std::get<FloatBits>(decode_float({ft, {B{}, B{}, B{}, B{}, B{}, B{}, B{240}, B{63}}}))
                == FloatBits{0x3ff0000000000000ULL});
    CHECK_FLOAT(std::get<DocumentError>(decode_float(negative)).code == DocumentErrorCode::unsupported_feature);
    for (unsigned n = 0; n <= 9; ++n) {
        if (n != 4 && n != 8)
            CHECK_FLOAT(std::get<DocumentError>(decode_float({ft, std::vector<B>(n)})).code ==
                        DocumentErrorCode::invalid_structure);
    }
    for (FloatBits bits : std::vector<FloatBits>{
             0u, 0x80000000u, 1u, 0x007fffffu, 0x00800000u, 0x7f7fffffu, 0x7f800000u,
             0xff800000u, 0x7f800001u, 0xffc01234u, 0ULL, 0x8000000000000000ULL, 1ULL,
             0xfffffffffffffULL, 0x10000000000000ULL, 0x7fefffffffffffffULL, 0x7ff0000000000000ULL,
             0xfff0000000000000ULL, 0x7ff0000000000001ULL, 0xfff8000000001234ULL}) {
        const auto field = std::get<FieldValue>(encode_float(bits));
        CHECK_FLOAT(field.type == ft && field.bytes.size() == (bits.index() ? 8 : 4));
        std::visit([&](auto x) {
            for (auto b : field.bytes) {
                if (b != static_cast<B>(x & 255)) std::abort();
                x >>= 8;
            }
        }, bits);
        CHECK_FLOAT(std::get<FloatBits>(decode_float(field)) == bits);
    }
    for (bool wide : {false, true}) {
        const auto unit = wide ? 1ULL << 52 : 1ULL << 23;
        const auto inf = wide ? 0x7ff0000000000000ULL : 0x7f800000ULL;
        for (bool sign : {false, true}) {
            const auto check_class = [&](std::uint64_t raw, FloatClass expected) {
                raw |= std::uint64_t(sign) << (wide ? 63 : 31);
                const auto c = classify_float(wide ? FloatBits{raw} : FloatBits{std::uint32_t(raw)});
                return c.category == expected && c.negative == sign;
            };
            CHECK_FLOAT(check_class(0, FloatClass::zero) && check_class(1, FloatClass::subnormal));
            CHECK_FLOAT(check_class(unit - 1, FloatClass::subnormal) && check_class(unit, FloatClass::normal));
            CHECK_FLOAT(check_class(inf - 1, FloatClass::normal) && check_class(inf, FloatClass::infinity));
            CHECK_FLOAT(check_class(inf + 1, FloatClass::nan) && check_class(inf + unit / 2, FloatClass::nan));
        }
    }
    CHECK_FLOAT(detail::widen_float(1) == 0x36a0000000000000ULL);
    CHECK_FLOAT(detail::widen_float(0x80000000u) == 0x8000000000000000ULL);
    CHECK_FLOAT(detail::widen_float(0xff800001u) == 0xfff0000020000000ULL);
    CHECK_FLOAT(detail::widen_float(0x7f800000u) == 0x7ff0000000000000ULL);
    constexpr auto single = FloatWidth::binary32;
    constexpr auto wide64 = FloatWidth::binary64;
    constexpr auto exact = FloatMode::exact;
    constexpr auto near = FloatMode::nearest_even;
    const auto matches = [](FloatResult r, FloatBits expect, bool loss) {
        const auto* ok = std::get_if<FloatOutcome>(&r);
        return ok && ok->bits == expect && ok->inexact == loss;
    };
    for (auto sign : {0ULL, 1ULL << 63}) {
        const auto mask = std::uint32_t(sign >> 32);
        const auto narrow = [&](std::uint64_t raw, std::uint32_t expect, bool loss) {
            CHECK_FLOAT(matches(convert_float(raw | sign, single, near), expect | mask, loss));
            auto result = convert_float(raw | sign, single, exact);
            if (loss) CHECK_FLOAT(std::get<FloatError>(result) == FloatError::inexact);
            else CHECK_FLOAT(matches(result, expect | mask, false));
            return 0;
        };
        CHECK_FLOAT(!narrow(0x3ff0000000000000ULL, 0x3f800000u, false));
        CHECK_FLOAT(!narrow(0x3ff000000fffffffULL, 0x3f800000u, true));
        CHECK_FLOAT(!narrow(0x3ff0000010000000ULL, 0x3f800000u, true));
        CHECK_FLOAT(!narrow(0x3ff0000010000001ULL, 0x3f800001u, true));
        CHECK_FLOAT(!narrow(0x36a0000000000000ULL, 1, false));
        CHECK_FLOAT(!narrow(0x3690000000000000ULL, 0, true));
        CHECK_FLOAT(!narrow(0x47efffffe0000000ULL, 0x7f7fffffu, false));
        CHECK_FLOAT(!narrow(0x7ff0000000000001ULL, 0x7f800001u, true));
        CHECK_FLOAT(!narrow(0x7ff8000000000000ULL, 0x7fc00000u, false));
        for (auto mode : {exact, near}) {
            CHECK_FLOAT(matches(convert_float(mask, single, mode), mask, false));
            CHECK_FLOAT(matches(convert_float(mask, wide64, mode), sign, false));
            CHECK_FLOAT(matches(convert_float(sign, wide64, mode), sign, false));
            CHECK_FLOAT(std::get<FloatError>(convert_float(0x47efffffe0000001ULL | sign, single, mode))
                        == FloatError::overflow);
        }
    }
    const auto error_is = [](FloatResult r, FloatError e) {
        const auto* error = std::get_if<FloatError>(&r);
        return error && *error == e;
    };
    for (auto mode : {exact, near}) {
        CHECK_FLOAT(matches(calculate_float(FloatOp::add, 0x3f800000u, 0xbff0000000000000ULL, mode), 0ULL, false));
        CHECK_FLOAT(matches(calculate_float(FloatOp::add, 0x80000000u, 0x80000000u, mode), 0x80000000u, false));
        CHECK_FLOAT(error_is(calculate_float(FloatOp::add, 0x7f800000u, 0xff800000u, mode), FloatError::invalid_operation));
        CHECK_FLOAT(error_is(calculate_float(FloatOp::add, 0x7fefffffffffffffULL, 1ULL, mode), FloatError::overflow));
    }
    CHECK_FLOAT(matches(calculate_float(FloatOp::add, 0x3f800000u, 0x33800000u, near), 0x3f800000u, true));
    CHECK_FLOAT(matches(calculate_float(FloatOp::add, 0x3f800000u, 0x3f800000u, exact), 0x40000000u, false));
    const auto raw_bits = [](bool wide, bool sign, std::uint64_t magnitude) {
        return wide ? FloatBits{magnitude | (std::uint64_t(sign) << 63)}
                    : FloatBits{std::uint32_t(magnitude) | (std::uint32_t(sign) << 31)};
    };
    for (auto mode : {exact, near}) {
        for (bool w1 : {false, true}) for (bool w2 : {false, true})
            for (bool s1 : {false, true}) for (bool s2 : {false, true})
                CHECK_FLOAT(matches(calculate_float(FloatOp::subtract, raw_bits(w1, s1, 0), raw_bits(w2, s2, 0), mode),
                                    raw_bits(w1 || w2, s1 && !s2, 0), false));
        CHECK_FLOAT(error_is(calculate_float(FloatOp::subtract, 0x7f800000u, 0x7f800000u, mode), FloatError::invalid_operation));
        CHECK_FLOAT(matches(calculate_float(FloatOp::subtract, 0u, 0x3f800000u, mode), 0xbf800000u, false));
    }
    const auto gradual = [&](auto operation, bool divide) {
        for (bool wide : {false, true}) for (bool sign : {false, true}) {
            const auto factor = divide ? raw_bits(wide, false, wide ? 0x4000000000000000ULL : 0x40000000u)
                                       : raw_bits(wide, false, wide ? 0x3fe0000000000000ULL : 0x3f000000u);
            for (unsigned n : {1u, 2u, 3u}) {
                const auto x = raw_bits(wide, sign, n);
                const auto expected = raw_bits(wide, sign, n - 1);
                const auto rounded = float_test::preserved([&] { return calculate_float(operation, x, factor, near); });
                if (!matches(rounded, expected, n != 2)) return false;
                const auto result = float_test::preserved([&] { return calculate_float(operation, x, factor, exact); });
                if (n == 2 ? !matches(result, expected, false) : !error_is(result, FloatError::inexact))
                    return false;
            }
        }
        return true;
    };
    CHECK_FLOAT(gradual(FloatOp::multiply, false));
    CHECK_FLOAT(error_is(calculate_float(FloatOp::multiply, 0u, 0x7f800000u, near), FloatError::invalid_operation));
    CHECK_FLOAT(matches(calculate_float(FloatOp::multiply, 0x80000000u, 0xbf800000u, near), 0u, false));
    CHECK_FLOAT(gradual(FloatOp::divide, true));
    CHECK_FLOAT(error_is(calculate_float(FloatOp::divide, 0u, 0u, near), FloatError::invalid_operation));
    CHECK_FLOAT(error_is(calculate_float(FloatOp::divide, 1u, 0x80000000u, near), FloatError::division_by_zero));
    CHECK_FLOAT(matches(calculate_float(FloatOp::divide, 0x3f800000u, 0x40400000u, near), 0x3eaaaaabu, true));
    CHECK_FLOAT(matches(calculate_float(FloatOp::divide, 0x3f800000u, 0x4008000000000000ULL, near),
                        0x3fd5555555555555ULL, true));
    CHECK_FLOAT(error_is(calculate_float(FloatOp::divide, 0x3f800000u, 0x40400000u, exact), FloatError::inexact));

    for (bool wide : {false, true}) for (bool sign : {false, true}) {
        const auto bits = [&](std::uint64_t n) { return raw_bits(wide, sign, n); };
        const auto max = wide ? 0x7fefffffffffffffULL : 0x7f7fffffULL;
        const auto one = raw_bits(wide, false, wide ? 0x3ff0000000000000ULL : 0x3f800000u);
        const auto two = raw_bits(wide, false, wide ? 0x4000000000000000ULL : 0x40000000u);
        const auto half = raw_bits(wide, false, wide ? 0x3fe0000000000000ULL : 0x3f000000u);
        for (auto mode : {exact, near}) {
            const auto run = [&](FloatOp op, FloatBits rhs) { return calculate_float(op, bits(max), rhs, mode); };
            CHECK_FLOAT(error_is(run(FloatOp::add, bits(1)), FloatError::overflow));
            CHECK_FLOAT(error_is(run(FloatOp::subtract, raw_bits(wide, !sign, 1)), FloatError::overflow));
            CHECK_FLOAT(error_is(run(FloatOp::multiply, two), FloatError::overflow));
            CHECK_FLOAT(error_is(run(FloatOp::divide, half), FloatError::overflow));
            CHECK_FLOAT(matches(run(FloatOp::add, bits(0)), bits(max), false));
            CHECK_FLOAT(matches(run(FloatOp::multiply, one), bits(max), false));
            CHECK_FLOAT(matches(run(FloatOp::divide, one), bits(max), false));
            const auto difference = run(FloatOp::subtract, bits(1));
            CHECK_FLOAT(mode == exact ? error_is(difference, FloatError::inexact)
                                      : matches(difference, bits(max), true));
            for (auto op : {FloatOp::add, FloatOp::subtract, FloatOp::multiply, FloatOp::divide}) {
                const auto quiet = bits(max + 2 + (wide ? 1ULL << 51 : 1ULL << 22));
                CHECK_FLOAT(matches(calculate_float(op, quiet, quiet, mode), quiet, false));
                CHECK_FLOAT(error_is(calculate_float(op, quiet, bits(max + 2), mode), FloatError::invalid_operation));
                const auto signalling = bits(max + 2);
                const auto other_quiet = wide ? FloatBits{0x7fc00001u} : FloatBits{0x7ff8000000000001ULL};
                CHECK_FLOAT(error_is(calculate_float(op, signalling, quiet, mode), FloatError::invalid_operation));
                CHECK_FLOAT(error_is(calculate_float(op, signalling, other_quiet, mode), FloatError::invalid_operation));
                CHECK_FLOAT(error_is(calculate_float(op, other_quiet, signalling, mode), FloatError::invalid_operation));
                CHECK_FLOAT(matches(calculate_float(op, 0xffc00001u, 0x7ff8000000000001ULL, mode),
                                    0xfff8000020000000ULL, false));
            }
        }
    }
    float_test::each_environment([&] {
        if (!gradual(FloatOp::multiply, false) || !gradual(FloatOp::divide, true)) std::abort();
        for (auto op : {FloatOp::add, FloatOp::subtract, FloatOp::multiply, FloatOp::divide}) {
            const auto ok = float_test::preserved([&] { return calculate_float(op, 1u, 1u, near); });
            const auto bad = float_test::preserved([&] { return calculate_float(op, 0x7f800001u, 1u, near); });
            if (!std::holds_alternative<FloatOutcome>(ok) || !error_is(bad, FloatError::invalid_operation))
                std::abort();
        }
        const auto widened = float_test::preserved([&] { return convert_float(1u, wide64, exact); });
        const auto loss = float_test::preserved([&] { return convert_float(0x3690000000000000ULL, single, exact); });
        if (!matches(widened, 0x36a0000000000000ULL, false) || !error_is(loss, FloatError::inexact))
            std::abort();
    });
    using O = std::partial_ordering;
    const auto fv = [](FloatBits bits) { return std::get<FieldValue>(encode_float(bits)); };
    const auto iv = [](Integer n) { return std::get<FieldValue>(encode_integer(n)); };
    const auto dv = [](const char* text) {
        Decimal value;
        if (Decimal::parse(text, value) != DecimalError::none) std::abort();
        return std::get<FieldValue>(encode_decimal(value, 2));
    };
    const auto cmp = [&](const FieldValue& a, const FieldValue& b, O expected, DecimalLimits limits = {}) {
        return std::get<O>(compare_float_exact(context, a, b, limits)) == expected &&
               std::get<O>(compare_float_exact(context, b, a, limits)) == (0 <=> expected);
    };
    const auto nan32 = fv(0x7fc00001u);
    const auto one32 = fv(0x3f800000u);
    const auto int24 = iv(Integer::from_signed(16777217));
    const auto uint53 = iv(Integer::from_unsigned(9007199254740993ULL));
    const auto bad_decimal = FieldValue{ValueType::decimal, {B{1}}};
    const auto huge = iv([] {
        Integer n;
        if (Integer::from_unsigned(1).shift_left(128, n) != IntegerError::none) std::abort();
        return n;
    }());
    CHECK_FLOAT(cmp(fv(0x4b800000u), int24, O::less));
    CHECK_FLOAT(cmp(fv(0x4340000000000000ULL), uint53, O::less));
    CHECK_FLOAT(cmp(fv(0x3fb999999999999aULL), dv("0.1"), O::greater));
    CHECK_FLOAT(cmp(nan32, huge, O::unordered) && cmp(nan32, nan32, O::unordered));
    CHECK_FLOAT(cmp(fv(0u), fv(0x8000000000000000ULL), O::equivalent));
    CHECK_FLOAT(cmp(fv(0x3f000000u), dv("0.5"), O::equivalent));
    CHECK_FLOAT(cmp(fv(0xff800000u), negative, O::less) && cmp(fv(0x7f800000u), huge, O::greater));
    CHECK_FLOAT(cmp(fv(0xbf800000u), negative, O::equivalent));
    CHECK_FLOAT(cmp(fv(0xc0000000u), fv(0xbf800000u), O::less));
    CHECK_FLOAT(cmp(fv(0xbf800000u), one32, O::less) && cmp(fv(0xc0000000u), one32, O::less));
    const DecimalLimits scale2{{}, 2};
    for (auto text : {"1e2", "1e3", "1e-2", "1e-3", "10e-3"}) {
        CHECK_FLOAT(cmp(dv(text), one32, std::string_view(text).find('-') == std::string_view::npos
                                             ? O::greater : O::less, scale2));
        CHECK_FLOAT(cmp(dv(text), nan32, O::unordered, scale2));
    }
    CHECK_FLOAT(std::get<DocumentError>(compare_float_exact(context, nan32, bad_decimal)).code ==
                DocumentErrorCode::truncated_input);
    CHECK_FLOAT(std::get<DocumentError>(compare_float_exact(context, one32, huge, cancelled_dec_lim)).code ==
                DocumentErrorCode::cancelled);
    const auto rounded_cmp = [&](const FieldValue& a, const FieldValue& b, O expected, bool loss,
                                 DecimalLimits limits = {}) {
        const auto first = std::get<FloatComparison>(compare_float_rounded(context, a, b, limits));
        const auto second = std::get<FloatComparison>(compare_float_rounded(context, b, a, limits));
        return first.order == expected && second.order == (0 <=> expected) &&
               first.inexact == loss && second.inexact == loss;
    };
    CHECK_FLOAT(rounded_cmp(fv(0x4b800000u), int24, O::equivalent, true));
    CHECK_FLOAT(rounded_cmp(fv(0x4340000000000000ULL), uint53, O::equivalent, true));
    CHECK_FLOAT(rounded_cmp(fv(0x3fb999999999999aULL), dv("0.1"), O::equivalent, true));
    CHECK_FLOAT(rounded_cmp(fv(0x3f000000u), dv("0.5"), O::equivalent, false));
    CHECK_FLOAT(rounded_cmp(nan32, int24, O::unordered, true));
    CHECK_FLOAT(rounded_cmp(nan32, iv(Integer::from_unsigned(1)), O::unordered, false));
    CHECK_FLOAT(rounded_cmp(fv(0xbf800000u), negative, O::equivalent, false));
    CHECK_FLOAT(rounded_cmp(fv(0x80000000u), fv(0ULL), O::equivalent, false));
    CHECK_FLOAT(rounded_cmp(fv(0xff800000u), negative, O::less, false));
    CHECK_FLOAT(rounded_cmp(fv(0x7f800000u), negative, O::greater, false));
    const auto fails = [&](const FieldValue& a, const FieldValue& b, DocumentErrorCode code,
                           DecimalLimits limits = {}, bool both = true) {
        for (bool swap : {false, true}) {
            const auto& x = swap ? b : a;
            const auto& y = swap ? a : b;
            if (std::get<DocumentError>(compare_float_rounded(context, x, y, limits)).code != code) return false;
            if (both && std::get<DocumentError>(compare_float_exact(context, x, y, limits)).code != code) return false;
        }
        return true;
    };
    // A decimal scale budget does not constrain trailing zeros in an integer.
    for (auto thousand : {fv(0x447a0000u), fv(0x408f400000000000ULL)}) {
        CHECK_FLOAT(rounded_cmp(thousand, iv(Integer::from_unsigned(1000)), O::equivalent, false, scale2));
        CHECK_FLOAT(rounded_cmp(thousand, iv(Integer::from_signed(1000)), O::equivalent, false, scale2));
        CHECK_FLOAT(fails(thousand, dv("1000"), DocumentErrorCode::resource_limit, scale2, false));
        thousand.bytes.back() |= B{0x80};
        CHECK_FLOAT(rounded_cmp(thousand, iv(Integer::from_signed(-1000)), O::equivalent, false, scale2));
    }
    CHECK_FLOAT(fails(nan32, bad_decimal, DocumentErrorCode::truncated_input));
    CHECK_FLOAT(fails(nan32, huge, DocumentErrorCode::constraint_violation, {}, false));
    CHECK_FLOAT(fails(one32, huge, DocumentErrorCode::cancelled, cancelled_dec_lim));
    CHECK_FLOAT(fails(one32, huge, DocumentErrorCode::resource_limit, DecimalLimits{{128}}));
    CHECK_FLOAT(fails(one32, int24, DocumentErrorCode::resource_limit, DecimalLimits{{65536, 0}}));
    // Both inputs decode successfully. Only the intermediate products exceed the budget.
    const auto small_decimal = dv("1e-12");
    const auto tenth = fv(0x3dcccccdu);
    for (const auto& limits : {DecimalLimits{{16}}, DecimalLimits{{65536, 8}}}) {
        CHECK_FLOAT(std::holds_alternative<Decimal>(decode_decimal(context, small_decimal, limits)));
        CHECK_FLOAT(std::holds_alternative<FloatBits>(decode_float(tenth)));
        CHECK_FLOAT(fails(tenth, small_decimal, DocumentErrorCode::resource_limit, limits));
    }
    CHECK_FLOAT(cmp(tenth, small_decimal, O::greater));
    CHECK_FLOAT(rounded_cmp(tenth, small_decimal, O::greater, true));
    const auto bad_float = FieldValue{ft, {B{1}}};
    for (bool float_first : {false, true}) {
        const auto& first = float_first ? bad_float : bad_decimal;
        const auto& second = float_first ? bad_decimal : bad_float;
        const auto error = float_first ? DocumentErrorCode::invalid_structure : DocumentErrorCode::truncated_input;
        CHECK_FLOAT(std::get<DocumentError>(compare_float_exact(context, first, second)).code == error);
        CHECK_FLOAT(std::get<DocumentError>(compare_float_rounded(context, first, second)).code == error);
    }
    for (const auto& one : {one32, fv(0x3ff0000000000000ULL)}) {
        const auto nan_value = one.bytes.size() == 4 ? nan32 : fv(0x7ff8000000000001ULL);
        CHECK_FLOAT(cmp(nan_value, one, O::unordered, scale2));
        CHECK_FLOAT(rounded_cmp(dv("1e2"), one, O::greater, false, scale2));
        CHECK_FLOAT(rounded_cmp(dv("1e-2"), one, O::less, true, scale2));
        CHECK_FLOAT(rounded_cmp(dv("10e-3"), one, O::less, true, scale2));
        CHECK_FLOAT(rounded_cmp(dv("1e2"), nan_value, O::unordered, false, scale2));
        CHECK_FLOAT(rounded_cmp(dv("1e-2"), nan_value, O::unordered, true, scale2));
        for (auto text : {"1e3", "1e-3", "1e999999999999999999999", "1e-999999999999999999999"}) {
            CHECK_FLOAT(fails(dv(text), one, DocumentErrorCode::resource_limit, scale2, false));
            CHECK_FLOAT(fails(dv(text), nan_value, DocumentErrorCode::resource_limit, scale2, false));
        }
        for (auto text : {"0e2", "0e-2", "0e3", "0e-3"}) {
            CHECK_FLOAT(cmp(dv(text), one, O::less, scale2) && cmp(dv(text), nan_value, O::unordered, scale2));
            CHECK_FLOAT(rounded_cmp(dv(text), one, O::less, false, scale2));
            CHECK_FLOAT(rounded_cmp(dv(text), nan_value, O::unordered, false, scale2));
        }
    }
    // All public operations select binary64 for mixed inputs, independent of order.
    for (auto mode : {exact, near}) {
        for (bool reverse : {false, true}) {
            const FloatBits a = reverse ? FloatBits{0x4000000000000000ULL} : FloatBits{0x3f800000u};
            const FloatBits b = reverse ? FloatBits{0x3f800000u} : FloatBits{0x4000000000000000ULL};
            CHECK_FLOAT(matches(calculate_float(FloatOp::add, a, b, mode), 0x4008000000000000ULL, false));
            CHECK_FLOAT(matches(calculate_float(FloatOp::subtract, a, b, mode),
                                reverse ? 0x3ff0000000000000ULL : 0xbff0000000000000ULL, false));
            CHECK_FLOAT(matches(calculate_float(FloatOp::multiply, a, b, mode), 0x4000000000000000ULL, false));
            CHECK_FLOAT(matches(calculate_float(FloatOp::divide, a, b, mode),
                                reverse ? 0x4000000000000000ULL : 0x3fe0000000000000ULL, false));
        }
        CHECK_FLOAT(matches(calculate_float(FloatOp::divide, 0xbf800000u, 0x7f800000u, mode), 0x80000000u, false));
        CHECK_FLOAT(error_is(calculate_float(FloatOp::divide, 0x7f800000u, 0xff800000u, mode),
                             FloatError::invalid_operation));
    }
    CHECK_FLOAT(fails(negative, int24, DocumentErrorCode::unsupported_feature));
    CHECK_FLOAT(cmp(fv(1ULL), dv("4e-324"), O::greater));
    CHECK_FLOAT(rounded_cmp(fv(1ULL), dv("4e-324"), O::equivalent, true));
    for (auto text : {"1e2", "1e3", "1e-2", "1e-3"}) {
        const auto value = dv(text);
        CHECK_FLOAT(cmp(value, fv(0x3ff0000000000000ULL),
                        text[2] == '-' ? O::less : O::greater, scale2));
    }
    ReadLimits reader_limits;
    reader_limits.context = OperationContext::create();
    const auto cancellable = std::get<DocumentReader>(
        DocumentReader::open_memory(std::as_bytes(std::span{header}), reader_limits));
    reader_limits.context->cancel();
    CHECK_FLOAT(std::get<DocumentError>(compare_float_exact(cancellable, one32, int24)).code ==
                DocumentErrorCode::cancelled);
    CHECK_FLOAT(std::get<DocumentError>(compare_float_rounded(cancellable, int24, one32)).code ==
                DocumentErrorCode::cancelled);
    return EXIT_SUCCESS;
}
