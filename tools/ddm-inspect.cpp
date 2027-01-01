// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/compression.hpp"
#include "ddm/document.hpp"
#include "ddm/binary.hpp"
#include "ddm/revisions.hpp"
#include "ddm/schema.hpp"
#include "ddm/storage.hpp"
#include "ddm/writer.hpp"

#include <algorithm>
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
              "       ddm-inspect map FILE (--field ID | --element INDEX) [--at INDEX | --key TYPE HEX]\n"
              "       ddm-inspect registry FILE [--field ID | --name NAME | --type LOCAL_ID]\n"
              "       ddm-inspect sections FILE [--id ID | --dependencies [--max-references N]]\n"
              "       ddm-inspect schema FILE [--row INDEX | --growth MAX_CAPACITY MAX_ADDED_SLOT_BYTES]\n"
              "       ddm-inspect schema-batch DIR SCHEMA REVISION FIRST COUNT [--hex] [--max-bytes N]\n"
              "                   --block FILE LAYOUT PHYSICAL_REVISION [--block FILE LAYOUT PHYSICAL_REVISION ...]\n"
              "       ddm-inspect schema-catalog DIR list SCHEMA REVISION [--max-entries N]\n"
              "       ddm-inspect schema-catalog DIR match FILE [--max-entries N]\n"
              "       ddm-inspect schema-catalog DIR show SCHEMA REVISION LAYOUT PHYSICAL_REVISION\n"
              "       ddm-inspect schema-catalog DIR show SCHEMA REVISION LAYOUT latest [--max-entries N]\n"
              "       ddm-inspect schema-migrate INPUT CATALOG SCHEMA REVISION LAYOUT LAYOUT_REVISION\n"
              "                   (--dry-run | --output NEW_FILE) [--max-bytes N]\n"
              "       ddm-inspect field FILE ID | element FILE INDEX | record FILE INDEX ID [--resolved]\n"
              "       ddm-inspect nested-field FILE PARENT_ID ID | element-field FILE INDEX ID\n"
              "       ddm-inspect blob-range FILE OFFSET LENGTH | blob-extract FILE OFFSET LENGTH\n"
              "       ddm-inspect blob-splice INPUT (--bytes | --chunks) FIRST REMOVE (--insert FILE | --delete)\n"
              "                   --output NEW_FILE [--chunk-bytes N] [--max-bytes N]\n"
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

auto inspection_context() {
    return ddm::OperationContext::create({
        .max_input_bytes = 1ULL << 30,
        .max_live_allocated_bytes = 256ULL << 20,
        .max_work = 256ULL << 20,
    });
}

constexpr std::string_view hex_digits = "0123456789abcdef";

void print_json_string(std::string_view value) {
    // Registry names are validated UTF-8 and may include embedded zeroes.
    std::cout << '"';
    for (const char ch : value) {
        const auto byte = static_cast<unsigned char>(ch);
        if (byte < 0x20) {
            std::cout << "\\u00" << hex_digits[byte >> 4] << hex_digits[byte & 15];
        } else {
            if (ch == '"' || ch == '\\') std::cout << '\\';
            std::cout << ch;
        }
    }
    std::cout << '"';
}

void print_json_hex(std::span<const std::byte> bytes) {
    std::cout << '"';
    for (const auto byte : bytes) {
        const auto value = std::to_integer<unsigned>(byte);
        std::cout << hex_digits[value >> 4] << hex_digits[value & 15];
    }
    std::cout << '"';
}

void print_declaration(const ddm::DocumentReader& reader, const ddm::FieldRegistryEntry& field) {
    const auto label = reader.type_definition(field.type_id)
        ? "CUSTOM" : type_name(static_cast<ddm::ValueType>(field.type_id));
    std::cout << R"({"id":)" << field.id << R"(,"name":)";
    print_json_string(field.name);
    std::cout << R"(,"type_id":)" << field.type_id << R"(,"type":")" << label << R"("})";
}

void print_type_registry(const ddm::TypeRegistryIdentity& registry, std::span<const ddm::TypeDefinition> types) {
    std::cout << R"({"id":)";
    print_json_hex(registry.id);
    std::cout << R"(,"revision":)" << registry.revision << R"(,"definitions":[)";
    for (std::size_t i = 0; i < types.size(); ++i) {
        if (i) std::cout << ',';
        const auto& type = types[i];
        std::cout << R"({"local_id":)" << type.local_id << R"(,"stable_id":)";
        print_json_hex(type.stable_id);
        std::cout << R"(,"revision":)" << type.revision << R"(,"namespace":)";
        print_json_string(type.name_space);
        std::cout << R"(,"name":)";
        print_json_string(type.name);
        std::cout << R"(,"base_id":)" << static_cast<unsigned>(type.base)
                  << R"(,"base":")" << type_name(type.base) << R"("})";
    }
    std::cout << "]}";
}

int inspect_registry(int argc, char** argv) {
    if ((argc != 3 && argc != 5) || !*argv[2] || std::string_view(argv[2]).starts_with("--")) return usage();
    const auto selector = argc == 5 ? std::string_view(argv[3]) : std::string_view{};
    std::optional<std::uint64_t> id;
    std::optional<std::string_view> name;
    if (argc == 5) {
        if (selector == "--name") {
            name = argv[4];
        } else if (selector == "--field" || selector == "--type") {
            id = identifier(argv[4]);
            if (!id) return usage();
        } else {
            return usage();
        }
    }

    ddm::ReadLimits limits;
    limits.context = inspection_context();
    const auto opened = ddm::DocumentReader::open_file(argv[2], limits);
    if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) return report(*error);
    const auto& reader = std::get<ddm::DocumentReader>(opened);
    if ((reader.profile() != ddm::Profile::standard && reader.profile() != ddm::Profile::packed) ||
        (reader.root_kind() != ddm::RootKind::fields && reader.root_kind() != ddm::RootKind::list))
        return report({ddm::DocumentErrorCode::unsupported_feature, 6, std::nullopt});
    if (const auto error = reader.validate_all()) return report(*error);

    const auto registry = reader.type_registry();
    if (selector == "--field") {
        const auto* field = reader.field_definition(*id);
        if (!field) return 3;
        print_declaration(reader, *field);
    } else if (selector == "--type") {
        const auto* type = reader.type_definition(*id);
        if (!registry || !type) return 3;
        print_type_registry(*registry, {type, 1});
    } else {
        if (!name) std::cout << R"({"fields":)";
        bool found = false;
        for (const auto& field : reader.field_registry()) {
            if (name && field.name != *name) continue;
            std::cout << (found ? ',' : '[');
            print_declaration(reader, field);
            found = true;
        }
        if (!found && name) return 3;
        if (!found) std::cout << '[';
        std::cout << ']';
        if (!name) {
            std::cout << R"(,"type_registry":)";
            if (registry) print_type_registry(*registry, reader.type_definitions());
            else std::cout << "null";
            std::cout << '}';
        }
    }
    std::cout << '\n';
    return 0;
}

std::optional<ddm::FieldValue> parse_map_key(std::string_view label, std::string_view hex) {
    using enum ddm::ValueType;
    constexpr std::array types{null, boolean, integer, unsigned_integer, string, bytes, timestamp, duration};
    if (hex.size() % 2 || hex.size() > 2 * 4096) return std::nullopt;
    for (const auto type : types) {
        if (label != type_name(type)) continue;
        ddm::FieldValue key{type, {}};
        key.bytes.reserve(hex.size() / 2);
        while (!hex.empty()) {
            unsigned byte{};
            const auto end = hex.data() + 2;
            const auto [ptr, error] = std::from_chars(hex.data(), end, byte, 16);
            if (error != std::errc{} || ptr != end) return std::nullopt;
            key.bytes.push_back(static_cast<std::byte>(byte));
            hex.remove_prefix(2);
        }
        return key;
    }
    return std::nullopt;
}

void print_map_item(const ddm::DocumentReader& reader, ddm::BorrowedFieldValue item) {
    const auto id = static_cast<unsigned>(item.type);
    const auto label = reader.type_definition(id) ? "CUSTOM" : type_name(item.type);
    std::cout << R"({"type_id":)" << id << R"(,"type":")" << label
              << R"(","length":)" << item.bytes.size() << R"(,"hex":)";
    print_json_hex(item.bytes);
    std::cout << '}';
}

// Compare canonical chunks without copying a potentially large stored key.
ddm::DocumentResult<bool> matches_map_key(const ddm::DocumentReader& reader, ddm::BorrowedFieldValue key,
                                          std::span<const std::byte> remaining) {
    bool equal = true;
    const auto error = reader.stream_canonical_bytes(key, [&](std::span<const std::byte> chunk) {
        if (chunk.size() > remaining.size() || !std::ranges::equal(chunk, remaining.first(chunk.size()))) {
            equal = false;
            return false;
        }
        remaining = remaining.subspan(chunk.size());
        return true;
    });
    if (error) return *error;
    return equal && remaining.empty();
}

int inspect_map(int argc, char** argv) {
    if (argc < 5 || !*argv[2] || std::string_view(argv[2]).starts_with("--")) return usage();
    const bool list = std::string_view(argv[3]) == "--element";
    if (!list && std::string_view(argv[3]) != "--field") return usage();
    const auto parent = identifier(argv[4]);
    if (!parent) return usage();
    std::optional<std::uint64_t> index;
    std::optional<ddm::FieldValue> key;
    if (argc == 7 && std::string_view(argv[5]) == "--at") {
        index = identifier(argv[6]);
        if (!index) return usage();
    } else if (argc == 8 && std::string_view(argv[5]) == "--key") {
        key = parse_map_key(argv[6], argv[7]);
        if (!key) return usage();
    } else if (argc != 5) {
        return usage();
    }

    ddm::ReadLimits limits;
    limits.context = inspection_context();
    const auto opened = ddm::DocumentReader::open_file(argv[2], limits);
    if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) return report(*error);
    const auto& reader = std::get<ddm::DocumentReader>(opened);
    if (reader.version() != ddm::FormatVersion{1, 1} ||
        (reader.profile() != ddm::Profile::standard && reader.profile() != ddm::Profile::packed) ||
        reader.root_kind() != (list ? ddm::RootKind::list : ddm::RootKind::fields))
        return report({ddm::DocumentErrorCode::unsupported_feature, 6, std::nullopt});
    if (const auto error = reader.validate_all()) return report(*error);

    std::vector<std::byte> target;
    if (key) {
        auto encoded = reader.canonical_bytes(*key);
        if (const auto* error = std::get_if<ddm::DocumentError>(&encoded)) return report(*error);
        target = std::get<std::vector<std::byte>>(std::move(encoded));
    }
    const auto source = list ? reader.at(*parent) : reader.field(*parent);
    if (const auto* error = std::get_if<ddm::DocumentError>(&source)) return report(*error);
    const auto& value = std::get<std::optional<ddm::FieldValue>>(source);
    if (!value) return 3;
    const ddm::BorrowedFieldValue map{value->type, value->bytes};

    // Keep the owning field alive. Delay output until every reader operation succeeds.
    std::optional<ddm::BorrowedMapEntry> match;
    std::vector<ddm::BorrowedFieldValue> keys;
    std::optional<ddm::DocumentError> failure;
    const auto error = reader.visit_map(map, [&](std::uint64_t i, const ddm::BorrowedMapEntry& pair) {
        if (key) {
            if (pair.key.type != key->type) return true;
            const auto result = matches_map_key(reader, pair.key, target);
            if (const auto* issue = std::get_if<ddm::DocumentError>(&result)) {
                failure = *issue;
                return false;
            }
            if (!std::get<bool>(result)) return true;
        } else if (index) {
            if (i != *index) return true;
        } else {
            keys.push_back(pair.key);
            return true;
        }
        match = pair;
        index = i;
        return false;
    });
    if (error) return report(*error);
    if (failure) return report(*failure);
    if (key || index) {
        if (!match) return 3;
        std::cout << R"({"index":)" << *index << R"(,"key":)";
        print_map_item(reader, match->key);
        std::cout << R"(,"value":)";
        print_map_item(reader, match->value);
        std::cout << "}\n";
    } else {
        std::cout << '[';
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if (i) std::cout << ',';
            std::cout << R"({"index":)" << i << R"(,"key":)";
            print_map_item(reader, keys[i]);
            std::cout << '}';
        }
        std::cout << "]\n";
    }
    return 0;
}

void print_section(const ddm::SectionInfo& section) {
    std::cout << std::boolalpha << R"({"id":)" << section.id
              << R"(,"profile":)" << section.profile
              << R"(,"required":)" << section.required
              << R"(,"encrypted":)" << section.encrypted
              << R"(,"offset":)" << section.offset
              << R"(,"length":)" << section.length << '}';
}

int inspect_sections(int argc, char** argv) {
    if (argc < 3 || !*argv[2] || std::string_view(argv[2]).starts_with("--")) return usage();
    const bool dependencies = argc >= 4 && std::string_view(argv[3]) == "--dependencies";
    std::optional<std::uint64_t> id;
    std::size_t max_references = 1'000'000;
    if (dependencies) {
        if (argc != 4) {
            if (argc != 6 || std::string_view(argv[4]) != "--max-references") return usage();
            const auto limit = identifier(argv[5]);
            if (!limit || *limit > max_references) return usage();
            max_references = static_cast<std::size_t>(*limit);
        }
    } else if (argc != 3) {
        if (argc != 5 || std::string_view(argv[3]) != "--id") return usage();
        id = identifier(argv[4]);
        if (!id) return usage();
    }

    ddm::ReadLimits limits;
    limits.context = inspection_context();
    const auto opened = ddm::DocumentReader::open_file(argv[2], limits);
    if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) return report(*error);
    const auto& reader = std::get<ddm::DocumentReader>(opened);
    if (reader.profile() != ddm::Profile::container)
        return report({ddm::DocumentErrorCode::unsupported_feature, 6, std::nullopt});

    if (dependencies) {
        const auto result = reader.section_dependencies(max_references);
        if (const auto* error = std::get_if<ddm::DocumentError>(&result)) return report(*error);
        const auto& edges = std::get<ddm::SectionGraph>(result).edges;
        std::cout << '[';
        for (std::size_t i = 0; i < edges.size(); ++i) {
            if (i) std::cout << ',';
            std::cout << R"({"source":)" << edges[i].source << R"(,"target":)" << edges[i].target << '}';
        }
        std::cout << "]\n";
        return 0;
    }

    // Keep directory queries independent of child support and authentication.
    const auto sections = reader.sections();
    if (id) {
        for (const auto& section : sections) {
            if (section.id == *id) {
                print_section(section);
                std::cout << '\n';
                return 0;
            }
        }
        return 3;
    }
    std::cout << '[';
    for (std::size_t i = 0; i < sections.size(); ++i) {
        if (i) std::cout << ',';
        print_section(sections[i]);
    }
    std::cout << "]\n";
    return 0;
}

int splice_blob(int argc, char** argv) try {
    using Code = ddm::DocumentErrorCode;
    constexpr std::uint64_t max_insert = 16ULL << 20;
    constexpr std::uint64_t max_file = 64ULL << 20;
    const auto path = [](std::string_view name) {
        return !name.empty() && name != "-" && !name.starts_with("--");
    };
    if (argc < 9 || !path(argv[2])) return usage();
    const std::string_view unit = argv[3];
    const auto first = identifier(argv[4]);
    const auto remove = identifier(argv[5]);
    if ((unit != "--bytes" && unit != "--chunks") || !first || !remove) return usage();

    const std::string_view action = argv[6];
    const bool insert = action == "--insert";
    if (insert ? !path(argv[7]) : (action != "--delete" || !*remove)) return usage();
    const int output = insert ? 9 : 8;
    if (argc <= output || std::string_view(argv[output - 1]) != "--output" || !path(argv[output]))
        return usage();

    std::optional<std::uint64_t> chunk_bytes, max_bytes;
    for (int i = output + 1; i < argc; i += 2) {
        if (i + 1 == argc) return usage();
        const std::string_view option = argv[i];
        const auto n = identifier(argv[i + 1]);
        if (!n || !*n) return usage();
        if (option == "--chunk-bytes" && !chunk_bytes && *n <= max_insert) chunk_bytes = *n;
        else if (option == "--max-bytes" && !max_bytes && *n <= max_file) max_bytes = *n;
        else return usage();
    }

    std::error_code ec;
    if (!std::filesystem::is_regular_file(argv[2], ec) ||
        (insert && !std::filesystem::is_regular_file(argv[7], ec)))
        return report({Code::io_error, 0, {}});

    ddm::ReadLimits limits;
    limits.context = inspection_context();
    ddm::OperationContext::AllocationLease lease;
    std::vector<std::byte> data;
    if (insert) {
        auto input_limits = limits;
        input_limits.max_file_bytes = max_insert;
        const auto opened = ddm::FileSource::open(argv[7], input_limits);
        if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) return report(*error);
        const auto& file = std::get<ddm::FileSource>(opened);
        if (!file.size()) return report({Code::invalid_structure, 0, {}});
        auto [status, allocation] = ddm::OperationContext::AllocationLease::acquire(limits.context, file.size());
        if (status != ddm::OperationStatus::ok) return report({Code::resource_limit, 0, {}});
        lease = std::move(allocation);
        data.resize(static_cast<std::size_t>(file.size()));
        if (const auto error = file.read_at(0, data)) return report(*error);
    }

    const auto splice = unit == "--bytes" ? ddm::splice_blob_file : ddm::splice_blob_chunks_file;
    if (const auto error = splice(argv[2], argv[output], *first, *remove, data,
                                  static_cast<std::size_t>(chunk_bytes.value_or(64 * 1024)),
                                  max_bytes.value_or(max_file), limits))
        return report(*error);
    std::cout << "{\"operation\":\"blob-splice\",\"published\":true,\"unit\":\"" << unit.substr(2)
              << "\",\"first\":" << *first << ",\"removed\":" << *remove
              << ",\"inserted_bytes\":" << data.size() << "}\n";
    return 0;
} catch (const std::bad_alloc&) {
    return report({ddm::DocumentErrorCode::resource_limit, 0, {}});
} catch (const std::filesystem::filesystem_error&) {
    return report({ddm::DocumentErrorCode::io_error, 0, {}});
}

int migrate_schema(int argc, char** argv) {
    if (argc < 9) return usage();
    const auto schema = identifier(argv[4]);
    const auto revision = identifier(argv[5]);
    const auto layout = identifier(argv[6]);
    const auto physical_revision = identifier(argv[7]);
    if (!schema || !revision || !layout || !*layout || !physical_revision || !*physical_revision)
        return usage();
    const ddm::SchemaCatalogKey key{{*schema, *revision}, *layout, *physical_revision};

    const std::string_view action = argv[8];
    const bool publish = action == "--output";
    if (publish) {
        if (argc < 10 || !*argv[9] || std::string_view(argv[9]).starts_with("--")) return usage();
    } else if (action != "--dry-run") {
        return usage();
    }

    ddm::SchemaMigrationOptions options;
    const int next = publish ? 10 : 9;
    if (argc != next) {
        if (argc != next + 2 || std::string_view(argv[next]) != "--max-bytes") return usage();
        const auto limit = identifier(argv[next + 1]);
        if (!limit || !*limit || *limit > options.max_bytes) return usage();
        options.max_bytes = static_cast<std::size_t>(*limit);
    }

    // Bound cumulative reads, live storage and work across catalog lookup,
    // conversion, verification and (when requested) snapshot publication.
    options.limits.context = inspection_context();
    const auto result = publish
        ? ddm::migrate_schema_file(argv[2], argv[3], key, argv[9], options)
        : ddm::preview_schema_file(argv[2], argv[3], key, options);
    if (const auto* error = std::get_if<ddm::DocumentError>(&result)) return report(*error);

    const auto& migration = std::get<ddm::SchemaMigrationReport>(result);
    std::cout << std::boolalpha << R"({"published":)" << publish
              << R"(,"source":{"id":)" << migration.source.id
              << R"(,"revision":)" << migration.source.revision
              << R"(,"mode":)" << unsigned(migration.source_mode)
              << R"(},"target":{"id":)" << migration.target.id
              << R"(,"revision":)" << migration.target.revision
              << R"(,"mode":)" << static_cast<unsigned>(migration.target_layout)
              << R"(,"layout_id":)" << key.layout_id
              << R"(,"layout_revision":)" << key.layout_revision
              << R"(},"metadata_widths_changed":)" << migration.metadata_widths_changed
              << R"(,"rows":)" << migration.rows
              << R"(,"source_bytes":)" << migration.source_bytes
              << R"(,"target_bytes":)" << migration.target_bytes
              << R"(,"retained_fields":)" << migration.retained_fields
              << R"(,"added_fields":)" << migration.added_fields
              << R"(,"missing_cells":)" << migration.missing_cells
              << R"(,"missing_with_default":)" << migration.missing_with_default
              << R"(,"explicit_nulls":)" << migration.explicit_nulls << "}\n";
    return 0;
}

void print_metadata_widths(const ddm::DocumentInfo& info) {
    std::cout << ",\"metadata_widths\":{\"id\":" << info.id_width
              << ",\"type\":" << info.type_width << ",\"length\":" << info.length_width
              << ",\"reference\":" << info.ref_width << ",\"offset\":" << info.offset_width << '}';
}

// Leave the object open for row or growth properties.
void print_schema_field(const ddm::SchemaFieldLayout& field) {
    std::cout << R"({"id":)" << field.id << R"(,"type_id":)" << field.type_id
              << R"(,"width":)" << field.width << R"(,"flags":)" << field.flags
              << R"(,"has_default":)" << (field.default_value ? "true" : "false");
}

void print_catalog_key(ddm::SchemaCatalogKey key) {
    std::cout << R"({"id":)" << key.logical.id << R"(,"revision":)" << key.logical.revision
              << R"(,"layout_id":)" << key.layout_id << R"(,"layout_revision":)" << key.layout_revision;
}

void print_catalog_identity(ddm::SchemaCatalogKey key, std::uint8_t mode) {
    print_catalog_key(key);
    std::cout << R"(,"mode":)" << unsigned(mode);
}

int show_catalog_entry(ddm::SchemaCatalogKey key, const ddm::DocumentReader& reader) {
    const auto layout = reader.schema_layout();
    if (!layout) return report({ddm::DocumentErrorCode::invalid_structure, 0, std::nullopt});
    print_catalog_identity(key, layout->mode);
    print_metadata_widths(reader.info());
    std::cout << R"(,"fields":[)";
    for (std::size_t i = 0; i < layout->fields.size(); ++i) {
        if (i) std::cout << ',';
        print_schema_field(layout->fields[i]);
        std::cout << '}';
    }
    std::cout << "]}\n";
    return 0;
}

int print_catalog_list(const ddm::DocumentResult<std::vector<ddm::SchemaLayoutSummary>>& result) {
    if (const auto* error = std::get_if<ddm::DocumentError>(&result)) return report(*error);
    const auto& entries = std::get<std::vector<ddm::SchemaLayoutSummary>>(result);
    std::cout << '[';
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& item = entries[i];
        if (i) std::cout << ',';
        print_catalog_identity(item.key, item.mode);
        std::cout << R"(,"field_count":)" << item.field_count << '}';
    }
    std::cout << "]\n";
    return 0;
}

void print_batch_segment(const ddm::SchemaBatchRange& range, const ddm::ByteView* data = nullptr) {
    print_catalog_key(range.key);
    std::cout << R"(,"block_index":)" << range.block_index
              << R"(,"global_row":)" << range.global_row << R"(,"local_row":)" << range.local_row
              << R"(,"row_count":)" << range.row_count << R"(,"offset":)" << range.offset
              << R"(,"length":)" << range.length;
    if (data) {
        std::cout << R"(,"hex":)";
        print_json_hex(data->bytes());
    }
    std::cout << '}';
}

int inspect_batch(int argc, char** argv) {
    const auto valid_path = [](std::string_view path) { return !path.empty() && !path.starts_with("--"); };
    if (argc < 11 || !valid_path(argv[2])) return usage();
    const auto schema = identifier(argv[3]);
    const auto revision = identifier(argv[4]);
    const auto first = identifier(argv[5]);
    const auto count = identifier(argv[6]);
    if (!schema || !revision || !first || !count) return usage();

    int next = 7;
    const bool hex = std::string_view(argv[next]) == "--hex";
    if (hex) ++next;
    std::uint64_t max_bytes = 16ULL << 20;
    if (std::string_view(argv[next]) == "--max-bytes") {
        const auto limit = identifier(argv[next + 1]);
        if (!limit || *limit > max_bytes) return usage();
        max_bytes = *limit;
        next += 2;
    }

    constexpr ddm::SchemaBatchLimits bounds{64, 256ULL << 20, 1'000'000, 4 * 1024 * 1024};
    if ((argc - next) % 4 || (argc - next) / 4 > static_cast<int>(bounds.max_blocks)) return usage();
    std::vector<ddm::SchemaBatchFile> files;
    for (; next < argc; next += 4) {
        if (std::string_view(argv[next]) != "--block" || !valid_path(argv[next + 1])) return usage();
        const auto layout = identifier(argv[next + 2]);
        const auto physical = identifier(argv[next + 3]);
        if (!layout || !*layout || !physical || !*physical) return usage();
        files.push_back({argv[next + 1], {{*schema, *revision}, *layout, *physical}});
    }

    ddm::ReadLimits limits;
    limits.context = inspection_context();
    const auto opened = ddm::SchemaBatch::open(argv[2], files, bounds, limits);
    if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) return report(*error);
    const auto& batch = std::get<ddm::SchemaBatch>(opened);
    if (*count && *first >= batch.row_count()) return 3;

    // Both APIs check the entire interval and aggregate byte cap before output.
    const auto begin_report = [&] {
        std::cout << R"({"total_rows":)" << batch.row_count() << R"(,"first":)" << *first
                  << R"(,"count":)" << *count << R"(,"segments":[)";
    };
    if (hex) {
        const auto result = batch.read_page(*first, *count, files.size(), max_bytes);
        if (const auto* error = std::get_if<ddm::DocumentError>(&result)) return report(*error);
        const auto segments = std::get<ddm::SchemaBatchPage>(result).segments();
        begin_report();
        for (std::size_t i = 0; i < segments.size(); ++i) {
            if (i) std::cout << ',';
            print_batch_segment(segments[i].range, &segments[i].data);
        }
    } else {
        const auto result = batch.plan_range(*first, *count, files.size(), max_bytes);
        if (const auto* error = std::get_if<ddm::DocumentError>(&result)) return report(*error);
        const auto& ranges = std::get<std::vector<ddm::SchemaBatchRange>>(result);
        begin_report();
        for (std::size_t i = 0; i < ranges.size(); ++i) {
            if (i) std::cout << ',';
            print_batch_segment(ranges[i]);
        }
    }
    std::cout << "]}\n";
    if (!std::cout.flush()) return report({ddm::DocumentErrorCode::io_error, 0, std::nullopt});
    return 0;
}

int inspect_catalog(int argc, char** argv) {
    if (argc < 5) return usage();
    const std::string_view action = argv[3];
    const int required = action == "match" ? 5 : action == "list" ? 6 : action == "show" ? 8 : 0;
    if (!required || argc < required) return usage();
    const bool latest = action == "show" && std::string_view(argv[7]) == "latest";
    std::size_t max_entries = 10000;
    if (argc != required) {
        if ((action == "show" && !latest) || argc != required + 2 ||
            std::string_view(argv[required]) != "--max-entries") return usage();
        const auto limit = identifier(argv[required + 1]);
        if (!limit || *limit > max_entries) return usage();
        max_entries = static_cast<std::size_t>(*limit);
    }

    constexpr std::size_t max_candidates = 1024;
    constexpr std::size_t entry_bytes = 4 * 1024 * 1024;
    ddm::ReadLimits limits;
    limits.context = inspection_context();
    const auto* directory = argv[2];
    if (action == "match") {
        if (!*argv[4] || std::string_view(argv[4]).starts_with("--")) return usage();
        const auto opened = ddm::DocumentReader::open_file(argv[4], limits);
        if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) return report(*error);
        return print_catalog_list(ddm::match_schema_layouts(directory, std::get<ddm::DocumentReader>(opened),
                                                           max_entries, max_candidates, entry_bytes, limits));
    }

    const auto id = identifier(argv[4]);
    const auto revision = identifier(argv[5]);
    if (!id || !revision) return usage();
    const ddm::SchemaInfo logical{*id, *revision};
    if (action == "list")
        return print_catalog_list(ddm::list_schema_layouts(directory, logical, max_entries, max_candidates,
                                                          entry_bytes, limits));

    const auto layout = identifier(argv[6]);
    if (!layout || !*layout) return usage();
    if (latest) {
        const auto result = ddm::open_latest_schema_layout(directory, logical, *layout, max_entries,
                                                           entry_bytes, limits);
        if (const auto* error = std::get_if<ddm::DocumentError>(&result)) return report(*error);
        const auto& match = std::get<std::optional<ddm::SchemaCatalogMatch>>(result);
        return match ? show_catalog_entry(match->key, match->descriptor) : 3;
    }
    const auto physical = identifier(argv[7]);
    if (!physical || !*physical) return usage();
    const ddm::SchemaCatalogKey key{logical, *layout, *physical};
    const auto result = ddm::open_schema_layout(directory, key, entry_bytes, limits);
    if (const auto* error = std::get_if<ddm::DocumentError>(&result)) return report(*error);
    const auto& reader = std::get<std::optional<ddm::DocumentReader>>(result);
    return reader ? show_catalog_entry(key, *reader) : 3;
}

int inspect_schema(int argc, char** argv) {
    std::optional<std::uint64_t> row;
    std::optional<ddm::SchemaGrowthBudget> budget;
    if (argc == 5 && std::string_view(argv[3]) == "--row") {
        row = identifier(argv[4]);
        if (!row) return usage();
    } else if (argc == 6 && std::string_view(argv[3]) == "--growth") {
        const auto capacity = identifier(argv[4]);
        const auto slots = identifier(argv[5]);
        ddm::SchemaGrowthBudget limits{};
        if (!capacity || !slots ||
            ddm::narrow_to_size(*capacity, limits.max_capacity) != ddm::BinaryError::none ||
            ddm::narrow_to_size(*slots, limits.max_added_slot_bytes) != ddm::BinaryError::none)
            return usage();
        budget = limits;
    } else if (argc != 3) {
        return usage();
    }

    const auto opened = ddm::DocumentReader::open_file(argv[2]);
    if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) return report(*error);
    const auto& reader = std::get<ddm::DocumentReader>(opened);
    const auto layout = reader.schema_layout();
    if (!layout || reader.profile() != ddm::Profile::schema || reader.version() != ddm::FormatVersion{1, 1})
        return report({ddm::DocumentErrorCode::unsupported_feature, 0, std::nullopt});

    // Complete all fallible reader operations before emitting the first byte.
    const auto rows = reader.info().entry_count;
    std::vector<ddm::RecordFieldExtent> extents;
    std::optional<ddm::SchemaGrowthPreview> growth;
    if (budget) {
        // The preview validates every record during its own scan.
        constexpr std::size_t max_report_bytes = 64 * 1024 * 1024;
        auto result = ddm::preview_schema_overflows(reader, *budget, max_report_bytes);
        if (const auto* error = std::get_if<ddm::DocumentError>(&result)) return report(*error);
        growth = std::get<ddm::SchemaGrowthPreview>(std::move(result));
    } else {
        if (const auto error = reader.validate_all()) return report(*error);
        if (row) {
            if (*row >= rows) return 3;
            auto result = reader.record_extents(*row);
            if (const auto* error = std::get_if<ddm::DocumentError>(&result)) return report(*error);
            extents = std::get<std::vector<ddm::RecordFieldExtent>>(std::move(result));
        }
    }

    std::cout << R"({"id":)" << layout->logical.id << R"(,"revision":)" << layout->logical.revision
              << R"(,"mode":)" << unsigned(layout->mode) << R"(,"rows":)" << rows;
    if (row) std::cout << R"(,"row":)" << *row;
    if (growth) {
        std::cout << R"(,"added_slot_bytes":)" << growth->added_slot_bytes
                  << R"(,"removed_tail_bytes":)" << growth->removed_tail_bytes
                  << R"(,"projected_bytes":)" << growth->projected_bytes;
    }
    std::cout << R"(,"fields":[)";
    for (std::size_t i = 0; i < layout->fields.size(); ++i) {
        const auto& field = layout->fields[i];
        if (i) std::cout << ',';
        print_schema_field(field);
        if (row) {
            const auto& cell = extents[i];
            if (cell.storage == ddm::RecordStorage::payload) {
                std::cout << R"(,"storage":"payload","offset":)" << cell.offset
                          << R"(,"length":)" << cell.length;
            } else {
                std::cout << (cell.storage == ddm::RecordStorage::missing
                    ? R"(,"storage":"missing")" : R"(,"storage":"null")");
            }
        }
        if (growth) {
            const auto& estimate = growth->fields()[i];
            std::cout << R"(,"proposed_capacity":)" << estimate.proposed_capacity
                      << R"(,"overflow_count":)" << estimate.overflow_count
                      << R"(,"tail_bytes":)" << estimate.tail_bytes;
        }
        std::cout << '}';
    }
    std::cout << "]}\n";
    return 0;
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
              << ",\"entry_count\":" << info.entry_count;
    print_metadata_widths(info);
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

ddm::DocumentResult<ddm::PackedUIntPlan> optimize_uint_file(const char* path, const char* target) {
    const auto opened = ddm::DocumentReader::open_file(path);
    if (const auto* error = std::get_if<ddm::DocumentError>(&opened)) return *error;
    const auto& reader = std::get<ddm::DocumentReader>(opened);
    const auto option = std::string_view(target);
    if (option == "--dry-run" || option == "--explain") {
        return ddm::plan_packed_uint_list(reader);
    }
    const auto result = ddm::encode_packed_uint_list(reader);
    if (const auto* failure = std::get_if<ddm::DocumentError>(&result)) return *failure;
    const auto& optimized = std::get<ddm::EncodedPackedUInt>(result);
    if (const auto failure = ddm::publish_snapshot(target, optimized.bytes)) return *failure;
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
    if (command == "blob-splice") return splice_blob(argc, argv);
    if (command == "map") return inspect_map(argc, argv);
    if (command == "registry") return inspect_registry(argc, argv);
    if (command == "sections") return inspect_sections(argc, argv);
    if (command == "schema-batch") return inspect_batch(argc, argv);
    if (command == "schema-catalog") return inspect_catalog(argc, argv);
    if (command == "schema-migrate") return migrate_schema(argc, argv);
    if (command == "schema") return inspect_schema(argc, argv);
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
