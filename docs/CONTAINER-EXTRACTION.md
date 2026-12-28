# DDM-06 · Exporting a ContainerDDM subset

A raw section can contain a REFERENCE that only its parent can resolve.
Export a container with the referenced sections when the recipient needs
to open the result independently. For example, selecting section 7 in the
[byte fixture](../tests/extraction.cpp) also selects section 9. Section 4
is unrelated and drops out. The 120-byte file becomes 114 bytes. The
target starts at byte 53 instead of 59 and keeps its ID, 9.

## Installed C++20 API

Link DDM::Core. Keep the supplied memory immutable and alive for each
call. All three operations return an owning result or DocumentError.

```cpp
#include <ddm/extraction.hpp>

ddm::DocumentResult<ddm::ExtractionPlan> export_seven(
    std::span<const std::byte> source, const std::filesystem::path& destination) {
    const std::uint64_t roots[] = {7};
    ddm::ExtractionOptions options;
    options.limits.context = ddm::OperationContext::create(
        {.max_live_allocated_bytes = 32 << 20, .max_temp_storage_bytes = 8 << 20});
    options.max_output_bytes = 8 << 20;
    options.max_references = 10000;
    auto preview = ddm::plan_container_extraction(source, roots, options);
    if (auto error = std::get_if<ddm::DocumentError>(&preview)) return *error;
    return ddm::publish_container_extraction(destination, source, roots, options);
}
```

Use extract_container for an in-memory result with both bytes and plan.
Preview computes and verifies a complete candidate in memory, then drops
the bytes. Neither preview nor memory export writes to disk. Publication
recomputes everything and calls [publish_snapshot](PUBLICATION.md) at a
fresh path. A stale report confers no authority. Existing files cause
destination_exists. This API makes no directory durability guarantee.

## 4.3.5 · Discovery

DocumentReader::section_dependencies validates the full container and
returns sorted, unique (source, target) pairs. Look up isolated nodes in
sections(). The collector in src/document.cpp observes the same decoded
IDs that the existing reader checks against the immediate parent.
Only direct children of the queried container contribute edges. An inner
container has a separate graph even if it reuses the same numbers.
Validation descends through containment and never follows reference cycles.

Repeated edges are valid. Self-edges and cycles are retained. Duplicate
directory IDs, malformed extents and dangling IDs fail. A reference to an
unknown profile fails with unsupported_feature. The reader reports the
section chain for failures inside a child when available. Even a corrupt
known child outside the requested subset fails validation.

## 4.3.6.1 and 4.3.6.3 · Selection and movement

src/extraction.cpp indexes IDs and walks an iterative queue seeded in
directory order. Each section enters at most once. A reference to a root
from elsewhere does not pull in its source. Empty, repeated or missing
root selections return invalid_structure. With require_complete enabled
the first omitted dependency produces constraint_violation and identifies
the needed ID in path.section_chain. The default includes transitive
targets. Required flags describe how a reader handles an entry that is
present. An unrelated required entry is eligible for omission.

The plan owns the retained edges and a directory-ordered list. Each item
contains original SectionInfo, new offset and requested status. Its
length stays fixed. Compute the contracted directory and all new extents
before emission. The existing mutation writer produces a 1.1 parent with
unchanged width slots. On reopening, compare sizes, offsets, IDs, profiles,
flags, payload bytes, feature envelopes and the retained graph. Local
registries, defaults and inner directories travel as complete child bytes.

Unknown optional sections may be selected as opaque bytes. No hidden
dependencies can be inferred from them or from optional feature payloads.
Unknown required sections fail. Extraction rejects encrypted directory
entries at the outer level before key lookup and disables section keys
during nested validation. It does not relocate authenticated objects or
provide ID remapping, merge, external lookup or inheritance. WD-007 and
WD-008 remain open.

## Limits

ReadLimits controls source size, parser allocation, node and depth limits.
The default output cap is 64 MiB. The default graph limit is one million
decoded references per graph before deduplication. Repeated references
consume budget. The graph stores up to that many pairs before sorting.
Selection uses linear auxiliary storage in the number of sections.
For S sections and R decoded references, the additional sorting and
selection work is O((S + R) log(S + R + 1)). Parsing, copying and full
verification add separate costs.

Pass a shared OperationContext for cumulative work, reference steps,
output, cancellation and staging limits. Graph discovery, traversal and
candidate discovery all consume reference steps. A preview followed by
publication consumes work twice. Allow space for both the retained preview
and new result if both are live. Move-only graph, plan and byte results
hold allocation leases. Their release returns charged live storage.
Counters describe library charges, excluding allocator overhead and OS
caches. They are not process RSS measurements.

## Reproduction

The assignment is preserved at c875377. Tested core revision
`668571ddfadd700f61a33aae0cdc8e48240433cb2c58516f79201eef8d8dda97`.
The grammar is ddm-spec BOOTSTRAP-DRAFT.md (section-root references)
and FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
The independent inputs are ddm-conformance standard-field.md and
container-encrypted.md at
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.
The hand-computed directories and reference child are local oracles.
Mixed SchemaDDM, nested tuple, two-byte REF, cycles and stress inputs
are locally constructed tests. The external corpus remains unchanged.

On Linux x86-64 GCC 14.2, run with flag ON and again with OFF using a
fresh directory. The large measurement uses ON.

```sh
flag=ON
d=$(mktemp -d)
cmake -S . -B "$d/core" -DCMAKE_BUILD_TYPE=Release \
  -DDDM_WITH_OPENSSL=$flag -DDDM_WITH_ZSTD=$flag -DDDM_WITH_DEFLATE=$flag -DDDM_ENABLE_MMAP=$flag
cmake --build "$d/core" -j4
ctest --test-dir "$d/core" --output-on-failure
cmake --install "$d/core" --prefix "$d/pkg"
cmake -S tests/consumer -B "$d/client" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$d/pkg"
cmake --build "$d/client" -j3
ctest --test-dir "$d/client" --output-on-failure
"$d/core/ddm-test-extraction" "$d/chain" 16384
make test-extraction CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
```

Both builds passed 16/16 CTests and 3/3 installed consumer tests. The
strict Make run passed with 128 retained sections. In a disposable copy
of tests/extraction.cpp change the target entry in expected from
`9,1,1,53,61` to `9,1,0,53,61`. This flips one required flag while leaving
a valid file. Rebuilding the installed client produced the expected
`independent 114-byte export` failure before any publication.

The large run retained 16,384 sections and 16,383 edges from a 622,714-byte
source. The result occupied 622,644 bytes. The shared context recorded
2,273,419 work units and a peak 13,671,231 charged bytes under a 32 MiB
live limit. The live charge returned to zero. Separate failure tests
verified cancellation during staging, a 113-byte denial, successful
114-byte retry, preserved input, existing destination and no residue.

For each install build the pinned conformance tools/adapter with
DDM_BLOB_CASES, DDM_MAPPED_CASES and DDM_LAZY_CASES enabled. Use the
core and corpus revisions above. The following commands run inside that
checkout with pkg and ad set to the install and adapter build directories.
Use an empty providers array for OFF and distinct report paths per build.

```bash
providers=(--openssl --zstd --deflate)
python3 tools/lazy_cases.py "$ad/ddm-lazy-adapter"
python3 tools/mapped_cases.py "$ad/ddm-mapped-adapter" "$core" "$corpus" "$d/mapped.json"
python3 tools/blob_cases.py "$ad/ddm-blob-adapter" "$core" "$corpus" "$d/blob.json" --large "${providers[@]}"
python3 tools/run_vectors.py --verify-providers "${providers[@]}" --cli "$pkg/bin/ddm-inspect" \
  --adapter "$ad/ddm-conformance-adapter" --implementation-revision "$core" --report "$d/cases.json"
```

Each configuration passed all 397 scenarios with no skips, 19 lazy checks,
19 observations per mapped/buffered mode and 35 Blob checks at each worker
count (1 and 4). Mapping disabled exercised buffered fallback. These runs
cover regressions in the existing corpus. The new subset checks live in
ddm-core and do not expand the independent profile approval.
