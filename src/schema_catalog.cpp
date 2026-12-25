// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/schema.hpp"
#include "ddm/binary.hpp"
#include "ddm/storage.hpp"
#include "error_boundary.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <system_error>

namespace ddm {
namespace {

using Code = DocumentErrorCode;
using Opened = DocumentResult<std::optional<DocumentReader>>;

constexpr DocumentError error(Code code, std::optional<std::uint64_t> id = std::nullopt) {
    return {code, 0, id};
}

std::array<std::uint64_t, 4> components(SchemaCatalogKey key) {
    return {key.logical.id, key.logical.revision, key.layout_id, key.layout_revision};
}

bool valid_key(SchemaCatalogKey key) {
    return key.layout_id != 0 && key.layout_revision != 0;
}

std::filesystem::path entry_path(const std::filesystem::path& directory, SchemaCatalogKey key) {
    std::string name = "schema";
    for (const auto component : components(key)) {
        name += '-';
        name += std::to_string(component);
    }
    return directory / (name + ".ddm");
}

bool matches_descriptor(const DocumentReader& reader, SchemaCatalogKey key) {
    const auto actual = reader.schema_info();
    return reader.profile() == Profile::schema && reader.version() == FormatVersion{1, 1} &&
           reader.info().entry_count == 0 && actual &&
           actual->id == key.logical.id && actual->revision == key.logical.revision;
}

}  // namespace

std::optional<DocumentError> publish_schema_layout(const std::filesystem::path& directory, SchemaCatalogKey key,
    std::span<const std::byte> descriptor, std::size_t max_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(limits.context);
        if (!valid_key(key)) {
            return error(Code::invalid_structure);
        }
        limits.max_file_bytes = std::min<std::uint64_t>(max_bytes, limits.max_file_bytes);
        const auto parsed = DocumentReader::open_memory(descriptor, limits);
        if (const auto* problem = std::get_if<DocumentError>(&parsed)) {
            return *problem;
        }
        if (!matches_descriptor(std::get<DocumentReader>(parsed), key)) {
            return error(Code::constraint_violation);
        }

        constexpr std::array<std::string_view, 4> names{"schema", "schema_revision", "layout", "layout_revision"};
        std::array<std::array<std::byte, 8>, 4> payloads;
        std::array<StandardField, 4> fields;
        const auto values = components(key);
        for (std::size_t i = 0; i < fields.size(); ++i) {
            BinaryWriter writer(payloads[i]);
            if (writer.write_uint_le(8, values[i]) != BinaryError::none) {
                return error(Code::invalid_width);
            }
            fields[i] = {i + 1, names[i], ValueType::unsigned_integer, payloads[i]};
        }
        const auto metadata = encode_standard_fields_v1_1(fields, {}, max_bytes, limits.context);
        if (const auto* problem = std::get_if<DocumentError>(&metadata)) {
            return *problem;
        }
        const std::array sections{
            ContainerSection{1, static_cast<std::uint8_t>(Profile::standard), true,
                             std::get<std::vector<std::byte>>(metadata)},
            ContainerSection{2, static_cast<std::uint8_t>(Profile::schema), true, descriptor},
        };
        const auto encoded = encode_container(sections, max_bytes, limits);
        if (const auto* problem = std::get_if<DocumentError>(&encoded)) {
            return *problem;
        }
        const auto path = entry_path(directory, key);
        const auto& bytes = std::get<std::vector<std::byte>>(encoded);
#ifdef _WIN32
        return publish_snapshot(path, bytes, limits);
#else
        return publish_durable_snapshot(path, bytes, limits);
#endif
    });
}

DocumentResult<std::optional<DocumentReader>> open_schema_layout(
    const std::filesystem::path& directory, SchemaCatalogKey key, std::size_t max_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> Opened {
        detail::context_checkpoint(limits.context);
        if (!valid_key(key)) {
            return error(Code::invalid_structure);
        }
        std::error_code status;
        if (!std::filesystem::is_directory(directory, status)) {
            return error(Code::io_error);
        }
        const auto path = entry_path(directory, key);
        const auto file = std::filesystem::symlink_status(path, status);
        if (file.type() == std::filesystem::file_type::not_found &&
            (!status || status == std::errc::no_such_file_or_directory)) {
            return std::optional<DocumentReader>{};
        }
        if (status || !std::filesystem::is_regular_file(file)) {
            return error(Code::io_error);
        }
        limits.max_file_bytes = std::min<std::uint64_t>(max_bytes, limits.max_file_bytes);
        const auto opened = DocumentReader::open_file(path, limits);
        if (const auto* problem = std::get_if<DocumentError>(&opened)) {
            return *problem;
        }
        const auto& reader = std::get<DocumentReader>(opened);
        const auto sections = reader.sections();
        const auto entry = [&](std::size_t index, Profile profile) {
            const auto& section = sections[index];
            return section.id == index + 1 && section.profile == static_cast<unsigned>(profile) &&
                   section.required && !section.encrypted;
        };
        if (reader.profile() != Profile::container || reader.version() != FormatVersion{1, 1} ||
            sections.size() != 2 || !entry(0, Profile::standard) || !entry(1, Profile::schema)) {
            return error(Code::invalid_structure);
        }
        if (const auto problem = reader.validate_all()) {
            return *problem;
        }
        const auto metadata = reader.section(1);
        if (const auto* problem = std::get_if<DocumentError>(&metadata)) {
            return *problem;
        }
        const auto& key_reader = *std::get<std::optional<DocumentReader>>(metadata);
        if (key_reader.version() != FormatVersion{1, 1} || key_reader.root_kind() != RootKind::fields ||
            key_reader.info().entry_count != 4 || key_reader.field_registry().size() != 4) {
            return error(Code::invalid_structure);
        }
        const auto expected = components(key);
        for (std::size_t i = 0; i < expected.size(); ++i) {
            const auto field = key_reader.field(i + 1);
            if (const auto* problem = std::get_if<DocumentError>(&field)) {
                return *problem;
            }
            const auto& value = std::get<std::optional<FieldValue>>(field);
            if (!value || value->type != ValueType::unsigned_integer || value->bytes.size() != 8) {
                return error(Code::invalid_structure, i + 1);
            }
            BinaryReader encoded(value->bytes);
            std::uint64_t component = 0;
            if (encoded.read_uint_le(8, component) != BinaryError::none || component != expected[i]) {
                return error(Code::integrity_failure, i + 1);
            }
        }
        auto layout = reader.section(2);
        if (const auto* problem = std::get_if<DocumentError>(&layout)) {
            return *problem;
        }
        return matches_descriptor(*std::get<std::optional<DocumentReader>>(layout), key)
            ? std::move(layout) : Opened{error(Code::integrity_failure)};
    });
}

}  // namespace ddm
