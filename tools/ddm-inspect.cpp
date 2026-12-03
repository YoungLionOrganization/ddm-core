// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/document.hpp"
#include "ddm/storage.hpp"
#include "ddm/writer.hpp"

#include <charconv>
#include <iomanip>
#include <iostream>
#include <string_view>

namespace {

std::string_view error_name(ddm::DocumentErrorCode code) {
    using enum ddm::DocumentErrorCode;
    switch (code) {
        case io_error: return "io_error";
        case truncated_input: return "truncated_input";
        case invalid_magic: return "invalid_magic";
        case invalid_width: return "invalid_width";
        case unsupported_feature: return "unsupported_feature";
        case invalid_structure: return "invalid_structure";
        case invalid_utf8: return "invalid_utf8";
        case provider_unavailable: return "provider_unavailable";
        case key_unavailable: return "key_unavailable";
        case destination_exists: return "destination_exists";
        case integrity_failure: return "integrity_failure";
        case resource_limit: return "resource_limit";
    }
    return "unknown_error";
}

std::string_view type_name(ddm::ValueType type) {
    switch (type) {
        case ddm::ValueType::floating: return "FLOAT";
        case ddm::ValueType::decimal: return "DECIMAL";
        case ddm::ValueType::timestamp: return "TIMESTAMP";
        case ddm::ValueType::duration: return "DURATION";
        case ddm::ValueType::opaque: return "OPAQUE";
        case ddm::ValueType::dynamic: return "DYNAMIC";
        case ddm::ValueType::map: return "MAP";
        case ddm::ValueType::set: return "SET";
        case ddm::ValueType::record: return "RECORD";
        case ddm::ValueType::list: return "LIST";
        case ddm::ValueType::tuple: return "TUPLE";
        case ddm::ValueType::union_value: return "UNION";
        case ddm::ValueType::reference: return "REFERENCE";
        case ddm::ValueType::null: return "NULL";
        case ddm::ValueType::boolean: return "BOOL";
        case ddm::ValueType::integer: return "INT";
        case ddm::ValueType::unsigned_integer: return "UINT";
        case ddm::ValueType::string: return "STRING";
        case ddm::ValueType::bytes: return "BYTES";
    }
    return "UNKNOWN";
}

int report(const ddm::DocumentError& error) {
    std::cerr << error_name(error.code) << " at byte " << error.offset;
    if (error.field_id) {
        std::cerr << " in field " << *error.field_id;
    }
    std::cerr << '\n';
    return 1;
}

int usage() {
    std::cerr << "Usage: ddm-inspect validate FILE | ddm-inspect analyze FILE | ddm-inspect field FILE ID | ddm-inspect element FILE INDEX | ddm-inspect convert FILE OUTPUT\n"
                 "       ddm-inspect repack FILE OUTPUT PROFILE LAYOUT\n";
    return 2;
}

int repack(const char* source, const char* target, std::string_view profile, std::string_view layout) {
    ddm::Profile selected;
    if (profile == "standard") {
        selected = ddm::Profile::standard;
    } else if (profile == "packed") {
        selected = ddm::Profile::packed;
    } else {
        return usage();
    }
    static constexpr std::pair<std::string_view, ddm::SequenceLayout> layouts[]{
        {"heterogeneous", ddm::SequenceLayout::heterogeneous}, {"variable", ddm::SequenceLayout::variable},
        {"fixed", ddm::SequenceLayout::fixed}, {"adaptive", ddm::SequenceLayout::adaptive},
        {"offsets", ddm::SequenceLayout::offsets}, {"rle", ddm::SequenceLayout::run_length},
        {"dictionary", ddm::SequenceLayout::dictionary},
    };
    std::optional<ddm::SequenceLayout> mode;
    for (const auto& [name, value] : layouts) {
        if (name == layout) {
            mode = value;
        }
    }
    if (!mode) {
        return usage();
    }
    auto output = [&]() -> ddm::DocumentResult<std::vector<std::byte>> {
        const auto opened = ddm::DocumentReader::open_file(source);
        if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) {
            return *error;
        }
        return ddm::repack_sequence(std::get<ddm::DocumentReader>(opened), selected, *mode);
    }();
    if (const auto* error = std::get_if<ddm::DocumentError>(&output)) {
        return report(*error);
    }
    if (const auto error = ddm::publish_document(target, std::get<std::vector<std::byte>>(output))) {
        return report(*error);
    }
    std::cout << "Wrote repacked DDM 1.1 sequence\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 6 && std::string_view(argv[1]) == "repack") {
        return repack(argv[2], argv[3], argv[4], argv[5]);
    }
    if (argc == 4 && std::string_view(argv[1]) == "convert") {
        if (const auto error = ddm::upgrade_document_file(argv[2], argv[3])) {
            return report(*error);
        }
        std::cout << "Wrote DDM 1.1 document\n";
        return 0;
    }
    const bool validate = argc == 3 && std::string_view(argv[1]) == "validate";
    const bool analyze = argc == 3 && std::string_view(argv[1]) == "analyze";
    const bool field = argc == 4 && std::string_view(argv[1]) == "field";
    const bool element = argc == 4 && std::string_view(argv[1]) == "element";
    if (!validate && !analyze && !field && !element) {
        return usage();
    }

    std::uint64_t id = 0;
    if (field || element) {
        const std::string_view argument(argv[3]);
        const auto end = argument.data() + argument.size();
        const auto [ptr, error] = std::from_chars(argument.data(), end, id);
        if (error != std::errc{} || ptr != end) {
            return usage();
        }
    }

    const auto opened = ddm::DocumentReader::open_file(argv[2]);
    if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) {
        return report(*error);
    }
    const auto& reader = std::get<ddm::DocumentReader>(opened);
    if (validate || analyze) {
        const auto root = reader.root_kind() == ddm::RootKind::sections ? "section"
            : reader.root_kind() == ddm::RootKind::mixed ? "mixed"
            : reader.root_kind() == ddm::RootKind::list ? "list" : "field";
        const auto profile = reader.profile() == ddm::Profile::container ? "ContainerDDM"
            : reader.profile() == ddm::Profile::delta ? "DeltaDDM"
            : reader.profile() == ddm::Profile::blob ? "BlobDDM"
            : reader.profile() == ddm::Profile::packed ? "PackedDDM"
            : reader.profile() == ddm::Profile::schema ? "SchemaDDM" : "StandardDDM";
        if (analyze) {
            const auto info = reader.info();
            const auto version = reader.version();
            std::cout << "Version: " << unsigned(version.major) << '.' << unsigned(version.minor) << '\n'
                      << "Profile: " << profile << '\n'
                      << "Root: " << root << '\n'
                      << "File bytes: " << info.file_bytes << '\n'
                      << "Header bytes: " << info.header_bytes << '\n'
                      << "Body bytes: " << info.file_bytes - info.header_bytes << '\n'
                      << "Root entries: " << info.entry_count << '\n'
                      << "Metadata widths (ID/TYPE/LENGTH/REF/OFFSET): "
                      << info.id_width << '/' << info.type_width << '/' << info.length_width
                      << '/' << info.ref_width << '/' << info.offset_width << '\n';
            return 0;
        }
        if (const auto error = reader.validate_all()) {
            return report(*error);
        }
        std::cout << "Valid " << profile << ' ' << root << " root\n";
        return 0;
    }

    const auto result = field ? reader.field(id) : reader.at(id);
    if (const auto* error = std::get_if<ddm::DocumentError>(&result)) {
        return report(*error);
    }
    const auto& value = std::get<std::optional<ddm::FieldValue>>(result);
    if (!value) {
        std::cerr << (field ? "Missing field " : "Missing element ") << id << '\n';
        return 3;
    }
    std::cout << type_name(value->type) << ' ' << value->bytes.size() << " bytes";
    for (const auto byte : value->bytes) {
        std::cout << ' ' << std::hex << std::setw(2) << std::setfill('0')
                  << std::to_integer<unsigned>(byte);
    }
    std::cout << '\n';
}
