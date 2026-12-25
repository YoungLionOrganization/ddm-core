// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/integer.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <iterator>
#include <limits>
#include <new>
#include <utility>

namespace ddm {

namespace {

using Limb = std::uint32_t;
using Wide = std::uint64_t;
constexpr std::size_t limb_bits = 32;
using enum IntegerError;

struct Work {
    std::size_t left;
    std::shared_ptr<OperationContext> context{};
    IntegerError status = none;
    std::uint64_t transient_bytes = 0;

    Work(std::size_t budget, std::shared_ptr<OperationContext> ctx = {}) noexcept
        : left(budget), context(std::move(ctx)) {}

    Work(const Work&) = delete;
    Work& operator=(const Work&) = delete;

    ~Work() {
        if (context && transient_bytes != 0) {
            context->release_allocation(transient_bytes);
        }
    }

    bool checkpoint() noexcept {
        if (context && context->checkpoint() != OperationStatus::ok) {
            status = cancelled;
            return false;
        }
        return true;
    }

    bool allocate(std::size_t bytes) noexcept {
        if (!checkpoint()) {
            return false;
        }
        if (context && bytes != 0) {
            const auto charge = context->charge_allocation(bytes);
            if (charge != OperationStatus::ok) {
                status = charge == OperationStatus::cancelled ? cancelled : resource_limit;
                return false;
            }
            transient_bytes += bytes;
        }
        return true;
    }

    bool take(std::size_t units, std::size_t times = 1) noexcept {
        if (!checkpoint()) {
            return false;
        }
        if (times != 0 && units > left / times) {
            status = resource_limit;
            return false;
        }
        const auto total = units * times;
        if (context) {
            const auto charge = context->charge_work(total);
            if (charge != OperationStatus::ok) {
                status = charge == OperationStatus::cancelled ? cancelled : resource_limit;
                return false;
            }
        }
        left -= total;
        return true;
    }
};

std::size_t limb_count(std::size_t bits) {
    return bits / limb_bits + (bits % limb_bits != 0);
}

bool valid_limits(const IntegerLimits& limits) {
    return limits.max_bits <= std::numeric_limits<std::size_t>::max() / 8;
}

int digit_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

unsigned radix(IntegerBase base) {
    switch (base) {
        case IntegerBase::binary: return 2;
        case IntegerBase::decimal: return 10;
        case IntegerBase::hexadecimal: return 16;
    }
    return 0;
}

template <typename Word>
Word bitwise_word(Word lhs, Word rhs, IntegerOperation operation) {
    switch (operation) {
        case IntegerOperation::bitwise_and: return lhs & rhs;
        case IntegerOperation::bitwise_or: return lhs | rhs;
        case IntegerOperation::bitwise_xor: return lhs ^ rhs;
        default: return 0;
    }
}

}  // namespace

struct IntegerMath {
    static std::span<const Limb> limbs(const Integer& value) {
        if (!value.large_.empty()) {
            return value.large_;
        }
        return std::span<const Limb>(value.small_).first(
            value.small_[1] != 0 ? 2 : value.small_[0] != 0 ? 1 : 0);
    }

    static Wide native(const Integer& value) {
        return (Wide{value.small_[1]} << limb_bits) | value.small_[0];
    }

    static Integer from_native(Wide magnitude, bool negative, IntegerKind kind) {
        Integer value(kind);
        value.small_ = {static_cast<Limb>(magnitude), static_cast<Limb>(magnitude >> limb_bits)};
        value.negative_ = negative && magnitude != 0;
        return value;
    }

    static std::span<Limb> buffer(Integer& value, std::size_t count) {
        if (count > value.small_.size()) {
            value.large_.resize(count);
            return value.large_;
        }
        return std::span<Limb>(value.small_).first(count);
    }

    static void normalize(Integer& value) {
        while (!value.large_.empty() && value.large_.back() == 0) {
            value.large_.pop_back();
        }
        if (value.large_.size() <= value.small_.size()) {
            std::copy(value.large_.begin(), value.large_.end(), value.small_.begin());
            if (value.large_.capacity() != 0) {
                std::vector<Limb>().swap(value.large_);
            }
        }
        value.negative_ = value.negative_ && !limbs(value).empty();
    }

    static bool fits(const Integer& value, const IntegerLimits& limits) {
        return valid_limits(limits) && value.bit_width() <= limits.max_bits;
    }

    static IntegerError finish(Integer value, Integer& result, const IntegerLimits& limits) {
        if (!fits(value, limits)) {
            return resource_limit;
        }
        result = std::move(value);
        return none;
    }

    static std::strong_ordering compare(std::span<const Limb> lhs, std::span<const Limb> rhs) {
        if (lhs.size() != rhs.size()) {
            return lhs.size() <=> rhs.size();
        }
        return std::lexicographical_compare_three_way(
            lhs.rbegin(), lhs.rend(), rhs.rbegin(), rhs.rend());
    }

    static Limb word(std::span<const Limb> value, std::size_t index) {
        return index < value.size() ? value[index] : 0;
    }

    static bool bit(std::span<const Limb> value, std::size_t index) {
        return ((word(value, index / limb_bits) >> (index % limb_bits)) & 1) != 0;
    }

    static IntegerError add(
        const Integer& lhs, const Integer& rhs, bool negative_rhs, Integer& result,
        const IntegerLimits& limits, Work& work) {
        auto left = limbs(lhs);
        auto right = limbs(rhs);
        bool negative = lhs.negative_;
        const bool subtract = negative != negative_rhs;
        if (!work.take(std::max(left.size(), right.size())) ||
            (subtract && left.size() == right.size() && !work.take(left.size()))) {
            return work.status;
        }
        if (subtract && compare(left, right) < 0) {
            std::swap(left, right);
            negative = negative_rhs;
        }
        Integer out(lhs.kind_);
        if (!subtract) {
            if (lhs.large_.empty() && rhs.large_.empty() &&
                native(lhs) <= std::numeric_limits<Wide>::max() - native(rhs)) {
                return finish(from_native(native(lhs) + native(rhs), negative, lhs.kind_), result, limits);
            }
            const auto out_limbs = std::max(left.size(), right.size()) + 1;
            if (out_limbs > out.small_.size() && !work.allocate(out_limbs * sizeof(Limb))) {
                return work.status;
            }
            auto output = buffer(out, out_limbs);
            Wide carry = 0;
            for (std::size_t i = 0; i < output.size(); ++i) {
                carry += Wide{word(left, i)} + word(right, i);
                output[i] = static_cast<Limb>(carry);
                carry >>= limb_bits;
            }
        } else {
            if (left.size() > out.small_.size() && !work.allocate(left.size() * sizeof(Limb))) {
                return work.status;
            }
            auto output = buffer(out, left.size());
            subtract_words(left, right, output);
        }
        out.negative_ = negative;
        normalize(out);
        if (out.kind_ == IntegerKind::unsigned_integer && out.negative_) {
            return negative_unsigned;
        }
        return finish(std::move(out), result, limits);
    }

    static void subtract_words(
        std::span<const Limb> lhs, std::span<const Limb> rhs, std::span<Limb> output) {
        Wide borrow = 0;
        for (std::size_t i = 0; i < lhs.size(); ++i) {
            const Wide subtrahend = Wide{word(rhs, i)} + borrow;
            const Wide value = lhs[i];
            output[i] = static_cast<Limb>(value - subtrahend);
            borrow = value < subtrahend;
        }
    }

    static IntegerError multiply(
        const Integer& lhs, const Integer& rhs, Integer& result, const IntegerLimits& limits, Work& work) {
        const auto left = limbs(lhs);
        const auto right = limbs(rhs);
        const bool negative = lhs.negative_ != rhs.negative_;
        if (left.empty() || right.empty()) {
            result = Integer(lhs.kind_);
            return none;
        }
        if (lhs.bit_width() + rhs.bit_width() - 1 > limits.max_bits) {
            return resource_limit;
        }
        if (!work.take(left.size(), right.size())) {
            return work.status;
        }
        if (lhs.large_.empty() && rhs.large_.empty() &&
            native(lhs) <= std::numeric_limits<Wide>::max() / native(rhs)) {
            return finish(from_native(native(lhs) * native(rhs), negative, lhs.kind_), result, limits);
        }

        Integer out(lhs.kind_);
        const auto out_limbs = left.size() + right.size();
        if (out_limbs > out.small_.size() && !work.allocate(out_limbs * sizeof(Limb))) {
            return work.status;
        }
        auto output = buffer(out, out_limbs);
        for (std::size_t i = 0; i < left.size(); ++i) {
            Wide carry = 0;
            for (std::size_t j = 0; j < right.size(); ++j) {
                carry += Wide{left[i]} * right[j] + output[i + j];
                output[i + j] = static_cast<Limb>(carry);
                carry >>= limb_bits;
            }
            output[i + right.size()] = static_cast<Limb>(carry);
        }
        out.negative_ = negative;
        normalize(out);
        return finish(std::move(out), result, limits);
    }

    static IntegerError divide(
        const Integer& lhs, const Integer& rhs, bool remainder, Integer& result, Work& work) {
        const auto left = limbs(lhs);
        const auto right = limbs(rhs);
        if (right.empty()) {
            return division_by_zero;
        }
        const bool negative = remainder ? lhs.negative_ : lhs.negative_ != rhs.negative_;
        if (lhs.large_.empty() && rhs.large_.empty()) {
            if (!work.take(1)) {
                return work.status;
            }
            const Wide magnitude = remainder ? native(lhs) % native(rhs) : native(lhs) / native(rhs);
            result = from_native(magnitude, negative, lhs.kind_);
            return none;
        }
        if (!work.take(std::max(left.size(), right.size()))) {
            return work.status;
        }
        if (compare(left, right) < 0) {
            result = remainder ? lhs : Integer(lhs.kind_);
            return none;
        }
        const std::size_t bits = lhs.bit_width();
        if (!work.take(bits, (right.size() + 1) * 3)) {
            return work.status;
        }

        Integer quotient(lhs.kind_);
        Integer residual(lhs.kind_);
        const auto q_limbs = remainder ? 0 : left.size();
        const auto r_limbs = right.size() + 1;
        const auto alloc_limbs = (q_limbs > quotient.small_.size() ? q_limbs : 0) +
                                 (r_limbs > residual.small_.size() ? r_limbs : 0);
        if (alloc_limbs != 0 && !work.allocate(alloc_limbs * sizeof(Limb))) {
            return work.status;
        }
        const auto q = buffer(quotient, q_limbs);
        const auto r = buffer(residual, r_limbs);
        for (std::size_t i = bits; i-- > 0;) {
            if ((i & 63u) == 0 && !work.checkpoint()) {
                return work.status;
            }
            Limb carry = bit(left, i);
            for (Limb& limb : r) {
                const Limb high = limb >> (limb_bits - 1);
                limb = (limb << 1) | carry;
                carry = high;
            }
            std::span<const Limb> used = r;
            while (!used.empty() && used.back() == 0) {
                used = used.first(used.size() - 1);
            }
            if (compare(used, right) >= 0) {
                subtract_words(used, right, r);
                if (!remainder) {
                    q[i / limb_bits] |= Limb{1} << (i % limb_bits);
                }
            }
        }
        Integer& out = remainder ? residual : quotient;
        out.negative_ = negative;
        normalize(out);
        result = std::move(out);
        return none;
    }

    static Limb complement(Limb limb, Wide& carry) {
        carry += static_cast<Limb>(~limb);
        const auto result = static_cast<Limb>(carry);
        carry >>= limb_bits;
        return result;
    }

    static IntegerError bitwise(
        const Integer& lhs, const Integer& rhs, IntegerOperation operation, Integer& result,
        const IntegerLimits& limits, Work& work) {
        const auto left = limbs(lhs);
        const auto right = limbs(rhs);
        if (lhs.large_.empty() && rhs.large_.empty()) {
            const Wide a = lhs.negative_ ? Wide{0} - native(lhs) : native(lhs);
            const Wide b = rhs.negative_ ? Wide{0} - native(rhs) : native(rhs);
            const bool negative = bitwise_word(static_cast<Wide>(lhs.negative_),
                                               static_cast<Wide>(rhs.negative_), operation) != 0;
            const Wide bits = bitwise_word(a, b, operation);
            if (!negative || bits != 0) {
                if (!work.take(std::max(left.size(), right.size()))) {
                    return work.status;
                }
                return finish(from_native(negative ? Wide{0} - bits : bits, negative, lhs.kind_),
                              result, limits);
            }
        }
        const std::size_t count = std::max(left.size(), right.size()) + 1;
        if (!work.take(count)) {
            return work.status;
        }
        Integer out(lhs.kind_);
        if (count > out.small_.size() && !work.allocate(count * sizeof(Limb))) {
            return work.status;
        }
        const auto output = buffer(out, count);
        Wide left_carry = 1;
        Wide right_carry = 1;
        for (std::size_t i = 0; i < count; ++i) {
            const Limb a = lhs.negative_ ? complement(word(left, i), left_carry) : word(left, i);
            const Limb b = rhs.negative_ ? complement(word(right, i), right_carry) : word(right, i);
            output[i] = bitwise_word(a, b, operation);
        }
        out.negative_ = output.back() != 0;
        if (out.negative_) {
            Wide carry = 1;
            for (Limb& limb : output) {
                limb = complement(limb, carry);
            }
        }
        normalize(out);
        return finish(std::move(out), result, limits);
    }

    static void add_one(std::span<Limb> words) {
        for (Limb& word : words) {
            if (++word != 0) {
                break;
            }
        }
    }

    static bool power_of_two(const Integer& value) {
        const auto words = limbs(value);
        return !words.empty() && std::has_single_bit(words.back()) &&
            std::all_of(words.begin(), words.end() - 1, [](Limb limb) { return limb == 0; });
    }
};

Integer::Integer(Integer&& other) noexcept
    : kind_(other.kind_), negative_(std::exchange(other.negative_, false)),
      small_(std::exchange(other.small_, {})), large_(std::move(other.large_)) {
    other.large_.clear();
}

Integer& Integer::operator=(Integer&& other) noexcept {
    if (this != &other) {
        kind_ = other.kind_;
        negative_ = std::exchange(other.negative_, false);
        small_ = std::exchange(other.small_, {});
        large_ = std::move(other.large_);
        other.large_.clear();
    }
    return *this;
}

Integer Integer::from_signed(std::int64_t value) noexcept {
    const auto bits = static_cast<Wide>(value);
    return IntegerMath::from_native(
        value < 0 ? Wide{0} - bits : bits, value < 0, IntegerKind::signed_integer);
}

Integer Integer::from_unsigned(std::uint64_t value) noexcept {
    return IntegerMath::from_native(value, false, IntegerKind::unsigned_integer);
}

IntegerError Integer::to_signed(std::int64_t& result) const noexcept {
    constexpr auto maximum = static_cast<Wide>(std::numeric_limits<std::int64_t>::max());
    if (!large_.empty()) {
        return native_overflow;
    }
    const Wide magnitude = IntegerMath::native(*this);
    if (magnitude > maximum + negative_) {
        return native_overflow;
    }
    if (negative_ && magnitude == maximum + 1) {
        result = std::numeric_limits<std::int64_t>::min();
    } else {
        const auto value = static_cast<std::int64_t>(magnitude);
        result = negative_ ? -value : value;
    }
    return none;
}

IntegerError Integer::to_unsigned(std::uint64_t& result) const noexcept {
    if (negative_) {
        return negative_unsigned;
    }
    if (!large_.empty()) {
        return native_overflow;
    }
    result = IntegerMath::native(*this);
    return none;
}

IntegerError Integer::convert(IntegerKind kind, Integer& result) const {
    if (kind == IntegerKind::unsigned_integer && negative_) {
        return negative_unsigned;
    }
    Integer value(*this);
    value.kind_ = kind;
    result = std::move(value);
    return none;
}

std::size_t Integer::bit_width() const noexcept {
    const auto words = IntegerMath::limbs(*this);
    return words.empty() ? 0 : (words.size() - 1) * limb_bits +
        static_cast<std::size_t>(std::bit_width(words.back()));
}

std::strong_ordering Integer::operator<=>(const Integer& other) const noexcept {
    if (negative_ != other.negative_) {
        return other.negative_ <=> negative_;
    }
    if (negative_) {
        return IntegerMath::compare(IntegerMath::limbs(other), IntegerMath::limbs(*this));
    }
    return IntegerMath::compare(IntegerMath::limbs(*this), IntegerMath::limbs(other));
}

bool Integer::operator==(const Integer& other) const noexcept {
    return (*this <=> other) == 0;
}

IntegerError Integer::apply(
    IntegerOperation operation, const Integer& other, Integer& result, IntegerLimits limits) const {
    if (limits.context && limits.context->checkpoint() != OperationStatus::ok) {
        return cancelled;
    }
    try {
        if (kind_ != other.kind_) {
            return type_mismatch;
        }
        if (!IntegerMath::fits(*this, limits) || !IntegerMath::fits(other, limits)) {
            return resource_limit;
        }
        Work work{limits.max_work, limits.context};
        switch (operation) {
            case IntegerOperation::add:
                return IntegerMath::add(*this, other, other.negative_, result, limits, work);
            case IntegerOperation::subtract:
                return IntegerMath::add(
                    *this, other, other.bit_width() != 0 && !other.negative_, result, limits, work);
            case IntegerOperation::multiply:
                return IntegerMath::multiply(*this, other, result, limits, work);
            case IntegerOperation::divide:
            case IntegerOperation::modulo:
                return IntegerMath::divide(*this, other, operation == IntegerOperation::modulo, result, work);
            case IntegerOperation::bitwise_and:
            case IntegerOperation::bitwise_or:
            case IntegerOperation::bitwise_xor:
                return IntegerMath::bitwise(*this, other, operation, result, limits, work);
        }
        return invalid_input;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

IntegerError Integer::power(const Integer& exponent, Integer& result, IntegerLimits limits) const {
    if (limits.context && limits.context->checkpoint() != OperationStatus::ok) {
        return cancelled;
    }
    try {
        if (exponent.negative_) {
            return negative_exponent;
        }
        if (!IntegerMath::fits(*this, limits) || !IntegerMath::fits(exponent, limits)) {
            return resource_limit;
        }
        const auto bits = exponent.bit_width();
        const auto exponent_words = IntegerMath::limbs(exponent);
        const auto base_bits = bit_width();
        if (bits == 0 || base_bits <= 1) {
            const auto magnitude = static_cast<Wide>(bits == 0 || base_bits != 0);
            const bool negative = negative_ && IntegerMath::bit(exponent_words, 0);
            return IntegerMath::finish(IntegerMath::from_native(magnitude, negative, kind_), result, limits);
        }
        if (exponent_words.size() > 2 ||
            IntegerMath::native(exponent) > (limits.max_bits - 1) / (base_bits - 1)) {
            return resource_limit;
        }
        Work work{limits.max_work, limits.context};
        if (!work.take(bits)) {
            return work.status;
        }
        Integer out = IntegerMath::from_native(1, false, kind_);
        Integer factor(*this);
        for (std::size_t i = 0; i < bits; ++i) {
            if (!work.checkpoint()) {
                return work.status;
            }
            if (IntegerMath::bit(exponent_words, i)) {
                const auto error = IntegerMath::multiply(out, factor, out, limits, work);
                if (error != none) {
                    return error;
                }
            }
            if (i + 1 < bits) {
                const auto error = IntegerMath::multiply(factor, factor, factor, limits, work);
                if (error != none) {
                    return error;
                }
            }
        }
        result = std::move(out);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

IntegerError Integer::negate(Integer& result, IntegerLimits limits) const {
    if (limits.context && limits.context->checkpoint() != OperationStatus::ok) {
        return cancelled;
    }
    try {
        Work work{limits.max_work, limits.context};
        if (!IntegerMath::fits(*this, limits)) {
            return resource_limit;
        }
        if (!work.take(IntegerMath::limbs(*this).size())) {
            return work.status;
        }
        if (kind_ == IntegerKind::unsigned_integer && bit_width() != 0) {
            return negative_unsigned;
        }
        Integer out(*this);
        out.negative_ = bit_width() != 0 && !negative_;
        result = std::move(out);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

IntegerError Integer::abs(Integer& result, IntegerLimits limits) const {
    if (limits.context && limits.context->checkpoint() != OperationStatus::ok) {
        return cancelled;
    }
    try {
        Work work{limits.max_work, limits.context};
        if (!IntegerMath::fits(*this, limits)) {
            return resource_limit;
        }
        if (!work.take(IntegerMath::limbs(*this).size())) {
            return work.status;
        }
        Integer out(*this);
        out.negative_ = false;
        result = std::move(out);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

IntegerError Integer::shift_left(std::int64_t count, Integer& result, IntegerLimits limits) const {
    if (limits.context && limits.context->checkpoint() != OperationStatus::ok) {
        return cancelled;
    }
    try {
        if (count < 0) {
            return negative_shift;
        }
        if (!IntegerMath::fits(*this, limits)) {
            return resource_limit;
        }
        const auto bits = bit_width();
        if (bits == 0) {
            result = Integer(kind_);
            return none;
        }
        if (static_cast<Wide>(count) > limits.max_bits - bits) {
            return resource_limit;
        }
        const auto amount = static_cast<std::size_t>(count);
        const auto words = IntegerMath::limbs(*this);
        const auto size = limb_count(bits + amount);
        Work work{limits.max_work, limits.context};
        if (!work.take(size)) {
            return work.status;
        }
        Integer out(kind_);
        if (size > out.small_.size() && !work.allocate(size * sizeof(Limb))) {
            return work.status;
        }
        auto output = IntegerMath::buffer(out, size);
        const auto offset = amount / limb_bits;
        const auto shift = amount % limb_bits;
        Wide carry = 0;
        for (std::size_t i = 0; i < words.size(); ++i) {
            carry |= Wide{words[i]} << shift;
            output[i + offset] = static_cast<Limb>(carry);
            carry >>= limb_bits;
        }
        if (size > words.size() + offset) {
            output.back() = static_cast<Limb>(carry);
        }
        out.negative_ = negative_;
        result = std::move(out);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

IntegerError Integer::shift_right(std::int64_t count, Integer& result, IntegerLimits limits) const {
    if (limits.context && limits.context->checkpoint() != OperationStatus::ok) {
        return cancelled;
    }
    try {
        if (count < 0) {
            return negative_shift;
        }
        if (!IntegerMath::fits(*this, limits)) {
            return resource_limit;
        }
        if (static_cast<Wide>(count) >= bit_width()) {
            result = IntegerMath::from_native(negative_ ? 1 : 0, negative_, kind_);
            return none;
        }
        const auto amount = static_cast<std::size_t>(count);
        const auto words = IntegerMath::limbs(*this);
        Work work{limits.max_work, limits.context};
        if (!work.take(words.size())) {
            return work.status;
        }
        const auto offset = amount / limb_bits;
        const auto shift = amount % limb_bits;
        const auto size = limb_count(bit_width() - amount);
        Integer out(kind_);
        // A negative result rounded toward minus infinity can gain one bit.
        const auto out_limbs = negative_ ? limb_count(bit_width() - amount + 1) : size;
        if (out_limbs > out.small_.size() && !work.allocate(out_limbs * sizeof(Limb))) {
            return work.status;
        }
        auto output = IntegerMath::buffer(out, out_limbs);
        for (std::size_t i = 0; i < size; ++i) {
            const Wide adjacent = (Wide{IntegerMath::word(words, i + offset + 1)} << limb_bits) |
                words[i + offset];
            output[i] = static_cast<Limb>(adjacent >> shift);
        }
        const Limb discarded_mask = static_cast<Limb>((Wide{1} << shift) - 1);
        if (negative_ && ((words[offset] & discarded_mask) != 0 ||
                          std::any_of(words.first(offset).begin(), words.first(offset).end(),
                                      [](Limb word) { return word != 0; }))) {
            IntegerMath::add_one(output);
        }
        out.negative_ = negative_;
        IntegerMath::normalize(out);
        result = std::move(out);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

IntegerError Integer::bitwise_not(
    Integer& result, std::size_t unsigned_width, IntegerLimits limits) const {
    if (limits.context && limits.context->checkpoint() != OperationStatus::ok) {
        return cancelled;
    }
    try {
        if (!IntegerMath::fits(*this, limits)) {
            return resource_limit;
        }
        Work work{limits.max_work, limits.context};
        if (kind_ == IntegerKind::signed_integer) {
            if (unsigned_width != 0) {
                return invalid_input;
            }
            const auto minus_one = from_signed(-1);
            return IntegerMath::bitwise(*this, minus_one, IntegerOperation::bitwise_xor, result, limits, work);
        }
        if (unsigned_width == 0 || unsigned_width < bit_width()) {
            return invalid_input;
        }
        if (unsigned_width > limits.max_bits) {
            return resource_limit;
        }
        if (!work.take(limb_count(unsigned_width))) {
            return work.status;
        }
        Integer out(kind_);
        const auto words = IntegerMath::limbs(*this);
        const auto out_limbs = limb_count(unsigned_width);
        if (out_limbs > out.small_.size() && !work.allocate(out_limbs * sizeof(Limb))) {
            return work.status;
        }
        const auto output = IntegerMath::buffer(out, out_limbs);
        for (std::size_t i = 0; i < output.size(); ++i) {
            output[i] = ~IntegerMath::word(words, i);
        }
        if (unsigned_width % limb_bits != 0) {
            output.back() &= static_cast<Limb>((Wide{1} << (unsigned_width % limb_bits)) - 1);
        }
        IntegerMath::normalize(out);
        result = std::move(out);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

IntegerError Integer::parse(
    std::string_view text, IntegerBase base, IntegerKind kind, Integer& result, IntegerLimits limits) {
    if (limits.context && limits.context->checkpoint() != OperationStatus::ok) {
        return cancelled;
    }
    try {
        const unsigned value_base = radix(base);
        if (value_base == 0 || text.empty()) {
            return invalid_input;
        }
        if (!valid_limits(limits)) {
            return resource_limit;
        }
        Work work{limits.max_work, limits.context};
        if (!work.take(text.size())) {
            return work.status;
        }
        const bool negative = text.front() == '-';
        if (negative || text.front() == '+') {
            text.remove_prefix(1);
        }
        if ((base == IntegerBase::binary && (text.starts_with("0b") || text.starts_with("0B"))) ||
            (base == IntegerBase::hexadecimal && (text.starts_with("0x") || text.starts_with("0X")))) {
            text.remove_prefix(2);
        }
        if (text.empty()) {
            return invalid_input;
        }
        const auto first = text.find_first_not_of('0');
        if (first == std::string_view::npos) {
            result = Integer(kind);
            return none;
        }
        text.remove_prefix(first);
        Integer out(kind);
        if (base == IntegerBase::decimal) {
            constexpr std::array<Limb, 10> powers{
                1, 10, 100, 1'000, 10'000, 100'000, 1'000'000, 10'000'000, 100'000'000, 1'000'000'000,
            };
            while (!text.empty()) {
                const auto count = std::min<std::size_t>(text.size(), 9);
                Limb chunk = 0;
                for (const char ch : text.substr(0, count)) {
                    const int digit = digit_value(ch);
                    if (digit < 0 || static_cast<unsigned>(digit) >= value_base) {
                        return invalid_input;
                    }
                    chunk = chunk * 10 + static_cast<Limb>(digit);
                }
                text.remove_prefix(count);
                const Wide multiplier = powers[count];
                if (out.large_.empty()) {
                    const Wide current = IntegerMath::native(out);
                    if (current <= (std::numeric_limits<Wide>::max() - chunk) / multiplier) {
                        out = IntegerMath::from_native(current * multiplier + chunk, false, kind);
                    } else {
                        if (!work.allocate(out.small_.size() * sizeof(Limb))) {
                            return work.status;
                        }
                        out.large_.assign(out.small_.begin(), out.small_.end());
                        out.small_ = {};
                    }
                }
                if (!out.large_.empty()) {
                    if (!work.take(out.large_.size())) {
                        return work.status;
                    }
                    Wide carry = chunk;
                    for (Limb& limb : out.large_) {
                        carry += Wide{limb} * multiplier;
                        limb = static_cast<Limb>(carry);
                        carry >>= limb_bits;
                    }
                    if (carry != 0) {
                        out.large_.push_back(static_cast<Limb>(carry));
                    }
                }
                if (out.bit_width() > limits.max_bits) {
                    return resource_limit;
                }
            }
        } else {
            const int first_digit = digit_value(text.front());
            if (first_digit < 0 || static_cast<unsigned>(first_digit) >= value_base) {
                return invalid_input;
            }
            const auto head_bits = static_cast<std::size_t>(std::bit_width(static_cast<unsigned>(first_digit)));
            const std::size_t digit_bits = base == IntegerBase::binary ? 1 : 4;
            if (head_bits > limits.max_bits || text.size() - 1 > (limits.max_bits - head_bits) / digit_bits) {
                return resource_limit;
            }
            const auto out_limbs = limb_count((text.size() - 1) * digit_bits + head_bits);
            if (out_limbs > out.small_.size() && !work.allocate(out_limbs * sizeof(Limb))) {
                return work.status;
            }
            const auto words = IntegerMath::buffer(out, out_limbs);
            std::size_t offset = 0;
            for (auto it = text.rbegin(); it != text.rend(); ++it) {
                const int digit = digit_value(*it);
                if (digit < 0 || static_cast<unsigned>(digit) >= value_base) {
                    return invalid_input;
                }
                words[offset / limb_bits] |= static_cast<Limb>(digit) << (offset % limb_bits);
                offset += digit_bits;
            }
        }
        if (negative && kind == IntegerKind::unsigned_integer) {
            return negative_unsigned;
        }
        out.negative_ = negative;
        result = std::move(out);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

IntegerError Integer::to_string(IntegerBase base, std::string& result, IntegerLimits limits) const {
    if (limits.context && limits.context->checkpoint() != OperationStatus::ok) {
        return cancelled;
    }
    try {
        if (radix(base) == 0) {
            return invalid_input;
        }
        if (!IntegerMath::fits(*this, limits)) {
            return resource_limit;
        }
        const auto bits = bit_width();
        const auto words = IntegerMath::limbs(*this);
        Work work{limits.max_work, limits.context};
        if (bits == 0) {
            if (!work.take(1)) {
                return work.status;
            }
            result = "0";
            return none;
        }
        std::string out;
        if (negative_) {
            if (!work.take(1)) {
                return work.status;
            }
            out.push_back('-');
        }
        if (base == IntegerBase::decimal) {
            constexpr Limb decimal_base = 1'000'000'000;
            if (large_.empty()) {
                std::array<char, 20> buffer{};
                const auto converted = std::to_chars(
                    buffer.data(), buffer.data() + buffer.size(), IntegerMath::native(*this));
                const auto count = static_cast<std::size_t>(converted.ptr - buffer.data());
                if (!work.take(count)) {
                    return work.status;
                }
                out.append(buffer.data(), count);
            } else {
                if (!work.take(words.size())) {
                    return work.status;
                }
                if (!work.allocate(words.size() * sizeof(Limb))) {
                    return work.status;
                }
                std::vector<Limb> remaining(words.begin(), words.end());
                const auto digits_start = out.size();
                while (!remaining.empty()) {
                    if (!work.take(remaining.size())) {
                        return work.status;
                    }
                    Wide carry = 0;
                    for (auto it = remaining.rbegin(); it != remaining.rend(); ++it) {
                        const Wide value = (carry << limb_bits) | *it;
                        *it = static_cast<Limb>(value / decimal_base);
                        carry = value % decimal_base;
                    }
                    while (!remaining.empty() && remaining.back() == 0) {
                        remaining.pop_back();
                    }
                    std::array<char, 9> buffer{};
                    const auto converted = std::to_chars(buffer.data(), buffer.data() + buffer.size(), carry);
                    const auto count = static_cast<std::size_t>(converted.ptr - buffer.data());
                    if (!work.take(remaining.empty() ? count : buffer.size())) {
                        return work.status;
                    }
                    out.append(std::make_reverse_iterator(converted.ptr),
                               std::make_reverse_iterator(buffer.data()));
                    if (!remaining.empty()) {
                        out.append(buffer.size() - count, '0');
                    }
                }
                std::reverse(out.begin() + static_cast<std::string::difference_type>(digits_start), out.end());
            }
        } else {
            constexpr std::string_view digits = "0123456789abcdef";
            const std::size_t digit_bits = base == IntegerBase::binary ? 1 : 4;
            const auto count = (bits - 1) / digit_bits + 1;
            if (!work.take(count)) {
                return work.status;
            }
            if (!work.allocate(count)) {
                return work.status;
            }
            out.reserve(count + out.size());
            for (std::size_t digit = count; digit-- > 0;) {
                const auto offset = digit * digit_bits;
                out.push_back(digits[(words[offset / limb_bits] >> (offset % limb_bits)) &
                                     (radix(base) - 1)]);
            }
        }
        result = std::move(out);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

IntegerError Integer::from_bytes(
    std::span<const std::byte> bytes, IntegerKind kind, Integer& result, IntegerLimits limits) {
    if (limits.context && limits.context->checkpoint() != OperationStatus::ok) {
        return cancelled;
    }
    try {
        if (bytes.empty()) {
            return invalid_input;
        }
        Work work{limits.max_work, limits.context};
        if (!valid_limits(limits)) {
            return resource_limit;
        }
        if (!work.take(bytes.size())) {
            return work.status;
        }
        const bool signed_value = kind == IntegerKind::signed_integer;
        const bool negative = signed_value && (bytes.back() & std::byte{0x80}) != std::byte{0};
        const auto extension = negative ? std::byte{0xff} : std::byte{0};
        while (bytes.size() > 1 && bytes.back() == extension) {
            const auto next = bytes[bytes.size() - 2];
            if (signed_value && ((next & std::byte{0x80}) != std::byte{0}) != negative) {
                break;
            }
            bytes = bytes.first(bytes.size() - 1);
        }
        const auto max_bytes = (limits.max_bits + 7) / 8;
        if (bytes.size() > max_bytes + 1) {
            return resource_limit;
        }
        if (!work.take(bytes.size())) {
            return work.status;
        }
        Integer out(kind);
        const auto out_limbs = (bytes.size() + 3) / 4;
        if (out_limbs > out.small_.size() && !work.allocate(out_limbs * sizeof(Limb))) {
            return work.status;
        }
        const auto words = IntegerMath::buffer(out, out_limbs);
        unsigned carry = 1;
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            auto value = std::to_integer<unsigned>(bytes[i]);
            if (negative) {
                carry += value ^ 0xff;
                value = carry & 0xff;
                carry >>= 8;
            }
            words[i / 4] |= static_cast<Limb>(value) << (8 * (i % 4));
        }
        out.negative_ = negative;
        IntegerMath::normalize(out);
        return IntegerMath::finish(std::move(out), result, limits);
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

IntegerError Integer::to_bytes(std::vector<std::byte>& result, IntegerLimits limits) const {
    if (limits.context && limits.context->checkpoint() != OperationStatus::ok) {
        return cancelled;
    }
    try {
        if (!IntegerMath::fits(*this, limits)) {
            return resource_limit;
        }
        const auto bits = bit_width();
        std::size_t count = std::max<std::size_t>(1, (bits + 7) / 8);
        Work work{limits.max_work, limits.context};
        const auto words = IntegerMath::limbs(*this);
        if (kind_ == IntegerKind::signed_integer && bits != 0 && bits % 8 == 0) {
            if (negative_ && !work.take(words.size())) {
                return work.status;
            }
            count += !negative_ || !IntegerMath::power_of_two(*this);
        }
        if (!work.take(count)) {
            return work.status;
        }
        if (!work.allocate(count)) {
            return work.status;
        }
        std::vector<std::byte> out(count);
        unsigned carry = 1;
        for (std::size_t i = 0; i < count; ++i) {
            auto value = (IntegerMath::word(words, i / 4) >> (8 * (i % 4))) & 0xff;
            if (negative_) {
                carry += value ^ 0xff;
                value = carry & 0xff;
                carry >>= 8;
            }
            out[i] = static_cast<std::byte>(value);
        }
        result = std::move(out);
        return none;
    } catch (const std::bad_alloc&) {
        return resource_limit;
    }
}

}  // namespace ddm
