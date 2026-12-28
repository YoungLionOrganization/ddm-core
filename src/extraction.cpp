// SPDX-License-Identifier: LGPL-3.0-only
#include "ddm/extraction.hpp"
#include "ddm/storage.hpp"
#include "ddm/writer.hpp"
#include "ddm/binary.hpp"
#include "error_boundary.hpp"
#include "header.hpp"

#include <algorithm>

namespace ddm {
namespace {
using Code = DocumentErrorCode;
using Id = std::uint64_t;
using Lease = OperationContext::AllocationLease;
using Context = std::shared_ptr<OperationContext>;

[[noreturn]] void reject(Code code, std::optional<Id> id = {}) {
    DocumentError error{code, 0, std::nullopt};
    if (id) error.path.section_chain.push_back(*id);
    throw error;
}

template<class T>
T checked(DocumentResult<T> result) {
    if (auto* error = std::get_if<DocumentError>(&result)) throw *error;
    return std::get<T>(std::move(result));
}

Lease acquire(const Context& context, std::size_t bytes = 0) {
    auto [status, lease] = Lease::acquire(context, bytes);
    detail::require_status(status);
    return std::move(lease);
}

template<class T>
void reserve(std::vector<T>& items, std::size_t count, Lease& lease) {
    if (count > items.max_size()) reject(Code::resource_limit);
    detail::require_status(lease.add(count * sizeof(T)));
    items.reserve(count);
}

void spend(const Context& context) {
    if (context) detail::require_status(context->charge_work(1));
}

enum class Selection { absent, root, dependency };

void select_sections(std::span<const SectionInfo> sections, std::span<const Id> roots,
                     const ExtractionOptions& options, ExtractionPlan& plan,
                     std::vector<ContainerMutation>& removals) {
    const auto& context = options.limits.context;
    auto scratch = acquire(context);
    std::vector<std::size_t> index, queue;
    std::vector<Selection> selected;
    reserve(index, sections.size(), scratch);
    reserve(queue, sections.size(), scratch);
    reserve(selected, sections.size(), scratch);
    selected.resize(sections.size(), Selection::absent);
    for (std::size_t i = 0; i < sections.size(); ++i) index.push_back(i);
    const auto by_id = [&](std::size_t i) {
        spend(context);
        return sections[i].id;
    };
    std::ranges::sort(index, {}, by_id);
    const auto locate = [&](Id id) {
        const auto pos = std::ranges::lower_bound(index, id, {}, by_id);
        if (pos == index.end() || sections[*pos].id != id) reject(Code::invalid_structure, id);
        return *pos;
    };
    for (auto id : roots) {
        const auto i = locate(id);
        if (selected[i] != Selection::absent) reject(Code::invalid_structure, id);
        selected[i] = Selection::root;
    }
    // Seed in directory order so even the first strict error is deterministic.
    for (std::size_t i = 0; i < sections.size(); ++i) {
        if (selected[i] == Selection::root) queue.push_back(i);
    }
    auto& edges = plan.dependencies.edges;
    for (std::size_t head = 0; head < queue.size(); ++head) {
        const auto id = by_id(queue[head]);
        auto it = std::ranges::lower_bound(edges, id, {}, &SectionEdge::source);
        for (; it != edges.end() && it->source == id; ++it) {
            if (context) detail::require_status(context->charge_reference());
            const auto i = locate(it->target);
            if (selected[i] != Selection::absent) continue;
            if (options.require_complete) reject(Code::constraint_violation, it->target);
            selected[i] = Selection::dependency;
            queue.push_back(i);
        }
    }
    std::erase_if(edges, [&](SectionEdge edge) { return selected[locate(edge.source)] == Selection::absent; });
    reserve(plan.sections, queue.size(), plan.allocation);
    for (std::size_t i = 0; i < sections.size(); ++i) {
        spend(context);
        if (selected[i] == Selection::absent) removals.push_back({sections[i].id, std::nullopt});
        else plan.sections.push_back({sections[i], 0, selected[i] == Selection::root});
    }
}

// Removing entries preserves header size and all parent widths. Each
// retained offset follows the contracted directory and prior child lengths.
void relocate(const DocumentReader& reader, ExtractionPlan& plan, std::size_t limit) {
    const auto info = reader.info();
    const auto sections = reader.sections();
    const auto width = info.id_width + 2 + info.offset_width + info.length_width;
    std::uint64_t removed = 0, cursor = 0;
    if (checked_mul<Id>(sections.size() - plan.sections.size(), width, removed) != BinaryError::none ||
        checked_sub(sections.front().offset, removed, cursor) != BinaryError::none) reject(Code::resource_limit);
    for (auto& item : plan.sections) {
        item.offset = cursor;
        if (checked_add(cursor, item.original.length, cursor) != BinaryError::none || cursor > limit)
            reject(Code::resource_limit);
    }
    plan.output_bytes = cursor;
}

void verify(const DocumentReader& input, std::span<const std::byte> source,
            ContainerExtraction& result, const ExtractionOptions& options) {
    auto& plan = result.plan;
    const auto output = checked(DocumentReader::open_memory(result.bytes, options.limits));
    const auto graph = checked(output.section_dependencies(options.max_references));
    if (result.bytes.size() != plan.output_bytes ||
        output.sections().size() != plan.sections.size() || graph.edges != plan.dependencies.edges ||
        !std::ranges::equal(input.features(), output.features(), [](const auto& x, const auto& y) {
            return x.id == y.id && x.required == y.required && x.payload == y.payload;
        })) reject(Code::invalid_structure);
    for (std::size_t i = 0; i < plan.sections.size(); ++i) {
        spend(options.limits.context);
        const auto& a = plan.sections[i].original;
        const auto& b = output.sections()[i];
        // Both readers checked all contiguous extents against these memory spans.
        if (plan.sections[i].offset != b.offset || a.id != b.id || a.profile != b.profile || a.required != b.required ||
            a.encrypted != b.encrypted || a.length != b.length ||
            !std::ranges::equal(source.subspan(a.offset, a.length),
                                std::span{result.bytes}.subspan(b.offset, b.length))) {
            reject(Code::invalid_structure, a.id);
        }
    }
}
} // namespace

DocumentResult<ContainerExtraction> extract_container(
    std::span<const std::byte> source, std::span<const Id> ids, ExtractionOptions options) {
    return detail::translate_document_result([&]() -> DocumentResult<ContainerExtraction> {
        auto& limits = options.limits;
        const auto& context = limits.context;
        detail::context_checkpoint(context);
        if (ids.empty()) reject(Code::invalid_structure);
        const bool authenticated = options.relocation == SectionRelocationPolicy::preserve_authenticated;
        if (!authenticated) limits.section_key = {};
        const auto reader = checked(DocumentReader::open_memory(source, limits));
        if (reader.profile() != Profile::container) reject(Code::invalid_structure);
        for (const auto& section : reader.sections()) {
            // Unknown optional profiles would be skipped during graph validation.
            if (section.encrypted && (!authenticated || !detail::known_profile(section.profile)))
                reject(Code::unsupported_feature, section.id);
        }
        ContainerExtraction result{};
        auto& plan = result.plan;
        plan.source_bytes = source.size();
        plan.dependencies = checked(reader.section_dependencies(options.max_references));
        plan.allocation = acquire(context);
        auto scratch = acquire(context);
        std::vector<ContainerMutation> removals;
        reserve(removals, reader.sections().size(), scratch);
        select_sections(reader.sections(), ids, options, plan, removals);
        relocate(reader, plan, options.max_output_bytes);
        result.bytes = checked(mutate_container(source, removals, {}, WidthGrowthPolicy::reject,
                                                options.max_output_bytes, limits));
        result.allocation = acquire(context, result.bytes.capacity());
        verify(reader, source, result, options);
        detail::context_checkpoint(context);
        return result;
    });
}

DocumentResult<ExtractionPlan> plan_container_extraction(
    std::span<const std::byte> source, std::span<const Id> ids, ExtractionOptions options) {
    auto result = extract_container(source, ids, std::move(options));
    if (auto* error = std::get_if<DocumentError>(&result)) return std::move(*error);
    return std::move(std::get<ContainerExtraction>(result).plan);
}

DocumentResult<ExtractionPlan> publish_container_extraction(
    const std::filesystem::path& path, std::span<const std::byte> source,
    std::span<const Id> ids, ExtractionOptions options) {
    return detail::translate_document_result([&]() -> DocumentResult<ExtractionPlan> {
        auto result = checked(extract_container(source, ids, options));
        if (auto error = publish_snapshot(path, result.bytes, std::move(options.limits))) return *error;
        return std::move(result.plan);
    });
}

} // namespace ddm
