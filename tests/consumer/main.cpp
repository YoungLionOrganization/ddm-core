// SPDX-License-Identifier: GPL-3.0-only

#include <ddm/document.hpp>
#include <ddm/writer.hpp>

int main() {
    const auto result = ddm::encode_standard_fields_v1_1({});
    if (const auto* bytes = std::get_if<std::vector<std::byte>>(&result)) {
        const auto opened = ddm::DocumentReader::open_memory(*bytes);
        if (const auto* reader = std::get_if<ddm::DocumentReader>(&opened)) {
            return reader->validate_all().has_value();
        }
    }
    return 1;
}
