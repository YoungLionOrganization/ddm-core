// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/document.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <variant>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* input, std::size_t size) {
    ddm::ReadLimits limits;
    limits.max_header_bytes = 4096;
    limits.max_fields = 512;
    limits.max_container_depth = 8;
    limits.max_value_bytes = 4096;

    auto opened = ddm::DocumentReader::open_memory(std::as_bytes(std::span(input, size)), limits);
    if (const auto* reader = std::get_if<ddm::DocumentReader>(&opened)) {
        static_cast<void>(reader->validate_all());
        switch (reader->root_kind()) {
            case ddm::RootKind::fields:
                static_cast<void>(reader->field(1));
                break;
            case ddm::RootKind::list:
                static_cast<void>(reader->at(0));
                static_cast<void>(reader->record_field(0, 1));
                break;
            case ddm::RootKind::sections:
                static_cast<void>(reader->section(1));
                break;
            case ddm::RootKind::mixed:
                static_cast<void>(reader->field(1));
                static_cast<void>(reader->at(0));
                break;
        }
    }
    return 0;
}
