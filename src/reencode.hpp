// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "ddm/binary.hpp"
#include "ddm/writer.hpp"

#include <algorithm>

namespace ddm::detail {

inline bool valid_widths(MetadataWidths widths) {
    for (const auto width : {widths.id, widths.type, widths.length, widths.reference, widths.offset}) {
        if (width == 0 || width > 8) {
            return false;
        }
    }
    return true;
}

inline bool same_widths(const DocumentInfo& info, MetadataWidths widths) {
    return widths.id == info.id_width && widths.type == info.type_width && widths.length == info.length_width &&
           widths.reference == info.ref_width && widths.offset == info.offset_width;
}

// Values must already have been checked by the source reader. The target
// retains the same field IDs and declarations. Rebuild framing in one buffer
// and patch each enclosing length after its children are written.
class ValueReencoder {
public:
    ValueReencoder(const DocumentReader& source, MetadataWidths widths, std::size_t limit,
                   std::size_t max_depth)
        : source_(source), info_(source.info()), widths_(widths), limit_(limit),
          max_depth_(std::min<std::size_t>(max_depth, 256)) {}

    [[nodiscard]] DocumentResult<std::vector<std::byte>> encode(
        ValueType type, std::span<const std::byte> input) {
        try {
            value(type, input, 0);
            return std::move(output_);
        } catch (const DocumentError& error) {
            return error;
        }
    }

private:
    using Code = DocumentErrorCode;

    [[noreturn]] void fail(Code code) const {
        throw DocumentError{code, output_.size(), std::nullopt};
    }

    std::span<std::byte> append(std::size_t size) {
        const auto start = output_.size();
        const auto max_size = std::min(limit_, output_.max_size());
        if (size > max_size - start) {
            fail(Code::resource_limit);
        }
        const auto end = start + size;
        if (end > output_.capacity()) {
            const auto capacity = output_.capacity();
            output_.reserve(std::max(end, capacity + std::min(capacity, max_size - capacity)));
        }
        output_.resize(end);
        return std::span{output_}.subspan(start, size);
    }

    void put(std::size_t width, std::uint64_t number) {
        BinaryWriter writer(append(width));
        if (writer.write_uint_le(width, number) != BinaryError::none) {
            fail(Code::invalid_width);
        }
    }

    std::uint64_t get(BinaryReader& reader, std::size_t width) const {
        std::uint64_t number = 0;
        if (reader.read_uint_le(width, number) != BinaryError::none) {
            fail(Code::truncated_input);
        }
        return number;
    }

    std::span<const std::byte> extent(BinaryReader& reader, std::size_t length_width) const {
        const auto length = get(reader, length_width);
        std::size_t length_size = 0;
        std::span<const std::byte> payload;
        if (narrow_to_size(length, length_size) != BinaryError::none ||
            reader.read_bytes(length_size, payload) != BinaryError::none) {
            fail(Code::truncated_input);
        }
        return payload;
    }

    static bool compound(ValueType type) {
        return type == ValueType::record || type == ValueType::list || type == ValueType::tuple ||
               type == ValueType::set || type == ValueType::map || type == ValueType::union_value;
    }

    void children(ValueType type, std::span<const std::byte> input, std::size_t depth) {
        if (depth >= max_depth_) {
            fail(Code::resource_limit);
        }
        BinaryReader reader(input);
        auto count = std::uint64_t{1};
        if (type != ValueType::union_value) {
            count = get(reader, info_.length_width);
            put(widths_.length, count);
        }
        if (type == ValueType::map) {
            if (count > input.size() / 2 ||
                checked_mul<std::uint64_t>(count, 2, count) != BinaryError::none) {
                fail(Code::invalid_structure);
            }
        }
        for (std::uint64_t i = 0; i < count; ++i) {
            std::uint64_t raw_type;
            if (type == ValueType::record) {
                const auto id = get(reader, info_.id_width);
                const auto* field = source_.field_definition(id);
                if (!field) {
                    fail(Code::invalid_structure);
                }
                put(widths_.id, id);
                raw_type = field->type_id;
            } else {
                raw_type = get(reader, info_.type_width);
                put(widths_.type, raw_type);
            }
            const auto payload = extent(reader, info_.length_width);
            const auto length = output_.size();
            static_cast<void>(append(widths_.length));
            value(as_type(raw_type), payload, depth + 1);
            BinaryWriter patch(std::span{output_}.subspan(length, widths_.length));
            if (patch.write_uint_le(widths_.length, output_.size() - length - widths_.length) != BinaryError::none) {
                fail(Code::invalid_width);
            }
        }
        if (reader.position() != input.size()) {
            fail(Code::invalid_structure);
        }
    }

    ValueType as_type(std::uint64_t number) const {
        if (number > 0xff && !source_.type_definition(number)) {
            fail(Code::unsupported_feature);
        }
        return static_cast<ValueType>(number);
    }

    void value(ValueType type, std::span<const std::byte> input, std::size_t depth) {
        if (const auto* custom = source_.type_definition(static_cast<unsigned>(type))) {
            type = custom->base;
        }
        if (type == ValueType::dynamic) {
            BinaryReader reader(input);
            const auto actual = get(reader, info_.type_width);
            if (actual == static_cast<unsigned>(ValueType::dynamic)) {
                fail(Code::invalid_structure);
            }
            put(widths_.type, actual);
            value(as_type(actual), input.subspan(reader.position()), depth);
        } else if (type == ValueType::decimal) {
            BinaryReader reader(input);
            for (int i = 0; i < 2; ++i) {
                const auto component = extent(reader, info_.length_width);
                put(widths_.length, component.size());
                std::ranges::copy(component, append(component.size()).begin());
            }
            if (reader.position() != input.size()) {
                fail(Code::invalid_structure);
            }
        } else if (compound(type)) {
            children(type, input, depth);
        } else {
            if ((type == ValueType::opaque || type == ValueType::reference) && !same_widths(info_, widths_)) {
                fail(Code::unsupported_feature);
            }
            std::ranges::copy(input, append(input.size()).begin());
        }
    }

    const DocumentReader& source_;
    const DocumentInfo info_;
    MetadataWidths widths_;
    std::size_t limit_;
    std::size_t max_depth_;
    std::vector<std::byte> output_;
};

}  // namespace ddm::detail
