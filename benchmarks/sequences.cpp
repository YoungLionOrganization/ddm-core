// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/binary.hpp"
#include "ddm/writer.hpp"
#include <bit>
#include <set>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace ddm;
using Bytes = std::vector<std::byte>;
using View = std::span<const std::byte>;
using Clock = std::chrono::steady_clock;
constexpr std::size_t count = 67;
constexpr std::array distributions{"zero", "runs", "repeat", "mixed", "wide"};

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

auto elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

void hex_field(View bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::cout << ',';
    for (auto b : bytes) {
        const auto n = std::to_integer<unsigned>(b);
        std::cout << digits[n >> 4] << digits[n & 15];
    }
}

using Numbers = std::array<std::uint64_t, count>;
using Layout = SequenceLayout;
constexpr MetadataWidths widths{2, 2, 2, 2, 2};
constexpr auto type = ValueType::unsigned_integer;

Numbers generate(std::string_view kind) {
    Numbers values{};
    for (std::size_t i = 0; i < count; ++i) {
        if (kind == "runs") values[i] = (i / 13) * 257;
        if (kind == "repeat") values[i] = (i * 7 % 11) * 37;
        if (kind == "mixed") values[i] = std::uint64_t{i + 1} << (8 * (i / 3 % 8));
        if (kind == "wide") values[i] = 0xffffffffffffffffULL - i;
    }
    return values;
}

std::size_t size_of(std::uint64_t n) {
    return std::max<std::size_t>(1, (static_cast<std::size_t>(std::bit_width(n)) + 7) / 8);
}

void verify(const FieldValue& value, std::uint64_t expected) {
    std::uint64_t actual = 0;
    check(value.type == type && narrow_uint_le(value.bytes, actual) == BinaryError::none &&
          actual == expected, "UINT mismatch");
}

void measure(unsigned sample, std::string_view kind, const Numbers& numbers,
             Profile profile, Layout layout) {
    const auto largest = *std::max_element(numbers.begin(), numbers.end());
    std::array<std::array<std::byte, 8>, count> slots{};
    std::array<RecordValueInput, count> inputs{};
    std::size_t logical = 0, payload = 0, index = 0;
    std::set<std::uint64_t> distinct;
    for (std::size_t i = 0; i < count; ++i) {
        const auto n = numbers[i];
        logical += size_of(n);
        const auto width = size_of(layout == Layout::fixed ? largest : n);
        for (std::size_t j = 0; j < width; ++j)
            slots[i][j] = static_cast<std::byte>((n >> (8 * j)) & 255);
        inputs[i] = {type, View(slots[i]).first(width)};
        if (layout == Layout::dictionary && !distinct.insert(n).second) continue;
        if (layout == Layout::run_length && i && n == numbers[i - 1]) continue;
        payload += width;
    }
    if (layout == Layout::bit_packed)
        payload = (count * std::max<std::size_t>(1, static_cast<std::size_t>(std::bit_width(largest))) + 7) / 8;
    if (layout == Layout::dictionary) index = count * widths.id;
    if (layout == Layout::offsets) index = (count + 1) * widths.offset;

    const auto start = Clock::now();
    const auto bytes = std::get<Bytes>(encode_sequence(profile, layout, type, inputs, widths, 4096));
    const auto encode_ns = elapsed(start);
    check(bytes.size() > payload + index, "framing");
    const auto opening = Clock::now();
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    const auto open_ns = elapsed(opening);
    const auto validating = Clock::now();
    check(!reader.validate_all(), "validation");
    const auto validate_ns = elapsed(validating);
    const auto listing = Clock::now();
    const auto items = std::get<std::vector<FieldValue>>(reader.list_values());
    const auto list_ns = elapsed(listing);
    check(items.size() == count, "count");
    for (std::size_t i = 0; i < count; ++i) verify(items[i], numbers[i]);
    const auto reading = Clock::now();
    for (std::size_t j = 0; j < count; ++j) {
        const auto i = j * 29 % count;
        verify(std::get<std::optional<FieldValue>>(reader.at(i)).value(), numbers[i]);
    }
    const auto read_ns = elapsed(reading);

    const auto limited = encode_sequence(profile, layout, type, inputs, widths, bytes.size() - 1);
    check(std::holds_alternative<DocumentError>(limited), "short cap");
    const auto truncated = DocumentReader::open_memory(View(bytes).first(bytes.size() - 1));
    if (const auto* partial = std::get_if<DocumentReader>(&truncated))
        check(partial->validate_all().has_value(), "accepted truncation");

    std::cout << sample << ',' << kind << ',' << static_cast<int>(profile) << ','
              << static_cast<int>(layout) << ',' << logical << ',' << payload << ',' << index
              << ',' << bytes.size() - payload - index << ',' << bytes.size() << ',' << encode_ns
              << ',' << open_ns << ',' << validate_ns << ',' << list_ns << ',' << read_ns;
    hex_field(bytes);
    std::cout << '\n';
}
}  // namespace

int main(int argc, char** argv) try {
    constexpr auto usage = "usage: ddm-bench-sequences <1..20>";
    check(argc == 2, usage);
    unsigned repetitions = 0;
    const std::string_view arg(argv[1]);
    const auto end = arg.data() + arg.size();
    const auto parsed = std::from_chars(arg.data(), end, repetitions);
    check(parsed.ec == std::errc{} && parsed.ptr == end && repetitions && repetitions <= 20, usage);
    std::cout << "sample,distribution,profile,mode,logical,payload,index,framing,file,"
                 "encode_ns,open_ns,validate_ns,list_ns,lookup_ns,hex\n";
    for (unsigned n = 1; n <= repetitions; ++n) {
        for (auto kind : distributions) {
            const auto numbers = generate(kind);
            for (auto profile : {Profile::standard, Profile::packed}) {
                for (auto layout : {Layout::heterogeneous, Layout::variable, Layout::fixed,
                                    Layout::adaptive, Layout::offsets, Layout::run_length,
                                    Layout::bit_packed, Layout::dictionary}) {
                    const bool supported = profile == Profile::standard ? layout <= Layout::offsets
                        : layout != Layout::heterogeneous && layout != Layout::offsets;
                    if (supported) measure(n, kind, numbers, profile, layout);
                    else check(std::get<DocumentError>(encode_sequence(profile, layout, type, {}, widths)).code
                               == DocumentErrorCode::unsupported_feature, "unsupported combination");
                }
            }
        }
    }
    return std::cout.flush() ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
