// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/document.hpp>
#include <ddm/writer.hpp>
#include <ddm/numeric.hpp>

int main() {
    const auto nan = ddm::FloatValue::from_binary32_bits(0xff800001);
    const auto payload = std::get<ddm::FieldValue>(ddm::encode_float(nan));
    const ddm::StandardField field{1, "f", payload.type, payload.bytes};
    const auto file = std::get<std::vector<std::byte>>(
        ddm::encode_standard_fields_v1_1(std::span{&field, 1}));
    const auto document = std::get<ddm::DocumentReader>(ddm::DocumentReader::open_memory(file));
    const auto stored = std::get<std::optional<ddm::FieldValue>>(document.field(1));
    if (!stored || document.validate_all()) {
        return 1;
    }
    const auto decoded = std::get<ddm::FloatValue>(ddm::decode_float(*stored));
    if (decoded.width() != 4 || decoded.bits() != nan.bits() ||
        decoded.classify() != ddm::FloatClass::signaling_nan) {
        return 1;
    }

    const auto result = ddm::encode_standard_fields_v1_1({});
    if (const auto* bytes = std::get_if<std::vector<std::byte>>(&result)) {
        const auto opened = ddm::DocumentReader::open_memory(*bytes);
        if (const auto* reader = std::get_if<ddm::DocumentReader>(&opened)) {
            return reader->validate_all().has_value();
        }
    }
    return 1;
}
