// SPDX-License-Identifier: LGPL-3.0-only
#include "ddm/merge.hpp"
#include "ddm/storage.hpp"
#include "ddm/binary.hpp"
#include "section_remap.hpp"
#include "error_boundary.hpp"
#include "header.hpp"

namespace ddm {
namespace {
using Id = std::uint64_t;
using Bytes = std::span<const std::byte>;
using Code = DocumentErrorCode;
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

Lease acquire(const Context& ctx, std::size_t bytes = 0) {
    auto [status, lease] = Lease::acquire(ctx, bytes);
    detail::require_status(status);
    return std::move(lease);
}

template<class T>
void reserve(std::vector<T>& v, std::size_t count, Lease& lease) {
    if (count > v.max_size()) reject(Code::resource_limit);
    detail::require_status(lease.add(count * sizeof(T)));
    v.reserve(count);
}

void step(const Context& ctx) {
    if (ctx) detail::require_status(ctx->charge_work(1));
}

DocumentReader open_input(Bytes input, const ReadLimits& limits, bool authenticated) {
    auto reader = checked(DocumentReader::open_memory(input, limits));
    if (reader.profile() != Profile::container) reject(Code::invalid_structure);
    if (!reader.features().empty()) reject(Code::unsupported_feature);
    for (const auto& section : reader.sections()) {
        step(limits.context);
        if ((section.encrypted && !authenticated) || !detail::known_profile(section.profile))
            reject(Code::unsupported_feature, section.id);
    }
    return reader;
}

// Each original ID appears at most once per validated directory. Adjacent
// duplicates identify conflicts. The free-ID cursor never moves backwards.
std::vector<detail::SectionRename> assign_ids(
    const DocumentReader& left, const DocumentReader& right, std::size_t count,
    const MergeOptions& options, Lease& scratch) {
    const auto& ctx = options.limits.context;
    auto temporary = acquire(ctx);
    std::vector<Id> ids;
    reserve(ids, count, temporary);
    for (auto entries : {left.sections(), right.sections()})
        for (const auto& entry : entries) ids.push_back(entry.id);
    std::ranges::sort(ids, {}, [&](Id id) { step(ctx); return id; });
    std::vector<detail::SectionRename> changes;
    reserve(changes, std::min(left.sections().size(), right.sections().size()), scratch);
    Id next = 1;
    std::size_t cursor = 0;
    for (std::size_t i = 1; i < ids.size(); ++i) {
        step(ctx);
        if (ids[i] != ids[i-1]) continue;
        if (options.reject_collisions) reject(Code::conflict, ids[i]);
        while (cursor < ids.size() && ids[cursor] <= next) {
            step(ctx);
            if (ids[cursor++] == next) ++next;
        }
        // next is bounded by the number of sections, even with UINT64_MAX IDs.
        changes.push_back({ids[i], next++});
    }
    return changes;
}

SectionGraph combined_graph(const SectionGraph& left, const SectionGraph& right,
                            detail::Renames changes, const MergeOptions& options) {
    const auto& ctx = options.limits.context;
    SectionGraph result{acquire(ctx), {}};
    std::size_t count = 0;
    if (checked_add(left.edges.size(), right.edges.size(), count) != BinaryError::none ||
        count > options.max_references) reject(Code::resource_limit);
    reserve(result.edges, count, result.allocation);
    result.edges.insert(result.edges.end(), left.edges.begin(), left.edges.end());
    for (const auto& edge : right.edges) {
        step(ctx);
        result.edges.push_back({detail::renamed(changes, edge.source), detail::renamed(changes, edge.target)});
    }
    std::ranges::sort(result.edges, {}, [&](SectionEdge edge) { step(ctx); return edge; });
    return result;
}

std::size_t reference_width(Id section, const SectionGraph& graph, detail::Renames changes) {
    auto it = std::ranges::lower_bound(graph.edges, section, {}, &SectionEdge::source);
    Id largest = 0;
    for (; it != graph.edges.end() && it->source == section; ++it)
        largest = std::max(largest, detail::renamed(changes, it->target));
    return min_uint_width(largest);
}

void verify(ContainerMerge& merge, std::span<const ContainerSection> staged, const MergeOptions& options) {
    const auto reader = checked(DocumentReader::open_memory(merge.bytes, options.limits));
    const auto graph = checked(reader.section_dependencies(options.max_references));
    if (reader.sections().size() != staged.size() || graph.edges != merge.plan.dependencies.edges)
        reject(Code::invalid_structure);
    for (std::size_t i = 0; i < staged.size(); ++i) {
        step(options.limits.context);
        const auto& a = staged[i];
        const auto& b = reader.sections()[i];
        if (a.id != b.id || a.profile != b.profile || a.required != b.required || a.encrypted != b.encrypted ||
            b.length != a.document.size() ||
            !std::ranges::equal(a.document, std::span{merge.bytes}.subspan(b.offset,b.length)))
            reject(Code::invalid_structure, a.id);
        merge.plan.sections[i].result = b;
    }
    merge.plan.output_bytes = merge.bytes.size();
}
} // namespace

DocumentResult<ContainerMerge> merge_containers(Bytes base, Bytes incoming, MergeOptions options) {
    return detail::translate_document_result([&]() -> DocumentResult<ContainerMerge> {
        auto& limits = options.limits;
        const auto& ctx = limits.context;
        detail::context_checkpoint(ctx);
        const bool authenticated = options.relocation == SectionRelocationPolicy::preserve_authenticated;
        if (!authenticated) limits.section_key = {};
        limits.blob_key = {};
        const auto left = open_input(base, limits, authenticated);
        const auto right = open_input(incoming, limits, authenticated);
        std::size_t count = 0;
        if (checked_add(left.sections().size(), right.sections().size(), count) != BinaryError::none ||
            count > limits.max_fields) reject(Code::resource_limit);
        // Require disjoint IDs before consulting keys. The 1.1 AAD binds
        // section identity, profile and flags, but excludes physical offsets.
        if (std::ranges::any_of(left.sections(), &SectionInfo::encrypted) ||
            std::ranges::any_of(right.sections(), &SectionInfo::encrypted))
            options.reject_collisions = true;
        auto scratch = acquire(ctx);
        const auto changes = assign_ids(left, right, count, options, scratch);
        const auto a = checked(left.section_dependencies(options.max_references));
        const auto b = checked(right.section_dependencies(options.max_references));
        ContainerMerge result{};
        auto& plan = result.plan;
        plan.base_bytes = base.size();
        plan.incoming_bytes = incoming.size();
        plan.collisions = changes.size();
        plan.dependencies = combined_graph(a, b, changes, options);
        plan.allocation = acquire(ctx);
        reserve(plan.sections, count, plan.allocation);
        std::vector<ContainerSection> staged;
        std::vector<std::vector<std::byte>> rewritten;
        reserve(staged, count, scratch);
        if (!changes.empty()) reserve(rewritten, right.sections().size(), scratch);
        auto remaining = options.max_staging_bytes;
        for (bool second : {false,true}) {
            const auto& reader = second ? right : left;
            for (const auto& entry : reader.sections()) {
                step(ctx);
                auto data = (second ? incoming : base).subspan(entry.offset, entry.length);
                if (second && !changes.empty() && entry.profile != static_cast<unsigned>(Profile::container)) {
                    const auto child = checked(right.section(entry.id));
                    if (!child || child->profile() != Profile::standard || child->root_kind() != RootKind::fields ||
                        !child->features().empty()) reject(Code::unsupported_feature, entry.id);
                    auto& payload = rewritten.emplace_back(checked(detail::remap_field_child(
                        *child, data, changes, reference_width(entry.id,b,changes), remaining, limits)));
                    if (payload.capacity() > remaining) reject(Code::resource_limit);
                    detail::require_status(scratch.add(payload.capacity()));
                    remaining -= payload.capacity();
                    data = payload;
                }
                const auto id = second ? detail::renamed(changes,entry.id) : entry.id;
                staged.push_back({id,static_cast<std::uint8_t>(entry.profile),entry.required,data,entry.encrypted});
                plan.sections.push_back({second,entry,{}});
            }
        }
        result.bytes = checked(encode_container(staged,options.max_output_bytes,limits));
        result.allocation = acquire(ctx,result.bytes.capacity());
        verify(result,staged,options);
        detail::context_checkpoint(ctx);
        return result;
    });
}

DocumentResult<MergePlan> plan_container_merge(Bytes base, Bytes incoming, MergeOptions options) {
    auto result = merge_containers(base,incoming,std::move(options));
    if (auto* error = std::get_if<DocumentError>(&result)) return std::move(*error);
    return std::move(std::get<ContainerMerge>(result).plan);
}

DocumentResult<MergePlan> publish_container_merge(
    const std::filesystem::path& path, Bytes base, Bytes incoming, MergeOptions options) {
    return detail::translate_document_result([&]() -> DocumentResult<MergePlan> {
        auto result = checked(merge_containers(base, incoming, options));
        if (auto error = publish_snapshot(path, result.bytes, std::move(options.limits))) return *error;
        return std::move(result.plan);
    });
}

} // namespace ddm
