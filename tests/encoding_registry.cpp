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
}  // namespace

int main() {
    registry();
}
