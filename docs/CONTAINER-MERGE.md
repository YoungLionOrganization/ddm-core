# DDM-07 · Merging two ContainerDDM files

## 4.3.6.2.1 · Installed C++20 interface

Link DDM::Core. Keep both input spans alive and immutable for each call.
The output is a new 1.1 container. A destination must be a fresh path in
a trusted directory.

```cpp
#include <ddm/merge.hpp>

ddm::DocumentResult<ddm::MergePlan> combine(
    std::span<const std::byte> base, std::span<const std::byte> incoming,
    const std::filesystem::path& destination) {
    ddm::MergeOptions options;
    options.limits.context = ddm::OperationContext::create(
        {.max_live_allocated_bytes = 64 << 20, .max_temp_storage_bytes = 8 << 20});
    options.max_output_bytes = 8 << 20;
    options.max_staging_bytes = 16 << 20;
    auto preview = ddm::plan_container_merge(base, incoming, options);
    if (auto error = std::get_if<ddm::DocumentError>(&preview)) return *error;
    return ddm::publish_container_merge(destination, base, incoming, options);
}
```

Use merge_containers for an in-memory ContainerMerge with bytes and plan.
All calls validate both inputs independently, build the candidate and
verify it. Preview releases the candidate without writing. Publication
recomputes the plan and calls [publish_snapshot](PUBLICATION.md). It
cannot replace an existing file and makes no directory durability promise.
A report is never accepted as input for a later operation.

## Identity and reference behavior

The plan lists the base directory then the incoming directory, each in
source order. Each MergedSection has a side indicator and original/result
SectionInfo with ID, profile, flags, absolute offset and stored length.
The report also owns the output dependency pairs and all three file sizes.

Reserve the union of both original ID sets, including zero. In ascending
order of colliding IDs, assign the incoming entry the smallest free positive
ID. Base and disjoint IDs stay fixed. Equal payloads remain separate.
For example, base {7, 0} and incoming {7, 1, 0} produce {7, 0, 3, 1, 2}.
Sorting and a monotone cursor avoid a bitmap sized by the largest ID.
With reject_collisions set, conflict reports the first colliding ID in
path.section_chain. An independently dangling reference fails validation
even if the other file contains its missing target.

src/merge.cpp builds the expected graph from both validated input graphs.
It changes both ends of incoming edges. src/writer.cpp and src/reencode.hpp
use the sorted mapping only on typed REFERENCE values in the incoming
scope. The child retains its widths except when REF_WIDTH must grow.
Enclosing lengths are rewritten and an insufficient LEN slot produces
invalid_width. The parent writer plans its own widths. Before returning,
the reader validates the result and compares the resulting graph, ordered
IDs, flags, profiles, sizes and every staged payload. Directory validation
checks contiguous extents. The report exposes the resulting offsets.

| Input | Policy |
| --- | --- |
| Base children | Keep validated known plaintext sections byte-for-byte with unchanged IDs. |
| Incoming without collisions | Keep validated known plaintext sections byte-for-byte. |
| Incoming with collisions | Re-encode StandardDDM field roots with built-in declarations and no feature envelopes. Reject opaque values. This applies to every incoming field root because a target elsewhere may have moved. |
| Nested ContainerDDM | Copy the complete child. Inner references stay in their own namespace. |
| Other incoming profiles with collisions | Return unsupported_feature, including schema and list roots. |
| Unknown directory profiles or parent features | Reject before emission. |
| Encrypted direct entries | Reject by default. [DDM-08](AUTHENTICATED-RELOCATION.md) permits opt-in relocation for disjoint directories with stable IDs. |

The versioned contract covers immediate section roots. General object
identity, external resources, authenticated ID changes and cross-container
wire references remain open under WD-007, WD-008 and 4.3.6.4.

## Resource model

ReadLimits controls input bounds, parser work and depth. max_fields also
caps the combined section count. max_references defaults to one million
per graph before deduplication. Both the staging and output caps default
to 64 MiB. Staging bounds the remaining capacity for rewritten children
and their per-child encoding scratch. Set an OperationContext to bound
aggregate work, live memory, reference steps and publication storage.
Graph discovery, rewriting, verification and publication all contribute.
Preview followed by publication consumes work for both calls.

Reports and byte results are move-only and hold allocation leases. Destroy
them to release live charges. The counters measure library accounting,
excluding allocator overhead, external input buffers and OS caches. The
algorithm holds the full output in memory. ID assignment takes O(S log S)
time and O(S) storage for S sections. Graph sorting, payload validation
and re-encoding have additional costs.

## Evidence

Assignment 2295ef2, tested core
`15b24c33d08d4173e880c24e1f843e45082e3a6dcfbd954a94d66e5d0f709c5d`.
The section-root rule comes from ddm-spec BOOTSTRAP-DRAFT.md and
FORMAT-1.1.md at
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
[tests/container_examples.hpp](../tests/container_examples.hpp) uses
STD-FIELD-001 from ddm-conformance standard-field.md at
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.

[tests/merge.cpp](../tests/merge.cpp) uses independently assembled
directories. The 84-byte base contains section 9 with age 21. The 114-byte
incoming file contains 7 pointing to 9 with age 20. The expected 180-byte
file places IDs 9, 7 and 1 at offsets 33, 94 and 119. Changing byte 118 to
9 yields a structurally valid reference to the wrong child. The exact
comparison and typed reads distinguish the two results. Locally generated
tests add self-links, cycles, two-byte widening, repeated tuple links,
unchanged BYTES, overflow, nested scope isolation, strict rejection,
canceled staging, bounded retry and destination preservation.

On Linux x86-64 GCC 14.2 run twice with fresh directories, using ON and
then OFF. The scale measurement uses ON.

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
"$d/core/ddm-test-merge" "$d/merge" 8192
make test-merge CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
```

Both configurations passed 17/17 CTests and 4/4 installed consumer tests.
The strict Make check at b537860 passed with 64 collisions. In a disposable
installed test copy, changing only the last required flag in the expected
directory from 1 to 0 (replace `1,1,1,119,61` with `1,1,0,119,61`) failed
at `independent 180-byte export` before file creation.

Two identical 573,460-byte inputs produced 16,384 entries, 8,192
collisions and 1,146,900 output bytes. The context charged 1,522,689 work
units and 18,235,085 peak live bytes under a 32 MiB cap. Live charges
returned to zero. This measurement covers identical field roots without
references. The smaller cyclic examples exercise actual remapping.

For each installed package, follow the adapter build and commands in
[DDM-06 reproduction](CONTAINER-EXTRACTION.md#reproduction) with the DDM-07
core and corpus revisions above. The two provider runs each passed 397
cases with zero skips, 19 lazy checks, 19 mapped and 19 buffered checks
and 35 large Blob cases per worker count (1 and 4). Mapping disabled
uses buffered fallback. The new merge oracles are local tests and do
not extend the external corpus or confer general profile approval.
