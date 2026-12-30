// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/binary.hpp>

#include <algorithm>
#include <cstdlib>
#include <initializer_list>

namespace {
using namespace ddm;

void check(bool ok) {
    if (!ok) std::abort();
}

void registry() {
    using enum EncodingOperation;
    using enum EncodingContext;
    using enum EncodingDomain;
    using enum EncodingStage;
    using enum EncodingKind;
    const auto rows = encoding_registry();
    check(rows.size() == 8 && rows.data() == encoding_registry().data());
    const auto verify = [&](EncodingKind kind, EncodingParameters plan, std::size_t minimum,
                            EncodingContext context, std::initializer_list<EncodingDomain> domains,
                            std::initializer_list<EncodingStage> stages,
                            std::initializer_list<EncodingOperation> operations) {
        const auto* entry = find_encoding(kind);
        check(entry && entry->kind == kind && entry->version == 1);
        check(std::ranges::count(rows, entry, [](const auto& row) { return &row; }) == 1);
        check(entry->minimum_count == minimum && entry->context == context);
        check(entry->parameter_index == plan.index() && !entry->framing.empty() && !entry->canonical.empty());
        check(std::ranges::equal(entry->domains, domains) && std::ranges::equal(entry->stages, stages));
        check(std::ranges::equal(entry->operations, operations));
        for (auto op : {estimate, encode, decode, validate, get, iterate, static_cast<EncodingOperation>(99)}) {
            check(supports_encoding(kind, op) == (std::ranges::count(operations, op) == 1));
        }
    };
    const auto integers = {unsigned_integer, signed_integer};
    const auto indexed = {estimate, encode, get};
    const auto sequential = {estimate, encode, decode, validate};
    const auto dictionary = {estimate, encode, validate, get};
    verify(packed_uint, PackedUIntShape{}, 0, absent, {unsigned_integer}, {bit_pack}, indexed);
    verify(frame, FrameShape{}, 1, frame_base, integers, {subtract_base, bit_pack}, indexed);
    verify(delta, IntegerDeltaPlan{}, 1, checkpoints_and_signs, integers,
           {difference, split_sign, bit_pack}, indexed);
    verify(second_delta, SecondDeltaPlan{}, 1, checkpoints_and_signs, integers,
           {difference, difference, split_sign, bit_pack}, indexed);
    verify(varint, VarintPlan{}, 0, absent, {unsigned_integer}, {base128}, sequential);
    verify(zigzag_varint, VarintPlan{}, 0, absent, {signed_integer}, {zigzag, base128}, sequential);
    verify(prefix, PrefixPlan{}, 0, prefix_records, {byte_strings}, {anchor_prefix}, dictionary);
    verify(front, PrefixPlan{}, 0, prefix_records, {byte_strings}, {previous_prefix}, dictionary);
    const auto unknown = static_cast<EncodingKind>(99);
    check(!find_encoding(unknown) && !supports_encoding(unknown, estimate));
}

void domains() {
    using enum EncodingDomain;
    using enum EncodingOperation;
    using enum BinaryError;
    using enum FrameOrder;
    const auto verify = [](EncodingParameters plan, EncodingDomain domain) {
        auto d = std::get<EncodingDescriptor>(describe_encoding(plan));
        const auto& l = d.layout;
        EncodingLimits limits{l.count, l.logical_bytes, l.stored_bytes, l.scratch_bytes};
        for (auto candidate : {unsigned_integer, signed_integer, byte_strings, static_cast<EncodingDomain>(99)}) {
            check(check_encoding_for(d, candidate, estimate, limits) == (domain == candidate ? none : invalid_width));
        }
        check(check_encoding_for(d, domain, iterate, limits) == invalid_width);
        if (limits.count) {
            --limits.count;
            check(check_encoding_for(d, domain, encode, limits) == work_limit);
            ++limits.count;
        }
        if (limits.scratch_bytes) {
            check(check_encoding_for(d, domain, get, limits) == none);
            --limits.scratch_bytes;
            check(check_encoding_for(d, domain, get, limits) == work_limit);
        }
        ++d.layout.version;
        check(check_encoding_for(d, domain, estimate, limits) == invalid_width);
        --d.layout.version;
        d.layout.kind = static_cast<EncodingKind>(99);
        check(check_encoding_for(d, domain, estimate, limits) == invalid_width);
    };
    verify(PackedUIntShape{0, 3}, unsigned_integer);
    verify(PackedUIntShape{4, 3}, unsigned_integer);
    for (auto order : {unsigned_magnitude, twos_complement}) {
        const auto domain = order == unsigned_magnitude ? unsigned_integer : signed_integer;
        verify(FrameShape{{1, 1, 1}, 1, order}, domain);
        const IntegerDeltaPlan singleton{1, 1, order, 1, 1, 1, 0, 0};
        verify(singleton, domain);
        verify(SecondDeltaPlan{singleton}, domain);
        verify(VarintPlan{0, 1, order, 0}, domain);
        verify(VarintPlan{1, 1, order, 1}, domain);
    }
    for (auto mode : {PrefixMode::anchor, PrefixMode::previous}) {
        verify(PrefixPlan{0, mode, 1, 0, 0, 0}, byte_strings);
        verify(PrefixPlan{1, mode, 1, 2, 2, 2}, byte_strings);
    }
    for (const EncodingParameters& plan : {EncodingParameters{FrameShape{{0, 1, 0}, 1, unsigned_magnitude}},
                                            EncodingParameters{IntegerDeltaPlan{0, 1, unsigned_magnitude, 1, 1, 0, 0, 0}},
                                            EncodingParameters{SecondDeltaPlan{{0, 1, unsigned_magnitude, 1, 1, 0, 0, 0}}}}) {
        check(check_encoding_for({plan, {}}, unsigned_integer, estimate, {}) == invalid_width);
    }
    check(check_encoding_for({PackedUIntShape{std::numeric_limits<std::size_t>::max(), 2}, {}},
                             unsigned_integer, estimate, {}) == integer_overflow);
}
}  // namespace

int main() {
    registry();
    domains();
}
