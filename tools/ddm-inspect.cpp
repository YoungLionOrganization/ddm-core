// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/compression.hpp"
#include "ddm/document.hpp"
#include "ddm/binary.hpp"
#include "ddm/revisions.hpp"
#include "ddm/storage.hpp"
#include "ddm/writer.hpp"

#include <array>
#include <charconv>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string_view>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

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
        case durability_uncertain: return "durability_uncertain";
        case constraint_violation: return "constraint_violation";
        case destination_exists: return "destination_exists";
        case integrity_failure: return "integrity_failure";
        case resource_limit: return "resource_limit";
        case cancelled: return "cancelled";
        case conflict: return "conflict";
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

void help(std::ostream& stream) {
    stream << "Usage: ddm-inspect validate FILE [--full] | analyze FILE [--json] | inspect FILE\n"
              "       ddm-inspect field FILE ID | element FILE INDEX | record FILE INDEX ID [--resolved]\n"
              "       ddm-inspect nested-field FILE PARENT_ID ID | element-field FILE INDEX ID\n"
              "       ddm-inspect blob-range FILE OFFSET LENGTH | blob-extract FILE OFFSET LENGTH\n"
              "       ddm-inspect convert FILE OUTPUT | repack FILE OUTPUT PROFILE LAYOUT\n"
              "       ddm-inspect reencode-widths FILE OUTPUT ID TYPE LENGTH REF OFFSET\n"
              "       ddm-inspect optimize FILE OUTPUT | optimize FILE --dry-run | optimize FILE --explain\n"
              "       ddm-inspect snapshot FILE OUTPUT | delta-create BASE REVISED OUTPUT [--stream]\n"
              "       ddm-inspect delta-apply BASE DELTA OUTPUT | delta-compact BASE OUTPUT DELTA...\n"
              "       ddm-inspect --help | version | providers\n";
}

int usage() {
    help(std::cerr);
    return 2;
}

std::optional<std::uint64_t> identifier(std::string_view argument) {
    if (argument.empty()) {
        return std::nullopt;
    }
    std::uint64_t id = 0;
    const auto* end = argument.data() + argument.size();
    const auto [ptr, error] = std::from_chars(argument.data(), end, id);
    if (error != std::errc{} || ptr != end) {
        return std::nullopt;
    }
    return id;
}

void print_value(ddm::ValueType type, std::span<const std::byte> bytes) {
    const auto id = static_cast<unsigned>(type);
    if (id >= 0x100 && id <= 0xffff) {
        std::cout << "CUSTOM[" << id << ']';
    } else {
        std::cout << type_name(type);
    }
    std::cout << ' ' << bytes.size() << " bytes";
    for (const auto byte : bytes) {
        std::cout << ' ' << std::hex << std::setw(2) << std::setfill('0')
                  << std::to_integer<unsigned>(byte);
    }
    std::cout << '\n';
}

int nested_field(const ddm::DocumentReader& reader, bool list, std::uint64_t parent, std::uint64_t id) {
    if (reader.root_kind() == ddm::RootKind::mixed) {
        const auto opened = reader.section(list ? 1 : 0);
        if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) {
            return report(*error);
        }
        return nested_field(std::get<std::optional<ddm::DocumentReader>>(opened).value(), list, parent, id);
    }
    const auto root = list ? reader.at(parent) : reader.field(parent);
    if (const auto* error = std::get_if<ddm::DocumentError>(&root)) {
        return report(*error);
    }
    const auto& value = std::get<std::optional<ddm::FieldValue>>(root);
    if (value) {
        const auto result = reader.nested_field(*value, id);
        if (const auto* error = std::get_if<ddm::DocumentError>(&result)) {
            return report(*error);
        }
        if (const auto& child = std::get<std::optional<ddm::FieldValue>>(result)) {
            print_value(child->type, child->bytes);
            return 0;
        }
    }
    std::cerr << "Missing nested field " << id << '\n';
    return 3;
}

void analyze_json(const ddm::DocumentReader& reader, std::string_view profile, std::string_view root) {
    const auto info = reader.info();
    const auto version = reader.version();
    std::cout << "{\"version\":{\"major\":" << unsigned(version.major)
              << ",\"minor\":" << unsigned(version.minor) << "},\"profile\":\"" << profile
              << "\",\"root\":\"" << root << "\",\"file_bytes\":" << info.file_bytes
              << ",\"header_bytes\":" << info.header_bytes
              << ",\"body_bytes\":" << info.file_bytes - info.header_bytes
              << ",\"entry_count\":" << info.entry_count
              << ",\"metadata_widths\":{\"id\":" << info.id_width
              << ",\"type\":" << info.type_width << ",\"length\":" << info.length_width
              << ",\"reference\":" << info.ref_width << ",\"offset\":" << info.offset_width << '}';
    if (const auto schema = reader.schema_info()) {
        std::cout << ",\"schema\":{\"id\":" << schema->id
                  << ",\"revision\":" << schema->revision << '}';
    }
    if (const auto registry = reader.type_registry()) {
        std::cout << ",\"type_registry\":{\"revision\":" << registry->revision
                  << ",\"definition_count\":" << reader.type_definitions().size() << '}';
    }
    if (const auto size = reader.blob_size()) {
        std::cout << ",\"logical_blob_bytes\":" << *size;
    }
    if (const auto delta = reader.delta_info()) {
        std::cout << ",\"delta\":{\"base_bytes\":" << delta->base_bytes
                  << ",\"target_bytes\":" << delta->target_bytes << '}';
    }
    std::cout << ",\"optional_feature_count\":" << reader.features().size() << "}\n";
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
        {"bit-packed", ddm::SequenceLayout::bit_packed}, {"dictionary", ddm::SequenceLayout::dictionary},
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

ddm::DocumentResult<std::vector<std::uint64_t>> read_uint_list(const char* path) {
    const auto opened = ddm::DocumentReader::open_file(path);
    if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) {
        return *error;
    }
    const auto& reader = std::get<ddm::DocumentReader>(opened);
    if (!reader.features().empty()) {
        return ddm::DocumentError{ddm::DocumentErrorCode::unsupported_feature, 0, std::nullopt};
    }
    const auto info = reader.info();
    if (info.root != ddm::RootKind::list ||
        (info.profile != ddm::Profile::packed && info.profile != ddm::Profile::standard) ||
        (info.entry_count == 0 && reader.list_element_type() != ddm::ValueType::unsigned_integer)) {
        return ddm::DocumentError{ddm::DocumentErrorCode::unsupported_feature, 0, std::nullopt};
    }
    // Logical traversal cannot see unused dictionary entries.
    if (info.profile == ddm::Profile::packed) {
        if (const auto error = reader.validate_all()) return *error;
    }
    std::vector<std::uint64_t> integers;
    integers.reserve(static_cast<std::size_t>(info.entry_count));
    bool supported = true;
    const auto error = reader.visit_list([&](std::uint64_t, const ddm::FieldValue& item) {
        std::uint64_t value = 0;
        if (item.type != ddm::ValueType::unsigned_integer ||
            ddm::narrow_uint_le(item.bytes, value) != ddm::BinaryError::none) {
            supported = false;
            return false;
        }
        integers.push_back(value);
        return true;
    });
    if (error) return *error;
    if (!supported) {
        return ddm::DocumentError{ddm::DocumentErrorCode::unsupported_feature, 0, std::nullopt};
    }
    return integers;
}

ddm::DocumentResult<ddm::PackedUIntPlan> optimize_uint_file(const char* path, const char* target) {
    const auto option = std::string_view(target);
    if (option == "--dry-run" || option == "--explain") {
        const auto opened = ddm::DocumentReader::open_file(path);
        if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) return *error;
        return ddm::plan_packed_uint_list(std::get<ddm::DocumentReader>(opened));
    }
    const auto input = read_uint_list(path);
    if (const auto* failure = std::get_if<ddm::DocumentError>(&input)) return *failure;
    const auto& integers = std::get<std::vector<std::uint64_t>>(input);
    const auto result = ddm::encode_packed_uint(integers);
    if (const auto* failure = std::get_if<ddm::DocumentError>(&result)) return *failure;
    const auto& optimized = std::get<ddm::EncodedPackedUInt>(result);
    if (const auto failure = ddm::publish_document(target, optimized.bytes)) return *failure;
    return optimized.plan;
}

std::string_view layout_name(ddm::PackedUIntLayout layout) {
    switch (layout) {
        case ddm::PackedUIntLayout::variable: return "variable";
        case ddm::PackedUIntLayout::fixed: return "fixed";
        case ddm::PackedUIntLayout::run_length: return "rle";
        case ddm::PackedUIntLayout::bit_packed: return "bit-packed";
    }
    return "unknown";
}

int optimize(const char* source, const char* target) {
    const auto result = optimize_uint_file(source, target);
    if (const auto* error = std::get_if<ddm::DocumentError>(&result)) {
        return report(*error);
    }
    const auto& plan = std::get<ddm::PackedUIntPlan>(result);
    std::cout << "Selected layout: " << layout_name(plan.layout) << '\n'
              << "Fixed bytes: " << plan.fixed_bytes << '\n'
              << "RLE bytes: " << plan.run_length_bytes << '\n'
              << "Bit-packed bytes: " << plan.bit_packed_bytes << '\n'
              << "Variable bytes: " << plan.variable_bytes << '\n'
              << "Encoded bytes: " << plan.selected_bytes() << '\n';
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "providers") {
        std::cout << std::boolalpha
                  << "{\"openssl\":" << ddm::aes_gcm_available()
                  << ",\"zstd\":" << ddm::zstd_available()
                  << ",\"lz4\":" << ddm::lz4_available()
                  << ",\"deflate\":" << ddm::deflate_available() << "}\n";
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        help(std::cout);
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "version") {
        std::cout << "ddm-inspect supports DDM formats 1.0 and 1.1\n";
        return 0;
    }
    const auto command = argc >= 2 ? std::string_view(argv[1]) : std::string_view{};
    if (argc == 4 && command == "snapshot") {
        if (const auto error = ddm::copy_snapshot_file(argv[2], argv[3])) {
            return report(*error);
        }
        std::cout << "Wrote validated snapshot\n";
        return 0;
    }
    if (argc == 6 && command == "delta-create" && std::string_view(argv[5]) == "--stream") {
        if (const auto error = ddm::create_delta_file_streaming(argv[2], argv[3], argv[4])) {
            return report(*error);
        }
        std::cout << "Wrote DeltaDDM\n";
        return 0;
    }
    if (argc == 5 && (command == "delta-create" || command == "delta-apply")) {
        const auto error = command == "delta-create"
            ? ddm::create_delta_file(argv[2], argv[3], argv[4])
            : ddm::apply_delta_file(argv[2], argv[3], argv[4]);
        if (error) {
            return report(*error);
        }
        std::cout << (command == "delta-create" ? "Wrote DeltaDDM\n" : "Wrote reconstructed document\n");
        return 0;
    }
    if (argc >= 5 && command == "delta-compact") {
        constexpr int max_chain_length = 64;
        if (argc - 4 > max_chain_length) {
            return report(ddm::DocumentError{ddm::DocumentErrorCode::resource_limit, 0, std::nullopt});
        }
        std::vector<std::filesystem::path> chain;
        chain.reserve(static_cast<std::size_t>(argc - 4));
        for (int i = 4; i < argc; ++i) {
            chain.emplace_back(argv[i]);
        }
        if (const auto error = ddm::compact_delta_chain(argv[2], chain, argv[3], max_chain_length)) {
            return report(*error);
        }
        std::cout << "Wrote compacted snapshot\n";
        return 0;
    }
    if (argc == 4 && command == "optimize") {
        return optimize(argv[2], argv[3]);
    }
    if (argc == 6 && std::string_view(argv[1]) == "repack") {
        return repack(argv[2], argv[3], argv[4], argv[5]);
    }
    if (argc == 9 && command == "reencode-widths") {
        std::array<std::size_t, 5> widths{};
        for (std::size_t i = 0; i < widths.size(); ++i) {
            const auto number = identifier(argv[4 + i]);
            if (!number || *number == 0 || *number > 8) {
                return usage();
            }
            widths[i] = static_cast<std::size_t>(*number);
        }
        if (const auto error = ddm::reencode_standard_file(
            argv[2], argv[3], {widths[0], widths[1], widths[2], widths[3], widths[4]})) {
            return report(*error);
        }
        std::cout << "Wrote StandardDDM with requested metadata widths\n";
        return 0;
    }
    if (argc == 4 && std::string_view(argv[1]) == "convert") {
        if (const auto error = ddm::upgrade_document_file(argv[2], argv[3])) {
            return report(*error);
        }
        std::cout << "Wrote DDM 1.1 document\n";
        return 0;
    }
    const bool validate = command == "validate" &&
        (argc == 3 || (argc == 4 && std::string_view(argv[3]) == "--full"));
    const bool json = argc == 4 && command == "analyze" && std::string_view(argv[3]) == "--json";
    const bool analyze = (argc == 3 && (command == "analyze" || command == "inspect")) || json;
    const bool field = argc == 4 && command == "field";
    const bool element = argc == 4 && command == "element";
    const bool resolved = argc == 6 && command == "record" && std::string_view(argv[5]) == "--resolved";
    const bool record = (argc == 5 && command == "record") || resolved;
    const bool blob_range = argc == 5 && (command == "blob-range" || command == "blob-extract");
    const bool nested = argc == 5 && (command == "nested-field" || command == "element-field");
    if (!validate && !analyze && !field && !element && !record && !blob_range && !nested) {
        return usage();
    }

    const auto id = (field || element || record || blob_range || nested)
        ? identifier(argv[3]) : std::optional<std::uint64_t>{0};
    const auto argument = (record || blob_range || nested) ? identifier(argv[4]) : std::optional<std::uint64_t>{0};
    if (!id || !argument) {
        return usage();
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
        if (json) {
            analyze_json(reader, profile, root);
            return 0;
        }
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

    if (nested) {
        return nested_field(reader, command == "element-field", *id, *argument);
    }
    if (blob_range) {
        if (command == "blob-extract") {
#ifdef _WIN32
            if (_setmode(_fileno(stdout), _O_BINARY) == -1) {
                return report(ddm::DocumentError{ddm::DocumentErrorCode::io_error, *id, std::nullopt});
            }
#endif
            if (const auto error = reader.stream_blob_range(*id, *argument, std::cout)) {
                return report(*error);
            }
            if (!std::cout.flush()) {
                return report(ddm::DocumentError{ddm::DocumentErrorCode::io_error, *id + *argument, std::nullopt});
            }
            return 0;
        }
        if (*argument > std::numeric_limits<std::size_t>::max()) {
            return report(ddm::DocumentError{ddm::DocumentErrorCode::resource_limit, *id, std::nullopt});
        }
        const auto result = reader.blob_range(*id, static_cast<std::size_t>(*argument));
        if (const auto* error = std::get_if<ddm::DocumentError>(&result)) {
            return report(*error);
        }
        print_value(ddm::ValueType::bytes, std::get<std::vector<std::byte>>(result));
        return 0;
    }

    const auto result = field ? reader.field(*id) : element ? reader.at(*id)
        : resolved ? reader.resolved_record_field(*id, *argument) : reader.record_field(*id, *argument);
    if (const auto* error = std::get_if<ddm::DocumentError>(&result)) {
        return report(*error);
    }
    const auto& value = std::get<std::optional<ddm::FieldValue>>(result);
    if (!value) {
        std::cerr << (field ? "Missing field " : record ? "Missing record field " : "Missing element ")
                  << (record ? *argument : *id) << '\n';
        return 3;
    }
    print_value(value->type, value->bytes);
}
