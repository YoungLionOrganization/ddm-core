// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/binary.hpp"
#include "ddm/document.hpp"
#include "ddm/lazy.hpp"
#include "ddm/storage.hpp"
#include "ddm/writer.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#if defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#include <sys/utsname.h>
#endif

namespace {

using Byte = std::byte;
using Bytes = std::vector<Byte>;
using ddm::DocumentReader;
using ddm::Profile;
using ddm::SequenceLayout;
using ddm::ValueType;

constexpr std::size_t mebibyte = 1024 * 1024;

void check(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

void require_success(std::optional<ddm::DocumentError> error) {
    if (error) {
        throw std::runtime_error("DDM error " + std::to_string(static_cast<int>(error->code)) +
                                 " at byte " + std::to_string(error->offset));
    }
}

template<class T>
T require(ddm::DocumentResult<T> result) {
    if (const auto* error = std::get_if<ddm::DocumentError>(&result)) {
        require_success(*error);
    }
    return std::get<T>(std::move(result));
}

template<class T>
T present(std::optional<T> value) {
    check(value.has_value(), "missing benchmark value");
    return std::move(*value);
}

class ScratchDirectory {
public:
    ScratchDirectory() {
        const auto temp = std::filesystem::temp_directory_path();
        std::random_device random;
        for (int attempt = 0; attempt < 32; ++attempt) {
            auto candidate = temp / ("ddm-bench-" + std::to_string(random()) + "-" +
                                     std::to_string(random()));
            if (std::filesystem::create_directory(candidate)) {
                path_ = std::move(candidate);
                return;
            }
        }
        throw std::runtime_error("could not create a benchmark directory");
    }

    ScratchDirectory(const ScratchDirectory&) = delete;
    ScratchDirectory& operator=(const ScratchDirectory&) = delete;

    ~ScratchDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    [[nodiscard]] std::filesystem::path file(std::string_view name) const {
        return path_ / name;
    }

private:
    std::filesystem::path path_;
};

class Benchmark {
public:
    explicit Benchmark(unsigned iterations) : iterations_(iterations) {}

    template<class Work>
    double time(std::string_view dataset, std::string_view operation, std::size_t operations,
              std::size_t logical_bytes, Work work) const {
        using Clock = std::chrono::steady_clock;
        const auto expected = work(0);
        std::vector<double> samples;
        samples.reserve(iterations_);
        for (unsigned iteration = 1; iteration <= iterations_; ++iteration) {
            const auto start = Clock::now();
            const auto result = work(iteration);
            const auto stop = Clock::now();
            check(result == expected, "inconsistent benchmark results");
            samples.push_back(std::chrono::duration<double>(stop - start).count());
        }
        std::ranges::sort(samples);
        const auto middle = samples.size() / 2;
        const auto median = samples.size() % 2 == 0 ? (samples[middle - 1] + samples[middle]) / 2
                                                    : samples[middle];
        const auto seconds_per_operation = median / static_cast<double>(operations);
        const auto mib_per_second = median > 0.0
            ? static_cast<double>(logical_bytes) / static_cast<double>(mebibyte) / median
            : 0.0;
        std::cout << "time," << dataset << ',' << operation << ',' << iterations_ << ','
                  << operations << ',' << logical_bytes << ',' << median * 1e3 << ','
                  << samples.front() * 1e3 << ',' << seconds_per_operation * 1e9 << ','
                  << mib_per_second << ',' << expected << '\n';
        return median;
    }

private:
    unsigned iterations_;
};

void report_size(std::string_view dataset, std::string_view layout, const DocumentReader& reader,
                 std::size_t logical_bytes, std::optional<std::size_t> framing_bytes = std::nullopt) {
    const auto info = reader.info();
    const auto ratio = static_cast<double>(logical_bytes) / static_cast<double>(info.file_bytes);
    std::cout << "size," << dataset << ',' << layout << ',' << logical_bytes << ',' << info.file_bytes
              << ',' << info.header_bytes << ',';
    if (framing_bytes) {
        std::cout << *framing_bytes;
    } else {
        std::cout << "NA";
    }
    std::cout << ',' << ratio << '\n';
}

void report_skip(std::string_view dataset, std::string_view operation, std::string_view reason) {
    std::cout << "skip," << dataset << ',' << operation << ',' << reason << '\n';
}

std::uint64_t uint_value(const ddm::FieldValue& value) {
    check(value.type == ValueType::unsigned_integer && value.bytes.size() == 3,
          "expected a three-byte UINT");
    return std::to_integer<std::uint64_t>(value.bytes[0]) |
           std::to_integer<std::uint64_t>(value.bytes[1]) << 8 |
           std::to_integer<std::uint64_t>(value.bytes[2]) << 16;
}

std::uint64_t sample_value(const ddm::FieldValue& value) {
    const auto type = static_cast<std::uint64_t>(value.type);
    if (value.bytes.empty()) {
        return type;
    }
    return type + value.bytes.size() + std::to_integer<unsigned>(value.bytes.front()) +
           std::to_integer<unsigned>(value.bytes.back());
}

void benchmark_layouts(const Benchmark& benchmark) {
    using Layout = ddm::PackedUIntLayout;
    constexpr std::size_t count = 1024;
    constexpr std::size_t probes = 128;
    constexpr auto payload = count * sizeof(std::uint64_t);
    struct Sample {
        std::string_view name;
        double seconds;
        std::uint64_t peak;
        std::size_t bytes;
    };
    constexpr std::array work{"encode", "sequential", "random", "replace_rewrite"};
    for (const std::string_view dataset : {"short_runs", "rare_wide"}) {
        std::vector<std::uint64_t> values(count);
        for (std::size_t i = 0; i < count; ++i) {
            values[i] = dataset == "short_runs" ? i / 16 : i % 97 == 0 ? (1ULL << 60) : i % 17;
        }
        std::array<std::vector<Sample>, work.size()> samples;
        for (const auto& [layout, name] : {std::pair{Layout::fixed, "fixed"},
                 std::pair{Layout::variable, "variable"}, std::pair{Layout::bit_packed, "bitpack"},
                 std::pair{Layout::run_length, "rle"}}) {
            const auto encoded = require(ddm::encode_packed_uint(values, mebibyte, {}, {}, layout));
            const auto reader = require(DocumentReader::open_memory(encoded.bytes));
            require_success(reader.validate_all());
            const auto number = [](const ddm::FieldValue& item) {
                ddm::BinaryReader source(item.bytes);
                std::uint64_t result = 0;
                check(item.type == ValueType::unsigned_integer &&
                      source.read_uint_le(item.bytes.size(), result) == ddm::BinaryError::none,
                      "expected machine UINT");
                return result;
            };
            for (std::size_t op = 0; op < work.size(); ++op) {
                std::uint64_t peak = 0;
                const auto measure = [&](unsigned) {
                    const auto context = ddm::OperationContext::create();
                    std::uint64_t checksum = 0;
                    if (op == 0) {
                        const auto output = require(ddm::encode_packed_uint(values, mebibyte, {}, context, layout));
                        check(output.bytes == encoded.bytes, "unstable layout");
                        checksum = output.bytes.size();
                    } else {
                        const auto source = require(DocumentReader::open_memory(encoded.bytes, {.context = context}));
                        if (op == 2) {
                            for (std::size_t j = 0; j < probes; ++j) {
                                const auto i = (j * 997) % count;
                                const auto value = number(present(require(source.at(i))));
                                check(value == values[i], "random value mismatch");
                                checksum += value;
                            }
                        } else {
                            const auto items = require(source.list_values());
                            check(items.size() == count, "unexpected row count");
                            std::vector<std::uint64_t> edited;
                            if (op == 3) {
                                edited.reserve(count);
                            }
                            for (std::size_t i = 0; i < count; ++i) {
                                const auto value = number(items[i]);
                                check(value == values[i], "sequential value mismatch");
                                checksum += value;
                                if (op == 3) {
                                    edited.push_back(value);
                                }
                            }
                            if (op == 3) {
                                edited[count / 2] ^= 1;
                                const auto changed = require(ddm::encode_packed_uint(edited, mebibyte, {}, context, layout));
                                const auto verified = require(DocumentReader::open_memory(changed.bytes, {.context = context}));
                                check(number(present(require(verified.at(count / 2)))) == edited[count / 2],
                                      "changed value mismatch");
                                checksum = changed.bytes.size();
                            }
                        }
                    }
                    peak = std::max(peak, context->usage().peak_allocated_bytes);
                    return checksum;
                };
                const auto seconds = benchmark.time(dataset, std::string(name) + "_" + work[op],
                    op == 2 ? probes : op == 1 ? count : 1, op == 2 ? probes * sizeof(std::uint64_t) : payload, measure);
                samples[op].push_back({name, seconds, peak, encoded.bytes.size()});
            }
        }
        for (std::size_t op = 0; op < work.size(); ++op) {
            auto& group = samples[op];
            std::ranges::sort(group, [](const Sample& a, const Sample& b) {
                return a.seconds != b.seconds ? a.seconds < b.seconds : a.peak < b.peak;
            });
            for (const auto& sample : group) {
                std::cout << "rank," << dataset << ',' << work[op] << ',' << sample.name << ','
                          << sample.seconds * 1e3 << ',' << sample.peak << ',' << sample.bytes << '\n';
            }
        }
    }
}

void benchmark_lists(const Benchmark& benchmark) {
    constexpr std::string_view dataset = "variable_strings";
    constexpr std::size_t count = 2048;
    constexpr std::array text{Byte{65}, Byte{66}, Byte{67}};
    std::vector<ddm::RecordValueInput> items;
    for (std::size_t i = 0; i < count; ++i) {
        items.push_back({ValueType::string, std::span{text}.first(i % 4)});
    }
    constexpr auto payload = count * 3 / 2;
    const auto bytes = require(ddm::encode_sequence(Profile::standard, SequenceLayout::variable,
        ValueType::string, items, {1, 1, 2, 1, 2}));
    const auto open = [&](std::uint64_t interval) {
        return require(DocumentReader::open_memory(bytes, {.list_checkpoint_interval = interval}));
    };
    const auto plain = open(0);
    const auto sparse = open(32);
    const auto read = [&](const DocumentReader& reader) {
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const auto index = (i * 997) % count;
            const auto value = present(require(reader.at(index)));
            check(std::ranges::equal(value.bytes, items[index].bytes), "wrong indexed string");
            sum += sample_value(value);
        }
        return sum;
    };
    benchmark.time(dataset, "open_lazy", 1, bytes.size(),
                   [&](unsigned) { return open(0).info().entry_count; });
    benchmark.time(dataset, "open_index_32", 1, bytes.size(),
                   [&](unsigned) { return open(32).info().entry_count; });
    benchmark.time(dataset, "random_lazy", count, payload, [&](unsigned) { return read(plain); });
    benchmark.time(dataset, "random_index_32", count, payload, [&](unsigned) { return read(sparse); });
    benchmark.time(dataset, "visit", count, payload, [&](unsigned) {
        std::uint64_t sum = 0;
        require_success(plain.visit_list([&](auto index, const auto& value) {
            check(std::ranges::equal(value.bytes, items[index].bytes), "wrong visited string");
            sum += sample_value(value);
            return true;
        }));
        return sum;
    });
}

void benchmark_lazy(const Benchmark& benchmark, const ScratchDirectory& scratch) {
    constexpr std::size_t count = 1024;
    constexpr std::size_t payload = count * 3;
    constexpr std::size_t large = mebibyte;
    std::vector<std::uint64_t> values;
    std::mt19937 generator(0x44444d);
    for (std::size_t i = 0; i < count; ++i) {
        values.push_back(0x10000 + (generator() & 0x7ffff));
    }
    const auto path = scratch.file("lazy.ddm");
    const auto packed = require(ddm::encode_packed_uint(values));
    require_success(ddm::publish_document(path, packed.bytes));
    const auto scan = [&](const auto& source) {
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const auto value = uint_value(present(require(source.at(i))));
            check(value == values[i], "wrong cached UINT");
            sum += value;
        }
        return sum;
    };
    std::cout << "# cache,dataset,operation,hits,misses,evictions,prefetched,entries,retained_bytes,budget\n";
    const auto compare = [&](std::string_view dataset, const DocumentReader& source) {
        benchmark.time(dataset, "direct", count, payload, [&](unsigned) { return scan(source); });
        const auto measure = [&](std::string_view operation, std::size_t budget, bool prefetch, bool warm) {
            const ddm::LazyOptions options{.cache_bytes = budget, .sequential_prefetch = prefetch};
            const ddm::LazyReader resident(source, options);
            if (warm) {
                scan(resident);
            }
            ddm::LazyStats stats{};
            benchmark.time(dataset, operation, count, payload, [&](unsigned) {
                const auto reader = warm ? resident : ddm::LazyReader(source, options);
                const auto before = reader.stats();
                const auto result = scan(reader);
                stats = reader.stats();
                stats.hits -= before.hits;
                stats.misses -= before.misses;
                stats.evictions -= before.evictions;
                stats.prefetched -= before.prefetched;
                check(stats.hits + stats.misses == count && stats.bytes <= budget, "invalid lazy accounting");
                check(!warm || stats.hits == count, "warm reads missed the cache");
                check(!prefetch || (stats.prefetched && stats.hits), "unused prefetch");
                check(budget == large || stats.evictions, "small working set did not evict");
                return result;
            });
            std::cout << "cache," << dataset << ',' << operation << ',' << stats.hits << ',' << stats.misses
                      << ',' << stats.evictions << ',' << stats.prefetched << ',' << stats.entries << ','
                      << stats.bytes << ',' << budget << '\n';
        };
        measure("cold", large, false, false);
        measure("warm", large, false, true);
        measure("cold_prefetch", large, true, false);
        measure("evict", 4096, false, false);
    };
    compare("lazy_file", require(DocumentReader::open_file(path)));
    const auto mapped = require(DocumentReader::open_mapped(path));
    if (mapped.is_mapped()) {
        compare("lazy_mapped", mapped);
    } else {
        report_skip("lazy_mapped", "mapped_access", "mapping_fell_back_to_file_io");
    }
}

void benchmark_uint(const Benchmark& benchmark, const ScratchDirectory& scratch) {
    constexpr std::string_view dataset = "million_uint";
    constexpr std::size_t count = 1'000'000;
    constexpr std::size_t logical_bytes = 3 * count;
    std::vector<std::uint64_t> values;
    values.reserve(count);
    std::mt19937 generator(0x44444d);
    for (std::size_t i = 0; i < count; ++i) {
        values.push_back(0x10000 + (generator() & 0x7ffff));
    }
    const auto encode = [&] { return require(ddm::encode_packed_uint(values)); };
    benchmark.time(dataset, "packed_uint_plan_and_encode", 1, logical_bytes,
                   [&](unsigned) { return encode().bytes.size(); });
    const auto packed = encode();
    check(packed.plan.layout == ddm::PackedUIntLayout::bit_packed, "expected bit-packed UINTs");

    ddm::ReadLimits limits;
    limits.max_fields = count;
    const auto reader = require(DocumentReader::open_memory(packed.bytes, limits));
    require_success(reader.validate_all());
    const auto info = reader.info();
    check(info.entry_count == count, "unexpected UINT count");
    report_size(dataset, "packed_bit_packed", reader, logical_bytes,
                info.header_bytes + 1 + info.length_width + info.type_width + 1);

    const auto path = scratch.file("uint.ddm");
    require_success(ddm::publish_document(path, packed.bytes, limits));
    const auto file = require(DocumentReader::open_file(path, limits));
    const auto mapped = require(DocumentReader::open_mapped(path, limits));
    std::vector<std::size_t> indices(4096);
    for (auto& index : indices) {
        index = generator() % count;
    }

    const auto random_reads = [&](const DocumentReader& source) {
        std::uint64_t checksum = 0;
        for (const auto index : indices) {
            const auto value = uint_value(present(require(source.at(index))));
            check(value == values[index], "wrong random UINT");
            checksum += value;
        }
        return checksum;
    };
    const auto sequential_reads = [&](const DocumentReader& source) {
        std::uint64_t checksum = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const auto value = uint_value(present(require(source.at(i))));
            check(value == values[i], "wrong sequential UINT");
            checksum += value;
        }
        return checksum;
    };
    benchmark.time(dataset, "decode_sequential_memory", count, logical_bytes,
                   [&](unsigned) { return sequential_reads(reader); });
    benchmark.time(dataset, "decode_random_memory", indices.size(), 3 * indices.size(),
                   [&](unsigned) { return random_reads(reader); });
    benchmark.time(dataset, "decode_random_file", indices.size(), 3 * indices.size(),
                   [&](unsigned) { return random_reads(file); });
    if (mapped.is_mapped()) {
        benchmark.time(dataset, "decode_random_mapped", indices.size(), 3 * indices.size(),
                       [&](unsigned) { return random_reads(mapped); });
        benchmark.time(dataset, "decode_sequential_mapped", count, logical_bytes,
                       [&](unsigned) { return sequential_reads(mapped); });
    } else {
        report_skip(dataset, "mapped_access", "mapping_fell_back_to_file_io");
    }
}

Bytes nested_fields() {
    constexpr std::array outer{Byte{1}, Byte{2}, Byte{4}, Byte{1}, Byte{3}, Byte{1}, Byte{0x41}};
    constexpr std::array empty_record{Byte{0}};
    constexpr std::array field{Byte{0x41}};
    const std::array fields{ddm::StandardField{1, "outer", ValueType::record, outer},
                            ddm::StandardField{2, "inner", ValueType::record, empty_record},
                            ddm::StandardField{3, "leaf", ValueType::string, field}};
    return require(ddm::encode_standard_fields_v1_1(fields, {}, {1, 1, 1, 1, 1}));
}

void benchmark_records(const Benchmark& benchmark) {
    constexpr std::size_t count = 512;
    constexpr ddm::MetadataWidths widths{1, 1, 2, 1, 2};
    constexpr std::array number{Byte{0x56}, Byte{0x34}, Byte{0x12}};
    constexpr std::array wide{Byte{0x12}, Byte{0x34}, Byte{0x56}, Byte{0x78}, Byte{0x9a},
                              Byte{0xbc}, Byte{0xde}, Byte{0xef}, Byte{0x22}, Byte{0x11},
                              Byte{0x33}, Byte{0x44}, Byte{0x55}, Byte{0x66}, Byte{0x77}, Byte{0x88}};
    constexpr std::array text{Byte{0x64}, Byte{0x64}, Byte{0x6d}};
    const std::array fields{ddm::SchemaFieldInput{1, ValueType::unsigned_integer, 3},
                            ddm::SchemaFieldInput{2, ValueType::integer, wide.size()},
                            ddm::SchemaFieldInput{3, ValueType::string, text.size()}};
    const std::array common{std::optional{ddm::RecordValueInput{ValueType::unsigned_integer, number}},
                            std::optional{ddm::RecordValueInput{ValueType::integer, wide}},
                            std::optional{ddm::RecordValueInput{ValueType::string, text}}};
    std::vector<ddm::RecordInput> records(count, ddm::RecordInput{common});
    const auto record_layout = [&](Profile profile, ddm::SchemaLayout layout, std::string_view dataset,
                                   std::string_view label, std::span<const ddm::SchemaFieldInput> schema,
                                   std::size_t logical_bytes) {
        const auto encode = [&] {
            return require(ddm::encode_record_sequence(profile, {1, 1}, schema, records, layout, widths));
        };
        const auto bytes = encode();
        const auto reader = require(DocumentReader::open_memory(bytes));
        report_size(dataset, label, reader, logical_bytes, bytes.size() - logical_bytes);
        benchmark.time(dataset, std::string(label) + "_encode", 1, logical_bytes,
                       [&](unsigned) { return encode().size(); });
        benchmark.time(dataset, std::string(label) + "_validate", count, logical_bytes,
                       [&](unsigned) {
                           require_success(reader.validate_all());
                           return reader.info().entry_count;
                       });
        benchmark.time(dataset, std::string(label) + "_decode_fields", count, logical_bytes,
                       [&](unsigned) {
                           std::uint64_t checksum = 0;
                           for (std::size_t i = 0; i < count; ++i) {
                               for (std::size_t field = 0; field < schema.size(); ++field) {
                                   const auto value = present(require(reader.record_field(i, schema[field].id)));
                                   const auto expected = records[i][field].value();
                                   check(value.type == expected.type &&
                                         std::ranges::equal(value.bytes, expected.bytes), "wrong record field");
                                   checksum += sample_value(value);
                               }
                           }
                           return checksum;
                       });
    };
    constexpr std::string_view fixed_dataset = "heterogeneous_fixed_records";
    constexpr auto row_bytes = number.size() + wide.size() + text.size();
    using Layout = ddm::SchemaLayout;
    record_layout(Profile::standard, Layout::inline_fields, fixed_dataset, "standard_inline", fields, count * row_bytes);
    record_layout(Profile::schema, Layout::inline_fields, fixed_dataset, "schema_inline", fields, count * row_bytes);
    record_layout(Profile::packed, Layout::inline_fields, fixed_dataset, "packed_inline", fields, count * row_bytes);

    auto nullable_fields = fields;
    nullable_fields[2].fixed_width = 0;
    nullable_fields[2].nullable = true;
    auto null_row = common;
    null_row[2] = ddm::RecordValueInput{ValueType::null, {}};
    for (std::size_t i = 1; i < count; i += 2) {
        records[i] = null_row;
    }
    record_layout(Profile::schema, Layout::presence, "heterogeneous_nullable_records", "schema_presence",
                  nullable_fields, count * row_bytes - count / 2 * text.size());

    constexpr std::string_view container_dataset = "nested_records_64_sections";
    const auto child = nested_fields();
    const auto child_reader = require(DocumentReader::open_memory(child));
    constexpr std::size_t section_count = 64;
    std::vector<ddm::ContainerSection> sections;
    sections.reserve(section_count);
    for (std::size_t i = 0; i < section_count; ++i) {
        sections.push_back({i + 1, static_cast<std::uint8_t>(child_reader.profile()), true, child});
    }
    const auto encode = [&] { return require(ddm::encode_container(sections)); };
    const auto bytes = encode();
    const auto reader = require(DocumentReader::open_memory(bytes));
    const auto child_bytes = child.size() * section_count;
    report_size(container_dataset, "container", reader, child_bytes, bytes.size() - child_bytes);
    benchmark.time(container_dataset, "container_encode", 1, child_bytes,
                   [&](unsigned) { return encode().size(); });
    benchmark.time(container_dataset, "container_validate", section_count, child_bytes,
                   [&](unsigned) {
                       require_success(reader.validate_all());
                       return reader.info().entry_count;
                   });
    const auto decode_nested = [](const DocumentReader& source) {
        const auto outer = present(require(source.field(1)));
        const auto inner = present(require(source.nested_field(outer, 2)));
        const auto leaf = present(require(source.nested_field(inner, 3)));
        check(leaf.type == ValueType::string && leaf.bytes.size() == 1 && leaf.bytes.front() == Byte{0x41},
              "wrong nested value");
        return sample_value(leaf);
    };
    constexpr std::size_t lookups = 1024;
    benchmark.time(container_dataset, "standard_nested_decode", lookups, lookups,
                   [&](unsigned) {
                       std::uint64_t checksum = 0;
                       for (std::size_t i = 0; i < lookups; ++i) {
                           checksum += decode_nested(child_reader);
                       }
                       return checksum;
                   });
    benchmark.time(container_dataset, "container_nested_decode", lookups, lookups,
                   [&](unsigned) {
                       std::uint64_t checksum = 0;
                       for (std::size_t i = 0; i < lookups; ++i) {
                           checksum += decode_nested(present(require(reader.section(1 + (i % section_count)))));
                       }
                       return checksum;
                   });
}

void benchmark_strings(const Benchmark& benchmark) {
    constexpr std::string_view long_dataset = "long_string_4mib";
    const Bytes long_text(4 * mebibyte, Byte{0x41});
    const std::array fields{ddm::StandardField{1, "text", ValueType::string, long_text}};
    const auto encode_long = [&] { return require(ddm::encode_standard_fields_v1_1(fields)); };
    const auto document = encode_long();
    const auto reader = require(DocumentReader::open_memory(document));
    report_size(long_dataset, "standard_fields", reader, long_text.size(), document.size() - long_text.size());
    benchmark.time(long_dataset, "standard_encode", 1, long_text.size(),
                   [&](unsigned) { return encode_long().size(); });
    benchmark.time(long_dataset, "standard_decode", 1, long_text.size(),
                   [&](unsigned) {
                       const auto value = present(require(reader.field(1)));
                       check(value.type == ValueType::string && value.bytes == long_text, "wrong long STRING");
                       return sample_value(value);
                   });

    constexpr std::string_view dataset = "repeated_strings";
    constexpr std::size_t count = 16'384;
    constexpr ddm::MetadataWidths widths{1, 1, 2, 1, 4};
    const std::array texts{Bytes(128, Byte{0x41}), Bytes(128, Byte{0x42}),
                           Bytes(128, Byte{0x43}), Bytes(128, Byte{0x44})};
    std::vector<ddm::RecordValueInput> values;
    values.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        values.push_back({ValueType::string, texts[i % texts.size()]});
    }
    constexpr auto logical_bytes = count * 128;
    const auto encode = [&](Profile profile, SequenceLayout layout) {
        return require(ddm::encode_sequence(profile, layout, ValueType::string, values, widths));
    };
    const auto standard = encode(Profile::standard, SequenceLayout::fixed);
    const auto source = require(DocumentReader::open_memory(standard));
    report_size(dataset, "standard_fixed", source, logical_bytes, standard.size() - logical_bytes);
    benchmark.time(dataset, "standard_fixed_encode", 1, logical_bytes,
                   [&](unsigned) { return encode(Profile::standard, SequenceLayout::fixed).size(); });
    const auto convert = [&] {
        return require(ddm::repack_sequence(source, Profile::packed, SequenceLayout::dictionary));
    };
    const auto packed = convert();
    const auto dictionary = require(DocumentReader::open_memory(packed));
    report_size(dataset, "packed_dictionary", dictionary, logical_bytes,
                packed.size() - texts.size() * texts.front().size());
    benchmark.time(dataset, "standard_to_packed_dictionary", 1, logical_bytes,
                   [&](unsigned) { return convert().size(); });

    const auto decode = [&](const DocumentReader& input) {
        std::uint64_t checksum = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const auto value = present(require(input.at(i)));
            check(value.type == ValueType::string && value.bytes == texts[i % texts.size()],
                  "wrong repeated STRING");
            checksum += sample_value(value);
        }
        return checksum;
    };
    benchmark.time(dataset, "standard_fixed_decode", count, logical_bytes,
                   [&](unsigned) { return decode(source); });
    benchmark.time(dataset, "packed_dictionary_decode", count, logical_bytes,
                   [&](unsigned) { return decode(dictionary); });

    for (std::size_t i = 0; i < count; i += 8) {
        values[i] = {ValueType::null, {}};
    }
    const auto nullable_bytes = logical_bytes - (count / 8) * 128;
    const auto offsets = encode(Profile::standard, SequenceLayout::offsets);
    const auto nullable = require(DocumentReader::open_memory(offsets));
    constexpr std::string_view nullable_dataset = "repeated_nullable_strings";
    report_size(nullable_dataset, "standard_nullable_offsets", nullable, nullable_bytes,
                offsets.size() - nullable_bytes);
    benchmark.time(nullable_dataset, "standard_nullable_encode", 1, nullable_bytes,
                   [&](unsigned) { return encode(Profile::standard, SequenceLayout::offsets).size(); });
    benchmark.time(nullable_dataset, "standard_nullable_decode", count, nullable_bytes,
                   [&](unsigned) {
                       std::uint64_t checksum = 0;
                       for (std::size_t i = 0; i < count; ++i) {
                           const auto value = present(require(nullable.at(i)));
                           check(value.type == values[i].type && std::ranges::equal(value.bytes, values[i].bytes),
                                 "wrong nullable STRING");
                           checksum += sample_value(value);
                       }
                       return checksum;
                   });
}

void benchmark_blob(const Benchmark& benchmark, const ScratchDirectory& scratch) {
    constexpr std::string_view dataset = "blob_32mib";
    constexpr auto blob_bytes = 32 * mebibyte;
    constexpr auto chunk_bytes = 256 * 1024;
    constexpr auto range_bytes = 64 * 1024;
    // Give each chunk the same 75% repeatable pattern and 25% pseudorandom data.
    Bytes input(blob_bytes);
    std::mt19937 generator(0x424c4f42);
    for (std::size_t i = 0; i < input.size(); ++i) {
        const auto within = i % chunk_bytes;
        input[i] = static_cast<Byte>((within < 3 * chunk_bytes / 4 ? within : generator()) & 0xff);
    }
    const auto run = [&](bool compressed, std::string_view label) {
        std::vector<ddm::BlobChunkInput> chunks;
        for (std::size_t offset = 0; offset < input.size(); offset += chunk_bytes) {
            chunks.push_back({std::span{input}.subspan(offset, chunk_bytes), compressed});
        }
        const auto encode = [&] { return require(ddm::encode_blob(chunks)); };
        const auto bytes = encode();
        const auto path = scratch.file(std::string(label) + ".ddm");
        require_success(ddm::publish_document(path, bytes));
        const auto reader = require(DocumentReader::open_file(path));
        check(reader.blob_size() == input.size(), "unexpected logical blob size");
        const auto info = reader.info();
        const auto framing = info.header_bytes + 1 + info.length_width +
                             chunks.size() * (1 + 2 * info.length_width + 4);
        report_size(dataset, label, reader, input.size(), framing);
        benchmark.time(dataset, std::string(label) + "_encode", 1, blob_bytes,
                       [&](unsigned) { return encode().size(); });
        benchmark.time(dataset, std::string(label) + "_file_range_scan", blob_bytes / range_bytes, blob_bytes,
                       [&](unsigned) {
                           std::uint64_t checksum = 0;
                           for (std::size_t offset = 0; offset < blob_bytes; offset += range_bytes) {
                               const auto range = require(reader.blob_range(offset, range_bytes));
                               check(std::ranges::equal(range, std::span{input}.subspan(offset, range_bytes)),
                                     "wrong BlobDDM range");
                               checksum += std::to_integer<unsigned>(range.back());
                           }
                           return checksum;
                       });
        constexpr std::size_t lookups = 32;
        benchmark.time(dataset, std::string(label) + "_cross_chunk_ranges", lookups, lookups * range_bytes,
                       [&](unsigned) {
                           std::uint64_t checksum = 0;
                           for (std::size_t i = 0; i < lookups; ++i) {
                               const auto offset = (i * 3 + 1) * chunk_bytes - range_bytes / 2;
                               const auto range = require(reader.blob_range(offset, range_bytes));
                               check(std::ranges::equal(range, std::span{input}.subspan(offset, range_bytes)),
                                     "wrong cross-chunk range");
                               checksum += std::to_integer<unsigned>(range.back());
                           }
                           return checksum;
                       });
    };
    run(false, "blob_raw");
    if (ddm::zstd_available()) {
        run(true, "blob_zstd");
    } else {
        report_skip(dataset, "blob_zstd", "zstd_provider_disabled");
    }
}

void benchmark_snapshots(const Benchmark& benchmark, const ScratchDirectory& scratch) {
    constexpr std::string_view dataset = "snapshot_1mib";
    const Bytes data(mebibyte, Byte{0x41});
    const std::array fields{ddm::StandardField{1, "data", ValueType::bytes, data}};
    const auto base = require(ddm::encode_standard_fields_v1_1(fields));
    const auto reader = require(DocumentReader::open_memory(base));
    report_size(dataset, "snapshot_base", reader, data.size(), base.size() - data.size());
    benchmark.time(dataset, "publish_snapshot", 1, base.size(),
                   [&](unsigned iteration) {
                       const auto path = scratch.file("snapshot-" + std::to_string(iteration));
                       require_success(ddm::publish_snapshot(path, base));
                       const auto size = std::filesystem::file_size(path);
                       check(size == base.size(), "unexpected snapshot size");
                       std::filesystem::remove(path);
                       return size;
                   });
    if (!std::holds_alternative<ddm::Sha256Digest>(ddm::sha256(base))) {
        report_skip(dataset, "apply_delta_chain", "sha256_provider_unavailable");
        return;
    }

    constexpr std::size_t steps = 4;
    std::array<Bytes, steps + 1> snapshots;
    std::array<Bytes, steps> encoded_deltas;
    snapshots[0] = base;
    for (std::size_t i = 0; i < steps; ++i) {
        snapshots[i + 1] = snapshots[i];
        auto& target = snapshots[i + 1];
        target.back() = static_cast<Byte>(0x42 + i);
        const auto before = std::get<ddm::Sha256Digest>(ddm::sha256(snapshots[i]));
        const auto after = std::get<ddm::Sha256Digest>(ddm::sha256(target));
        const std::array edits{ddm::DeltaEdit{target.size() - 1, 1, std::span{target}.last(1)}};
        encoded_deltas[i] = require(ddm::encode_delta_document({base.size(), target.size(), before, after}, edits));
        const auto delta = require(DocumentReader::open_memory(encoded_deltas[i]));
        report_size(dataset, "delta_edit", delta, 1, encoded_deltas[i].size() - 1);
    }
    benchmark.time(dataset, "apply_delta_chain", steps, steps * base.size(),
                   [&](unsigned iteration) {
                       std::uint64_t checksum = 0;
                       const Bytes* input = &base;
                       Bytes next(base.size());
                       for (std::size_t i = 0; i < steps; ++i) {
                           const auto delta = require(DocumentReader::open_memory(encoded_deltas[i]));
                           const auto path = scratch.file("delta-" + std::to_string(iteration) + "-" +
                                                          std::to_string(i));
                           require_success(ddm::apply_delta_document(*input, delta, path));
                           {
                               std::ifstream output(path, std::ios::binary);
                               output.read(reinterpret_cast<char*>(next.data()),
                                           static_cast<std::streamsize>(next.size()));
                               check(output && output.peek() == std::char_traits<char>::eof() &&
                                     next == snapshots[i + 1], "wrong delta target");
                               checksum += std::to_integer<unsigned>(next.back());
                           }
                           input = &next;
                           std::filesystem::remove(path);
                       }
                       return checksum;
                   });
}

void report_environment(std::string_view suite, unsigned iterations) {
#if defined(__clang__)
    std::cout << "# compiler=Clang " << __clang_version__ << '\n';
#elif defined(_MSC_VER)
    std::cout << "# compiler=MSVC " << _MSC_FULL_VER << '\n';
#elif defined(__GNUC__)
    std::cout << "# compiler=GCC " << __VERSION__ << '\n';
#endif
#if defined(__linux__) || defined(__APPLE__)
    struct utsname system {};
    if (uname(&system) == 0) {
        std::cout << "# os=" << system.sysname << ' ' << system.release << " architecture=" << system.machine << '\n';
    }
#elif defined(_WIN32)
    std::cout << "# os=Windows\n";
#endif
    if (const auto* cpu = std::getenv("DDM_BENCH_CPU")) {
        std::cout << "# cpu=" << cpu << '\n';
    }
    if (const auto* flags = std::getenv("DDM_BENCH_BUILD_FLAGS")) {
        std::cout << "# build_flags=" << flags << '\n';
    }
    std::cout << "# suite=" << suite << " iterations=" << iterations << " warmups=1"
              << " zstd=" << ddm::zstd_available() << " aes_gcm=" << ddm::aes_gcm_available() << '\n';
}

void report_memory() {
#if defined(__linux__) || defined(__APPLE__)
    struct rusage usage {};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
#if defined(__APPLE__)
        const auto bytes = static_cast<std::uint64_t>(usage.ru_maxrss);
#else
        const auto bytes = static_cast<std::uint64_t>(usage.ru_maxrss) * 1024;
#endif
        std::cout << "# process_peak_rss_bytes=" << bytes << '\n';
        return;
    }
#endif
    std::cout << "# process_peak_rss_bytes=NA\n";
}

}  // namespace

int main(int argc, char** argv) {
    try {
        unsigned iterations = 3;
        const auto suite = argc > 2 ? std::string_view(argv[2]) : "all";
        constexpr std::array suites{"all", "uint", "layouts", "lazy", "lists", "records", "strings", "blob", "snapshots"};
        constexpr std::string_view usage = "usage: ddm-bench [iterations 1-100] [all|uint|layouts|lazy|lists|records|strings|blob|snapshots]";
        if (argc > 1 && std::string_view(argv[1]) == "--help") {
            std::cout << usage << '\n';
            return 0;
        }
        if (argc > 1) {
            const auto input = std::string_view(argv[1]);
            const auto parsed = std::from_chars(input.data(), input.data() + input.size(), iterations);
            check(parsed.ec == std::errc{} && parsed.ptr == input.data() + input.size() &&
                  iterations >= 1 && iterations <= 100, usage);
        }
        check(argc <= 3 && std::ranges::find(suites, suite) != suites.end(), usage);

        std::cout << std::fixed << std::setprecision(3);
        report_environment(suite, iterations);
        std::cout << "# time,dataset,operation,iterations,operations_per_sample,logical_bytes_per_sample,"
                     "median_ms,min_ms,median_ns_per_operation,median_mib_per_second,checksum\n"
                     "# size,dataset,layout,logical_bytes,file_bytes,header_bytes,framing_bytes,logical_to_file_ratio\n"
                     "# skip,dataset,operation,reason\n";
        const Benchmark benchmark(iterations);
        const ScratchDirectory scratch;
        if (suite == "all" || suite == "lazy") {
            benchmark_lazy(benchmark, scratch);
        }
        if (suite == "all" || suite == "uint") {
            benchmark_uint(benchmark, scratch);
        }
        if (suite == "all" || suite == "layouts") {
            std::cout << "# rank,dataset,workload,layout,median_ms,context_peak_bytes,file_bytes\n";
            benchmark_layouts(benchmark);
        }
        if (suite == "all" || suite == "lists") {
            benchmark_lists(benchmark);
        }
        if (suite == "all" || suite == "records") {
            benchmark_records(benchmark);
        }
        if (suite == "all" || suite == "strings") {
            benchmark_strings(benchmark);
        }
        if (suite == "all" || suite == "blob") {
            benchmark_blob(benchmark, scratch);
        }
        if (suite == "all" || suite == "snapshots") {
            benchmark_snapshots(benchmark, scratch);
        }
        report_memory();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "ddm-bench: " << error.what() << '\n';
        return 1;
    }
}
