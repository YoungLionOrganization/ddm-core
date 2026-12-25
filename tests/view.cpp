// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/document.hpp"
#include "ddm/writer.hpp"

#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>

namespace {

using namespace ddm;
using B = std::byte;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

std::vector<B> dynamic_document() {
    constexpr std::array encoded{B{3}, B{42}};
    const std::array fields{StandardField{1, "number", ValueType::dynamic, encoded}};
    return std::get<std::vector<B>>(encode_standard_fields_v1_1(fields, {}, MetadataWidths{1, 1, 1, 1, 1}));
}

void shared_and_borrowed_memory() {
    auto buffer = std::make_shared<const std::vector<B>>(dynamic_document());
    const auto* encoded_payload = buffer->data() + buffer->size() - 1;
    const std::weak_ptr<const std::vector<B>> lifetime = buffer;
    {
        auto field = [&] {
            const auto reader = std::get<DocumentReader>(DocumentReader::open_shared_memory(buffer));
            check(!reader.is_mapped(), "shared memory is not a mapping");
            const auto empty = std::get<ByteView>(reader.byte_view(buffer->size(), 0));
            check(empty.bytes().empty(), "allow an empty view at the document end");
            const auto out_of_bounds = reader.byte_view(std::numeric_limits<std::uint64_t>::max(), 1);
            check(std::get<DocumentError>(out_of_bounds).code == DocumentErrorCode::truncated_input,
                  "reject an overflowing range");
            check(!std::get<std::optional<FieldValueView>>(reader.field_view(2)), "missing viewed field");
            return std::get<std::optional<FieldValueView>>(reader.field_view(1)).value();
        }();
        buffer.reset();
        check(!lifetime.expired() && field.type == ValueType::unsigned_integer &&
              field.payload.bytes().data() == encoded_payload && field.payload.bytes().front() == B{42},
              "direct dynamic payload retains the shared input");
        const auto subview = field.payload.subview(0, 1);
        check(subview && subview->bytes().data() == encoded_payload && !field.payload.subview(1, 1),
              "share valid slices and reject an out-of-bounds slice");
        const auto moved = std::move(field.payload);
        check(field.payload.bytes().empty() && moved.bytes().front() == B{42}, "move a view safely");
    }
    check(lifetime.expired(), "release shared input after the last view");

    const auto copied = [] {
        const auto input = dynamic_document();
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(input));
        return std::get<std::optional<FieldValueView>>(reader.field_view(1)).value().payload;
    }();
    check(copied.read_uint_le(0, 1) == 42 && !copied.read_uint_le(0, 2), "copy borrowed bytes and bound reads");

    auto malformed = dynamic_document();
    malformed[malformed.size() - 2] = B{0x1b};
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(malformed));
    const auto result = reader.field_view(1);
    const auto error = std::get<DocumentError>(result);
    check(error.code == DocumentErrorCode::unsupported_feature && error.field_id == 1,
          "preserve field validation and diagnostics for a malformed dynamic value");
}

void window_turnover(const std::filesystem::path& path) {
    const auto doc = dynamic_document();
    {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(doc.data()), static_cast<std::streamsize>(doc.size()));
        out.seekp(65535);
        out.write("ABC", 3);
    }
    auto context = OperationContext::create();
    ReadLimits limits{.context = context};
    limits.mapping_window_bytes = 65536;
    {
        auto reader = std::get<DocumentReader>(DocumentReader::open_mapped(path, limits));
        check(context->usage().retained_bytes <= 65536, "opening retains at most one window");
        const auto old = std::get<ByteView>(reader.byte_view(65535, 1));
        auto next = std::get<ByteView>(reader.byte_view(65536, 2));
        check(old.read_uint_le(0, 1) == 65 && next.read_uint_le(0, 2) == 0x4342,
              "held view survives window turnover");
        auto cross = std::get<ByteView>(reader.byte_view(65535, 2));
        check(cross.read_uint_le(0, 2) == 0x4241, "copy across a window boundary");
    }
    check(context->usage().retained_bytes == 0, "release all windows");
}

void mapped_and_buffered_file(const std::filesystem::path& path) {
    const auto input = dynamic_document();
    const std::array sections{ContainerSection{7, 1, true, input}};
    const auto container = std::get<std::vector<B>>(encode_container(sections));
    {
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(container.data()), static_cast<std::streamsize>(container.size()));
        check(static_cast<bool>(output), "write mapped fixture");
    }

    const auto mapped_payload = [&] {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_mapped(path));
        const auto child = std::get<std::optional<DocumentReader>>(reader.section(7)).value();
        auto field = std::get<std::optional<FieldValueView>>(child.field_view(1)).value();
#ifdef DDM_DISABLE_MMAP
        check(!reader.is_mapped(), "disabled mapping opens bounded file I/O");
#else
        if (reader.is_mapped()) {
            const auto mapped_bytes = std::get<ByteView>(reader.byte_view(0, container.size()));
            check(child.is_mapped() && field.payload.bytes().data() == &mapped_bytes.bytes().back(),
                  "section field points into the parent mapping");
        }
#endif
        check(std::get<DocumentError>(child.byte_view(input.size(), 1)).code == DocumentErrorCode::truncated_input,
              "byte views cannot read beyond a section");
        return field.payload;
    }();
    check(mapped_payload.bytes().front() == B{42}, "retain mapped bytes after parent and child readers are gone");

    const auto buffered_payload = [&] {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_file(path));
        const auto child = std::get<std::optional<DocumentReader>>(reader.section(7)).value();
        return std::get<ByteView>(child.byte_view(input.size() - 1, 1));
    }();
    check(buffered_payload.bytes().front() == B{42}, "retain a buffered range after the reader closes");

    ReadLimits limits;
    limits.max_value_bytes = 1;
    const auto bounded = std::get<DocumentReader>(DocumentReader::open_file(path, limits));
    check(std::get<DocumentError>(bounded.byte_view(0, 2)).code == DocumentErrorCode::resource_limit,
          "bound fallback copies by the configured byte budget");

    constexpr std::uint64_t cap = 65536;
    const auto context = OperationContext::create({.max_live_allocated_bytes = cap});
    const auto file = std::get<DocumentReader>(DocumentReader::open_file(path, {.context = context}));
    const auto baseline = context->usage();
    auto [status, pressure] = OperationContext::AllocationLease::acquire(
        context, cap - baseline.live_allocated_bytes - 2);
    check(status == OperationStatus::ok, "leave room for a two-byte buffered view");
    {
        const auto slice = [&] {
            const auto view = std::get<ByteView>(file.byte_view(0, 2));
            return view.subview(0, 1).value();
        }();
        check(slice.bytes().front() == container.front() &&
                  context->usage().live_allocated_bytes == cap &&
                  context->usage().retained_bytes == baseline.retained_bytes + 2,
              "a one-byte slice pins the entire two-byte copy exactly once");
        const auto extra = file.byte_view(2, 1);
        check(std::holds_alternative<DocumentError>(extra) &&
                  std::get<DocumentError>(extra).code == DocumentErrorCode::resource_limit &&
                  context->usage().retained_bytes == baseline.retained_bytes + 2,
              "failed buffered allocation leaves no retained charge");
    }
    check(context->usage().live_allocated_bytes == cap - 2 &&
              context->usage().retained_bytes == baseline.retained_bytes &&
              std::holds_alternative<ByteView>(file.byte_view(2, 2)),
          "the final slice releases both budgets for reuse");
}

FixedSequenceView fixed(ValueType type, std::span<const std::byte> bytes) {
    const std::array values{RecordValueInput{type, bytes}};
    auto encoded = std::get<std::vector<B>>(encode_sequence(Profile::packed, SequenceLayout::fixed, type,
                                                            values, {1, 1, 1, 1, 1}));
    const auto buffer = std::make_shared<const std::vector<B>>(std::move(encoded));
    const auto reader = std::get<DocumentReader>(DocumentReader::open_shared_memory(buffer));
    auto sequence = std::get<FixedSequenceView>(reader.fixed_sequence_view());
    const auto payload = sequence.payload();
    check(sequence.width() == bytes.size() && sequence.size() == 1 &&
          payload.bytes().data() == buffer->data() + buffer->size() - bytes.size(),
          "fixed sequence views point into the original encoded payload");
    return sequence;
}

void fixed_record_views() {
    const auto retained = [] {
        constexpr std::array three{B{3}, B{0}, B{0}};
        constexpr std::array seven{B{7}, B{0}, B{0}};
        const std::array fields{SchemaFieldInput{7, ValueType::unsigned_integer, three.size()}};
        const std::array first{std::optional{RecordValueInput{ValueType::unsigned_integer, three}}};
        const std::array second{std::optional{RecordValueInput{ValueType::unsigned_integer, seven}}};
        const std::array rows{RecordInput{first}, RecordInput{second}};
        auto bytes = std::get<std::vector<B>>(encode_schema_records(
            {1, 1}, fields, rows, SchemaLayout::inline_fields, {1, 1, 1, 1, 1}));
        auto owner = std::make_shared<const std::vector<B>>(std::move(bytes));
        const auto reader = std::get<DocumentReader>(DocumentReader::open_shared_memory(owner));
        const auto field = std::get<std::optional<FieldValueView>>(reader.fixed_record_field_view(1, 7));
        check(field && field->payload.bytes().data() == owner->data() + owner->size() - three.size(),
              "point directly into the second fixed record");
        check(!std::get<std::optional<FieldValueView>>(reader.fixed_record_field_view(2, 7)) &&
              !std::get<std::optional<FieldValueView>>(reader.fixed_record_field_view(1, 8)),
              "preserve missing record and field results");
        return field->payload;
    }();
    check(retained.read_uint_le(0, 3) == 7, "retain fixed-record storage when readers are destroyed");
}

void fixed_sequences() {
    const auto unsigned_sequence = fixed(ValueType::unsigned_integer, std::array{B{0x56}, B{0x34}, B{0x12}});
    check(unsigned_sequence.unsigned_at(0) == 0x123456 && !unsigned_sequence.unsigned_at(1) &&
          !unsigned_sequence.signed_at(0) && !unsigned_sequence.at(std::numeric_limits<std::size_t>::max()),
          "decode an unaligned three-byte UINT and check bounds and types");
    const auto signed_sequence = fixed(ValueType::integer, std::array{B{0x80}, B{0xff}, B{0xff}});
    check(signed_sequence.signed_at(0) == -128, "sign-extend an unusual INT width");
    std::array<B, 9> wide_bytes{};
    wide_bytes.back() = B{1};
    const auto wide_sequence = fixed(ValueType::unsigned_integer, wide_bytes);
    const auto wide_element = wide_sequence.at(0);
    check(wide_element && wide_element->bytes().back() == B{1} && !wide_sequence.unsigned_at(0),
          "retain widths larger than native integers as bytes");

    const auto binary32 = fixed(ValueType::floating, std::array{B{}, B{}, B{0x20}, B{0xc0}});
    const auto binary64 = fixed(ValueType::floating, std::array{B{}, B{}, B{}, B{}, B{}, B{}, B{4}, B{0xc0}});
    if constexpr (std::endian::native == std::endian::little || std::endian::native == std::endian::big) {
        if constexpr (sizeof(float) == 4 && std::numeric_limits<float>::is_iec559) {
            check(binary32.float32_at(0) == -2.5f && !binary64.float32_at(0), "decode an IEEE binary32 value");
        }
        if constexpr (sizeof(double) == 8 && std::numeric_limits<double>::is_iec559) {
            check(binary64.float64_at(0) == -2.5 && !binary32.float64_at(0), "decode an IEEE binary64 value");
        }
    }
}

}  // namespace

void unsupported_fixed_descriptors() {
    auto values = std::to_array<unsigned char>({
        0x44, 0x44, 0x4d, 0, 1, 0, 3, 0, 1, 1, 1, 1, 1, 1, 17, 0,
        0, 2, 1, 4, 4, 0, 0, 0x80, 0x3f,
    });
    for (const auto type : std::to_array<unsigned char>({4, 7, 8, 9, 0x10, 0x1b, 0xff})) {
        values[19] = type;
        const auto bytes = std::as_bytes(std::span{values});
        const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
        const auto view = reader.fixed_sequence_view();
        check(std::holds_alternative<DocumentError>(view) &&
                  std::get<DocumentError>(view).code == DocumentErrorCode::unsupported_feature,
              "a legacy typed view requires an admitted type");
        check(std::get<ByteView>(reader.byte_view(21, 4)).size() == 4,
              "legacy raw range remains accessible");
    }
    values[5] = 1;
    const auto reader = std::get<DocumentReader>(DocumentReader::open_memory(std::as_bytes(std::span{values})));
    check(std::holds_alternative<DocumentError>(reader.fixed_sequence_view()),
          "a 1.1 typed view also rejects an unregistered type");
}

int main(int argc, char** argv) {
    unsupported_fixed_descriptors();
    check(argc == 2, "supply the fixture path");
    shared_and_borrowed_memory();
    window_turnover(argv[1]);
    mapped_and_buffered_file(argv[1]);
    fixed_sequences();
    fixed_record_views();
}
