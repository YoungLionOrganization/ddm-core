// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/schema.hpp"
#include "ddm/binary.hpp"
#include "ddm/storage.hpp"
#include "error_boundary.hpp"
#include "header.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <string>
#include <string_view>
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

std::string logical_prefix(SchemaInfo logical) {
    return "schema-" + std::to_string(logical.id) + "-" + std::to_string(logical.revision) + "-";
}

std::filesystem::path entry_path(const std::filesystem::path& directory, SchemaCatalogKey key) {
    return directory / (logical_prefix(key.logical) + std::to_string(key.layout_id) + "-" +
                        std::to_string(key.layout_revision) + ".ddm");
}

// Match native path units directly, including on wide-character platforms.
// Zero is never a valid physical revision.
using Name = std::basic_string_view<std::filesystem::path::value_type>;

std::uint64_t physical_component(Name name) {
    if (name.empty() || name.size() > 20 || name.front() == '0') return 0;
    std::uint64_t revision = 0;
    for (const auto ch : name) {
        if (ch < '0' || ch > '9') return 0;
        const auto digit = static_cast<std::uint64_t>(ch - '0');
        if (revision > (UINT64_MAX - digit) / 10) return 0;
        revision = revision * 10 + digit;
    }
    return revision;
}

template<class Visit>
void scan_layouts(const std::filesystem::path& directory, SchemaInfo logical, std::size_t max_entries,
                  const std::shared_ptr<OperationContext>& context, Visit visit) {
    detail::context_checkpoint(context);
    const std::filesystem::path prefix(logical_prefix(logical));
    const std::filesystem::path suffix(".ddm");
    for (const auto& item : std::filesystem::directory_iterator(directory)) {
        if (!max_entries) throw error(Code::resource_limit);
        --max_entries;
        if (context) detail::require_status(context->charge_work(1));
        const auto filename = item.path().filename();
        Name name = filename.native();
        if (!name.starts_with(prefix.native())) continue;
        name.remove_prefix(prefix.native().size());
        if (!name.ends_with(suffix.native())) continue;
        name.remove_suffix(suffix.native().size());
        const auto split = name.find('-');
        if (split == Name::npos) continue;
        const auto id = physical_component(name.substr(0, split));
        const auto revision = physical_component(name.substr(split + 1));
        if (id && revision) visit(SchemaCatalogKey{logical, id, revision});
    }
    detail::context_checkpoint(context);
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

DocumentResult<std::optional<SchemaCatalogMatch>> open_latest_schema_layout(
    const std::filesystem::path& directory, SchemaInfo logical, std::uint64_t layout_id,
    std::size_t max_entries, std::size_t max_bytes, ReadLimits limits) {
    using Match = std::optional<SchemaCatalogMatch>;
    return detail::translate_document_result([&]() -> DocumentResult<Match> {
        detail::context_checkpoint(limits.context);
        if (!layout_id) return error(Code::invalid_structure);
        SchemaCatalogKey key{logical, layout_id, 0};
        scan_layouts(directory, logical, max_entries, limits.context, [&](SchemaCatalogKey candidate) {
            if (candidate.layout_id == layout_id && candidate.layout_revision > key.layout_revision)
                key = candidate;
        });
        if (!key.layout_revision) return Match{};
        auto opened = open_schema_layout(directory, key, max_bytes, std::move(limits));
        if (const auto* problem = std::get_if<DocumentError>(&opened)) return *problem;
        auto& descriptor = std::get<std::optional<DocumentReader>>(opened);
        if (!descriptor) return error(Code::io_error);
        return Match{SchemaCatalogMatch{key, std::move(*descriptor)}};
    });
}

namespace {
bool same_physical_layout(const DocumentReader& source, const DocumentReader& candidate,
                          const std::shared_ptr<OperationContext>& context) {
    const auto a = *source.schema_layout();
    const auto b = *candidate.schema_layout();
    const auto info = candidate.info();
    if (a.mode != b.mode || a.fields.size() != b.fields.size() ||
        !detail::same_widths(source.info(), {info.id_width, info.type_width, info.length_width,
                                             info.ref_width, info.offset_width})) return false;

    const auto equal_bytes = [&](const auto& x, const auto& y) {
        if (x.size() != y.size()) return false;
        if (context) detail::require_status(context->charge_work(x.size()));
        return x == y;
    };
    if (!std::ranges::equal(source.features(), candidate.features(), [&](const auto& x, const auto& y) {
            if (context) detail::require_status(context->charge_work(1));
            return x.id == y.id && x.required == y.required && equal_bytes(x.payload, y.payload);
        })) return false;
    return std::ranges::equal(a.fields, b.fields, [&](const auto& x, const auto& y) {
        if (context) detail::require_status(context->charge_work(1));
        if (x.id != y.id || x.type_id != y.type_id || x.width != y.width || x.flags != y.flags)
            return false;
        const auto& left = x.default_value;
        const auto& right = y.default_value;
        if (!left || !right) return !left && !right;
        return left->type == right->type && equal_bytes(left->bytes, right->bytes);
    });
}

DocumentResult<std::vector<SchemaLayoutSummary>> collect_layouts(
    const std::filesystem::path& directory, SchemaInfo logical,
    std::size_t max_entries, std::size_t max_matches, std::size_t max_bytes, ReadLimits limits,
    const DocumentReader* source) {
    using Inventory = std::vector<SchemaLayoutSummary>;
    return detail::translate_document_result([&]() -> DocumentResult<Inventory> {
        if (source) {
            if (!limits.context) limits.context = source->operation_context();
            detail::context_checkpoint(limits.context);
            if (source->profile() != Profile::schema || source->version() != FormatVersion{1, 1} ||
                !source->schema_layout()) return error(Code::unsupported_feature);
            if (auto problem = source->validate_all()) return *problem;
            logical = source->schema_layout()->logical;
        }
        const auto& context = limits.context;
        OperationContext::AllocationLease storage;
        Inventory result;
        scan_layouts(directory, logical, max_entries, context, [&](SchemaCatalogKey key) {
            if (result.size() == max_matches) throw error(Code::resource_limit);
            if (result.size() == result.capacity()) {
                // During relocation both buffers count toward the peak.
                const auto size = result.size();
                const auto extra = std::min(max_matches - size, std::max(size, std::size_t{1}));
                const auto count = size + extra;
                if (count > result.max_size() || count > UINT64_MAX / sizeof(SchemaLayoutSummary))
                    throw error(Code::resource_limit);
                auto [status, next] = OperationContext::AllocationLease::acquire(
                    context, count * sizeof(SchemaLayoutSummary));
                detail::require_status(status);
                result.reserve(count);
                storage = std::move(next);
            }
            result.push_back({key, 0, 0});
        });
        std::ranges::sort(result, {}, [&](const SchemaLayoutSummary& summary) {
            if (context) detail::require_status(context->charge_work(1));
            return std::pair{summary.key.layout_id, summary.key.layout_revision};
        });
        // Compact in order while each validated reader is still open.
        std::size_t kept = 0;
        for (const auto& summary : result) {
            auto opened = open_schema_layout(directory, summary.key, max_bytes, limits);
            if (const auto* problem = std::get_if<DocumentError>(&opened)) return *problem;
            const auto& reader = std::get<std::optional<DocumentReader>>(opened);
            if (!reader) return error(Code::io_error);
            const auto layout = reader->schema_layout();
            if (!layout) return error(Code::invalid_structure);
            if (!source || same_physical_layout(*source, *reader, context))
                result[kept++] = {summary.key, layout->mode, layout->fields.size()};
        }
        result.resize(kept);
        detail::context_checkpoint(context);
        return result;
    });
}

}  // namespace

DocumentResult<std::vector<SchemaLayoutSummary>> list_schema_layouts(
    const std::filesystem::path& directory, SchemaInfo logical,
    std::size_t max_entries, std::size_t max_matches, std::size_t max_bytes, ReadLimits limits) {
    return collect_layouts(directory, logical, max_entries, max_matches, max_bytes, std::move(limits), nullptr);
}

DocumentResult<std::vector<SchemaLayoutSummary>> match_schema_layouts(
    const std::filesystem::path& directory, const DocumentReader& source,
    std::size_t max_entries, std::size_t max_candidates, std::size_t max_bytes, ReadLimits limits) {
    return collect_layouts(directory, {}, max_entries, max_candidates, max_bytes, std::move(limits), &source);
}

DocumentResult<SchemaBatch> SchemaBatch::open(
    const std::filesystem::path& directory, std::span<const SchemaBatchFile> files,
    SchemaBatchLimits bounds, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<SchemaBatch> {
        detail::context_checkpoint(limits.context);
        if (files.empty()) return error(Code::invalid_structure);
        SchemaBatch batch;
        std::size_t bytes = 0;
        if (files.size() > bounds.max_blocks || files.size() > batch.blocks_.max_size() ||
            checked_mul(files.size(), sizeof(Block), bytes) != BinaryError::none)
            return error(Code::resource_limit);
        auto [status, lease] = OperationContext::AllocationLease::acquire(limits.context, bytes);
        detail::require_status(status);
        batch.context_ = limits.context;
        batch.storage_ = std::move(lease);
        batch.blocks_.reserve(files.size());

        const auto logical = files.front().key.logical;
        auto remaining = bounds.max_source_bytes;
        for (const auto& file : files) {
            if (limits.context) detail::require_status(limits.context->charge_work(1));
            const auto key = file.key;
            if (!valid_key(key)) return error(Code::invalid_structure);
            if (key.logical.id != logical.id || key.logical.revision != logical.revision)
                return error(Code::constraint_violation);
            auto entry = open_schema_layout(directory, key, bounds.max_catalog_bytes, limits);
            if (const auto* problem = std::get_if<DocumentError>(&entry)) return *problem;
            const auto& target = std::get<std::optional<DocumentReader>>(entry);
            if (!target) return error(Code::constraint_violation);

            auto input = limits;
            input.max_file_bytes = std::min(input.max_file_bytes, remaining);
            auto opened = DocumentReader::open_file(file.path, input);
            if (const auto* problem = std::get_if<DocumentError>(&opened)) return *problem;
            auto& reader = std::get<DocumentReader>(opened);
            const auto view = reader.schema_layout();
            if (!view || reader.profile() != Profile::schema || reader.version() != FormatVersion{1, 1})
                return error(Code::unsupported_feature);
            const auto info = reader.info();
            const auto start = batch.row_count();
            if (info.file_bytes > remaining || info.entry_count > bounds.max_rows - start)
                return error(Code::resource_limit);
            if (auto problem = reader.validate_all()) return *problem;
            if (view->logical.id != logical.id || view->logical.revision != logical.revision ||
                !same_physical_layout(reader, *target, limits.context))
                return error(Code::integrity_failure);
            remaining -= info.file_bytes;
            batch.blocks_.push_back({start + info.entry_count, key, std::move(reader)});
        }
        detail::context_checkpoint(limits.context);
        return batch;
    });
}

DocumentResult<std::optional<SchemaBatchRow>> SchemaBatch::locate(std::uint64_t row) const {
    using Row = std::optional<SchemaBatchRow>;
    return detail::translate_document_result([&]() -> DocumentResult<Row> {
        detail::context_checkpoint(context_);
        // Equal ends belong to empty blocks. Find the first end strictly above row.
        const auto found = std::ranges::upper_bound(blocks_, row, {}, [&](const Block& block) {
            if (context_) detail::require_status(context_->charge_work(1));
            return block.end;
        });
        if (found == blocks_.end()) return Row{};
        const auto index = static_cast<std::size_t>(found - blocks_.begin());
        const auto start = index ? blocks_[index - 1].end : 0;
        return Row{SchemaBatchRow{index, found->key, row - start, found->reader}};
    });
}

std::optional<DocumentError> SchemaBatch::visit_records(const RecordVisitor& visitor) const {
    // Reader error translation is noexcept. Carry application exceptions
    // across both translation boundaries before returning control to the caller.
    std::exception_ptr failure;
    auto result = detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(context_);
        if (!visitor) return error(Code::invalid_structure);
        std::uint64_t start = 0;
        for (std::size_t index = 0; index < blocks_.size(); ++index) {
            if (context_) detail::require_status(context_->charge_work(1));
            const auto& block = blocks_[index];
            if (block.end == start) continue;
            bool more = true;
            const auto problem = block.reader.visit_records(
                [&](std::uint64_t local, std::span<const RecordFieldExtent> fields) {
                    detail::context_checkpoint(context_);
                    // open() verified start + entry_count == block.end.
                    try {
                        more = visitor(start + local, {index, block.key, local, block.reader}, fields);
                    } catch (...) {
                        failure = std::current_exception();
                        return false;
                    }
                    detail::context_checkpoint(context_);
                    return more;
                });
            if (problem || failure || !more) return problem;
            start = block.end;
        }
        detail::context_checkpoint(context_);
        return std::nullopt;
    });
    if (failure) std::rethrow_exception(failure);
    return result;
}

DocumentResult<std::vector<SchemaBatchRange>> SchemaBatch::plan_range(
    std::uint64_t first, std::uint64_t count, std::size_t max_segments, std::uint64_t max_bytes) const {
    OperationContext::AllocationLease storage;
    return make_plan(first, count, max_segments, max_bytes, storage);
}

DocumentResult<std::vector<SchemaBatchRange>> SchemaBatch::make_plan(
    std::uint64_t first, std::uint64_t count, std::size_t max_segments, std::uint64_t max_bytes,
    OperationContext::AllocationLease& storage) const {
    using Plan = std::vector<SchemaBatchRange>;
    return detail::translate_document_result([&]() -> DocumentResult<Plan> {
        detail::context_checkpoint(context_);
        if (first > row_count() || count > row_count() - first)
            return error(Code::constraint_violation);
        if (!count) return Plan{};
        const auto end = first + count;
        const auto location = locate(first);
        if (const auto* problem = std::get_if<DocumentError>(&location)) return *problem;
        const auto& row = std::get<std::optional<SchemaBatchRow>>(location);
        if (!row) return error(Code::invalid_structure);

        // Count intersections before allocating. Equal cumulative ends
        // represent empty files and still cost traversal work.
        const auto begin = row->block_index;
        auto stop = begin;
        std::size_t segments = 0;
        auto cursor = first;
        while (cursor < end) {
            if (context_) detail::require_status(context_->charge_work(1));
            const auto next = blocks_[stop++].end;
            if (next == cursor) continue;
            if (segments == max_segments) return error(Code::resource_limit);
            ++segments;
            cursor = next;
        }
        std::size_t bytes = 0;
        if (checked_mul(segments, sizeof(SchemaBatchRange), bytes) != BinaryError::none)
            return error(Code::resource_limit);
        auto [status, lease] = OperationContext::AllocationLease::acquire(context_, bytes);
        detail::require_status(status);
        storage = std::move(lease);
        Plan ranges;
        ranges.reserve(segments);
        cursor = first;
        for (auto i = begin; i < stop; ++i) {
            if (context_) detail::require_status(context_->charge_work(1));
            const auto& block = blocks_[i];
            const auto next = std::min(end, block.end);
            if (next == cursor) continue;
            const auto start = i ? blocks_[i - 1].end : 0;
            const auto from = block.reader.record_boundary(cursor - start);
            if (const auto* problem = std::get_if<DocumentError>(&from)) return *problem;
            const auto to = block.reader.record_boundary(next - start);
            if (const auto* problem = std::get_if<DocumentError>(&to)) return *problem;
            const auto offset = std::get<std::uint64_t>(from);
            const auto limit = std::get<std::uint64_t>(to);
            if (limit < offset || limit > block.reader.info().file_bytes)
                return error(Code::invalid_structure);
            const auto length = limit - offset;
            if (length > max_bytes) return error(Code::resource_limit);
            max_bytes -= length;
            ranges.push_back({i, block.key, cursor, cursor - start, next - cursor, offset, length});
            cursor = next;
        }
        detail::context_checkpoint(context_);
        return ranges;
    });
}

DocumentResult<SchemaBatchPage> SchemaBatch::read_page(
    std::uint64_t first, std::uint64_t count, std::size_t max_segments, std::uint64_t max_bytes) const {
    return detail::translate_document_result([&]() -> DocumentResult<SchemaBatchPage> {
        OperationContext::AllocationLease plan_storage;
        const auto plan = make_plan(first, count, max_segments, max_bytes, plan_storage);
        if (const auto* problem = std::get_if<DocumentError>(&plan)) return *problem;
        const auto& ranges = std::get<std::vector<SchemaBatchRange>>(plan);
        SchemaBatchPage page;
        if (ranges.empty()) return page;

        std::size_t bytes = 0;
        if (checked_mul(ranges.size(), sizeof(SchemaBatchSegment), bytes) != BinaryError::none)
            return error(Code::resource_limit);
        auto [status, lease] = OperationContext::AllocationLease::acquire(context_, bytes);
        detail::require_status(status);
        page.storage_ = std::move(lease);
        page.segments_.reserve(ranges.size());
        for (const auto& range : ranges) {
            if (context_) detail::require_status(context_->charge_work(1), range.offset);
            std::size_t length = 0;
            if (narrow_to_size(range.length, length) != BinaryError::none)
                return error(Code::resource_limit);
            auto view = blocks_[range.block_index].reader.byte_view(range.offset, length);
            if (const auto* problem = std::get_if<DocumentError>(&view)) return *problem;
            page.segments_.push_back({range, std::get<ByteView>(std::move(view))});
        }
        detail::context_checkpoint(context_);
        return page;
    });
}

}  // namespace ddm
