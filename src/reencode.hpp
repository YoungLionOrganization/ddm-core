// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/binary.hpp"
#include "ddm/writer.hpp"
#include "error_boundary.hpp"
#include "section_remap.hpp"
#include "header.hpp"

#include <algorithm>
#include <unordered_map>

namespace ddm::detail {

// Values must already have been checked by the source reader. The target
// retains the same field IDs and declarations. Rebuild framing in one buffer
// and patch each enclosing length after its children are written.
class ValueReencoder {
public:
    ValueReencoder(const DocumentReader& source, MetadataWidths widths, std::size_t limit,
                   std::size_t max_depth, std::shared_ptr<OperationContext> context = {},
                   Renames changes = {})
        : source_(source), info_(source.info()), widths_(widths), limit_(limit),
          max_depth_(std::min<std::size_t>(max_depth, 256)), context_(std::move(context)), changes_(changes) {}

    [[nodiscard]] DocumentResult<std::vector<std::byte>> encode(
        ValueType type, std::span<const std::byte> input) {
        return encode_raw(static_cast<std::uint64_t>(type), input);
    }

    [[nodiscard]] DocumentResult<std::vector<std::byte>> encode_raw(
        std::uint64_t raw_type, std::span<const std::byte> input,
        std::span<const std::uint64_t> replace_path = {},
        std::span<const std::byte> replacement_payload = {},
        const std::unordered_map<std::uint64_t, std::uint64_t>* field_types = nullptr) {
        return translate_document_result([&]() -> DocumentResult<std::vector<std::byte>> {
            context_checkpoint(context_);
            if (context_) {
                auto [status, acquired] = OperationContext::AllocationLease::acquire(context_, 0);
                require_status(status);
                alloc_lease_ = std::move(acquired);
            }
            output_.clear();
            replacement_payload_ = replacement_payload;
            field_types_ = field_types;
            value(raw_type, input, 0, replace_path);
            alloc_lease_.release();
            return std::move(output_);
        });
    }

private:
    using Code = DocumentErrorCode;

    [[noreturn]] void fail(Code code, std::optional<std::uint64_t> field_id = std::nullopt) const {
        throw DocumentError{code, output_.size(), field_id};
    }

    std::span<std::byte> append(std::size_t size) {
        context_checkpoint(context_, output_.size());
        const auto start = output_.size();
        const auto max_size = std::min(limit_, output_.max_size());
        if (size > max_size - start) {
            fail(Code::resource_limit);
        }
        if (context_) {
            require_status(alloc_lease_.add(size), output_.size());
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

    std::uint64_t resolve_member_type(std::uint64_t id) const {
        if (field_types_) {
            const auto it = field_types_->find(id);
            if (it != field_types_->end()) {
                return it->second;
            }
        }
        const auto* field = source_.field_definition(id);
        if (!field) {
            fail(Code::invalid_structure, id);
        }
        return field->type_id;
    }

    void children(ValueType type, std::span<const std::byte> input, std::size_t depth,
                  std::span<const std::uint64_t> replace_path) {
        context_checkpoint(context_, output_.size());
        if (depth >= max_depth_) {
            fail(Code::resource_limit);
        }
        if (!replace_path.empty() && type != ValueType::record) {
            fail(Code::invalid_structure, replace_path.front());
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
        bool replaced_member = false;
        for (std::uint64_t i = 0; i < count; ++i) {
            context_checkpoint(context_, output_.size());
            std::uint64_t child_id = 0;
            std::uint64_t raw_type = 0;
            if (type == ValueType::record) {
                child_id = get(reader, info_.id_width);
                put(widths_.id, child_id);
                raw_type = resolve_member_type(child_id);
            } else {
                raw_type = get(reader, info_.type_width);
                put(widths_.type, raw_type);
            }
            const auto payload = extent(reader, info_.length_width);
            std::span<const std::uint64_t> sub_path{};
            auto target_payload = payload;
            if (type == ValueType::record && !replace_path.empty() && child_id == replace_path.front()) {
                replaced_member = true;
                if (replace_path.size() == 1) {
                    target_payload = replacement_payload_;
                } else {
                    sub_path = replace_path.subspan(1);
                }
            }
            const auto length = output_.size();
            static_cast<void>(append(widths_.length));
            value(raw_type, target_payload, depth + 1, sub_path);
            BinaryWriter patch(std::span{output_}.subspan(length, widths_.length));
            if (patch.write_uint_le(widths_.length, output_.size() - length - widths_.length) != BinaryError::none) {
                fail(Code::invalid_width);
            }
        }
        if (reader.position() != input.size()) {
            fail(Code::invalid_structure);
        }
        if (type == ValueType::record && !replace_path.empty() && !replaced_member) {
            fail(Code::invalid_structure, replace_path.front());
        }
    }

    ValueType resolve_type(std::uint64_t raw_type) const {
        if (const auto* custom = source_.type_definition(raw_type)) {
            return custom->base;
        }
        if (raw_type > 0xff) {
            fail(Code::unsupported_feature);
        }
        return static_cast<ValueType>(raw_type);
    }

    void value(std::uint64_t raw_type, std::span<const std::byte> input, std::size_t depth,
               std::span<const std::uint64_t> replace_path) {
        context_checkpoint(context_, output_.size());
        if (context_) {
            require_status(context_->check_recursion(depth), output_.size());
            require_status(context_->charge_work(1), output_.size());
        }
        const auto type = resolve_type(raw_type);
        if (type == ValueType::dynamic) {
            BinaryReader reader(input);
            const auto actual = get(reader, info_.type_width);
            if (actual == static_cast<unsigned>(ValueType::dynamic)) {
                fail(Code::invalid_structure);
            }
            put(widths_.type, actual);
            value(actual, input.subspan(reader.position()), depth, replace_path);
        } else if (type == ValueType::decimal) {
            if (!replace_path.empty()) {
                fail(Code::invalid_structure, replace_path.front());
            }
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
            children(type, input, depth, replace_path);
        } else {
            if (!replace_path.empty()) {
                fail(Code::invalid_structure, replace_path.front());
            }
            if (type == ValueType::reference) {
                if (input.size() != info_.ref_width) {
                    fail(Code::invalid_structure);
                }
                BinaryReader reader(input);
                const auto ref_id = get(reader, info_.ref_width);
                if (context_ && !changes_.empty()) require_status(context_->charge_reference());
                put(widths_.reference, renamed(changes_, ref_id));
                return;
            }
            if (type == ValueType::opaque && (!changes_.empty() || !same_widths(info_, widths_))) {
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
    std::shared_ptr<OperationContext> context_;
    Renames changes_;
    OperationContext::AllocationLease alloc_lease_;
    std::vector<std::byte> output_;
    std::span<const std::byte> replacement_payload_{};
    const std::unordered_map<std::uint64_t, std::uint64_t>* field_types_ = nullptr;
};

}  // namespace ddm::detail
