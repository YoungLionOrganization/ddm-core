# Implementation status

This is the technical audit baseline for core commit `35363e92c63fdf4eaed8ea7994b5e0d14a31dd3df8ddc314a5e64555c41fe33b`.
It compares the public headers, implementations, executable tests, draft
wire rules and release tooling at that revision. Record later implementation
changes and their verification below so this baseline remains reproducible.
The companion revisions inspected are [ddm-spec `741201b`][spec] and
[ddm-conformance `e143653`][conformance].

## Current implementation

| Area | Status | Verified implementation and remaining work |
| --- | --- | --- |
| StandardDDM | PARTIALLY_IMPLEMENTED | Enumerate document-local field declarations and resolve nested records from the required list-registry descriptor. Atomically declare IDs, rename declarations and update root payloads. Replace values along registered RECORD paths while preserving siblings, dynamic type tags, source widths and optional envelopes. Explicit metadata width changes rewrite nested framing with unchanged field identities. Required type registries persist namespaced scalar and compound definitions. Standalone list modes 0–4 support guarded edits and compatible width growth. |
| SchemaDDM | PARTIALLY_IMPLEMENTED | Inspect physical mode and fields separately from the logical revision. Apply required, nullable, type, length, item-count and exact numeric constraints to selected records. Hybrid mode 12 combines presence and validity planes, bounded slots and overflow. Migration matches field IDs across revisions and preserves absent, explicit NULL and empty values. Independent fixtures cover both behaviors. Migrate built-in compound framing and its defaults across metadata widths. The file catalog persists independent physical layout IDs and revisions for zero-record descriptors. [DDM-05](SCHEMA-MIGRATION.md) verifies and publishes migrations to a fresh path. Catalog policy metadata, reference remapping and mixed physical layouts within one file remain open. |
| PackedDDM | PARTIALLY_IMPLEMENTED | A pinned vector now asserts exact writer bytes for fixed sequences. General arbitrary-width packing, frame-of-reference encoding and workload-aware layout selection remain open. |
| ContainerDDM | PARTIALLY_IMPLEMENTED | Insert, replace, remove and reorder stored sections by ID, preserving opaque payloads. Generated field children validate references in the finished parent. Independent vectors check directory writing and authentication. [DDM-06](CONTAINER-EXTRACTION.md) exports verified subsets with transitive section dependencies. [DDM-07](CONTAINER-MERGE.md) handles incoming section ID collisions for StandardDDM field roots. [DDM-08](AUTHENTICATED-RELOCATION.md) moves authenticated envelopes with stable IDs. Cross-container object identities and authenticated ID rewrites remain open. |
| ImmutableDDM | PARTIALLY_IMPLEMENTED | Store fixed-size SHA-256-addressed blocks, reuse existing identities, persist the manifest and verify Merkle roots before restoring a fresh snapshot. File capture and restore transfer one block at a time. Restoration validates the complete staged DDM file before publication. Snapshot naming, retention, catalog operations and safe garbage collection remain open. |
| DeltaDDM | PARTIALLY_IMPLEMENTED | Generate smaller patches for distant equal-width replacements and compact verified chains. Independent vectors cover application and rejection of invalid digests. Streaming file creation and application hash the inputs and validate output before publication. Streaming creation compares bounded multi-range edits with a single changed interval. Registered StandardDDM root fields support guarded SET, REMOVE, ADD and SUBTRACT with snapshot or ordered evaluation. A persistent semantic patch format and nested collection paths remain open. |
| LazyDDM | PARTIALLY_IMPLEMENTED | The independent adapter exercises sequential prefetch, cache hits and the retained-byte cap. See DDM-01 below for section caching, bounded views and explicit resolution. |
| MappedDDM | PARTIALLY_IMPLEMENTED | Fixed-record field views retain shared or mapped backing. The adapter checks mapped payload lifetime after the reader is destroyed. See DDM-02 for window limits, retained snapshots, numeric decoding and platform-specific publication policies. |
| BlobDDM | PARTIALLY_IMPLEMENTED | Stream selected logical ranges with per-chunk integrity checks. Raw, Zstd, LZ4 and zlib-wrapped DEFLATE codecs support stored, decoded and expansion caps. Mode 13 authenticates chunk identity, placement and framing with AES-256-GCM before decoding. Authenticated writing uses the same framing with seekable or nonseekable streams. Mode 10 edits stage a fresh validated snapshot and retain untouched frames. Authenticated mutation and key rotation remain open under WD-029. |
| Common core | PARTIALLY_IMPLEMENTED | Reader opens and nested validation charge metadata, indexes and buffers against a cumulative allocation budget. Parser, Blob streams and staged delta generation share checked stream transfers. Wider operation accounting and a common source/sink contract for other paths remain open. Arbitrary-width magnitude cursors do checked native narrowing. Typed numeric bridges support exact INT, UINT and DECIMAL comparison. Canonical byte ordering and SHA-256 hashing use explicit reader context. Scalar custom canonical nodes use namespace, stable ID and type revision. Inheritance, retired identities, stable compound identities and digital signatures remain open. |
| Publication | PARTIALLY_IMPLEMENTED | [DDM-04](PUBLICATION.md) records private staging, concurrency, fault injection and Linux crash simulation. Device-level power loss and cross-platform persistence remain unverified. |
| Conformance | PARTIALLY_IMPLEMENTED | The pinned corpus contains 397 executable scenarios in each provider configuration. Independent fixtures verify scalar custom identity across local IDs, nested width changes, and schema catalog reading and exact writing in addition to earlier cases. The broader profile requirements above remain open. |
| Public release | BLOCKED | The release manifest still requires a reviewed passing report for nine profiles. The pipeline can package a source candidate. |

[Format revision](https://github.com/YoungLionOrganization/ddm-spec/tree/54794b8c401d15a8049cd33d59e1c215915940d66041fa10e52fe4c601215eaf) · [Conformance revision](https://github.com/YoungLionOrganization/ddm-conformance/tree/3c84407c7ff62ca948eea58a9975c09ce05c5a8d0960b76dfeb91efb8c39112b) · [Release gate](RELEASING.md)

### DDM-99 Scalar type registry merge (4.1.7.2.2)

At `d75e26f541e809f5423a786b9511e0efe93541482a0f2f8ef281676c2051a670`,
[merge_standard_types](SCALAR-REGISTRY-MERGE.md) merges a scalar
type table and selected custom fields between StandardDDM 1.1 field
roots. It checks registry expectations, explicit ID mappings, scalar
bases and identity tuples before returning a complete document. Schema
declarations and broader registry merging remain open in 4.1.7.2.

### DDM-98 Atomic local type declaration (4.1.7.2.1)

At `1673cf0a658c3ebd21aca91cbf6c5579d4c4b8589408ceced287c8c31ae90c0e`,
[declare_standard_types](TYPE-DECLARATIONS.md) adds local types and
optional new fields in a StandardDDM 1.1 field root. The writer checks
the expected registry identity and revision, rejects collisions and
validates the result including nested values. Schema declaration and
registry merging remain open in 4.1.7.2.

### DDM-97 Unused field removal (4.1.7.1.1)

At `7fc26d2d7221b9f15263149f7cb18357108332944b0aaaae638d9fcbcb25a3db`,
[remove_unused_fields](UNUSED-FIELDS.md) validates the complete
source and the unchanged body under the remaining declarations.
A live root or nested ID blocks the whole batch. Scope creation and
persistent retirement remain open in 4.1.7.1.

### DDM-96 Registry edits with opaque metadata (4.1.7.3)

At `13f14776d8ed423fa83c98579e83e2c533f57e2fa1c606bd6dda77017a28ae41`,
[edit_list_registry](LIST-REGISTRY-EDITS.md) appends declarations
and renames existing fields in 1.1 StandardDDM and PackedDDM lists.
Tests compare complete documents, including opaque envelopes and
unchanged list frames. Unsupported required descriptors and optional
ID collisions block edits. Scope lifecycle and registry merging remain open.

### DDM-95 Scoped registry lookup (4.1.5.4)

At `ea2013abf29bbf6556029bf613e937eee95321643bde068f547f00d3ab7c4444`,
[bind_field](FIELD-BINDINGS.md) resolves declarations in a reader
or an explicit section chain. Bindings keep registry and schema metadata
alive, expose the custom type identity and distinguish equal local IDs
in different scopes. Persistent inheritance and cross-document field
identity remain open under WD-005 and WD-006.

### DDM-94 Typed field lookup (10.2.6.1)

At `5e1a72ea617989fea270599489cb1551ef852921b417a1c73c13dab4c398045c`,
[resolve_field_path](TYPED-FIELD-PATHS.md) reads StandardDDM field
and collection paths using the editor's selectors. Tests cover retained
views, exact scalar identity, presence, stale type expectations, limits
and reuse across edits. Object, section and schema paths remain open.

### DDM-93 Exact arithmetic at nested paths (10.2.6.5)

At `98e723e5be8f73c18f4e424c0fc3b4c3d8ce0764498e83e31ca3573cc19e6016`,
[mutate_standard_nested](NESTED-ARITHMETIC.md) supports guarded addition
and subtraction on INT, UINT and DECIMAL leaves. Tests cover signed
and unsigned carries, scale alignment, metadata growth, stale guards
and atomic failure. Persistent patches remain open under WD-012.

### DDM-92 Field transaction publication and rollback (10.2.8.3)

At `abd430c73e4c9fd540ffd3934a6725995f0b75c8a6f2a7dfeca0e58c8e4aa044`,
[publish_field_transaction](FIELD-TRANSACTION-ROLLBACK.md) applies
ordered root edits and existing RECORD leaf replacements to a new
snapshot. Late guards, length overflow and injected write and link
failures left no partial target. The tests cover create-only publication.
Persistent semantic operations remain open under WD-012.

### DDM-91 Ordered root-field transactions (10.2.8.1)

At `497be40d60637740ee20a7154d580a51fe486a66540cb6cdd268d96fafbf4359`,
[apply_ordered_field_delta](ORDERED-FIELD-DELTA.md) accepts repeated
registered field IDs in caller order. It validates each private state
and returns only the final document. The installed tests cover both
StandardDDM versions, guard failures, rollback and cumulative limits.
The persistent semantic patch format remains open under WD-012.

### DDM-90 Streaming multi-range deltas (10.2.8.2)

At `712b6fce94578b5d0d6857ae1b999a621afce110b091dbe819e660f77f675570`,
[streaming delta generation](STREAMING-DELTA.md) retains distant equal
runs and resynchronizes after short shifts. A two-byte change spanning
80000 payload bytes produced a 163-byte patch. The writer retains the
single-interval fallback. Semantic transactions remain open under WD-012.

### DDM-89 BlobDDM snapshot edits from the CLI (13.3.5.2)

At `1102d124b8f4a7c28e98754e75159bdc0484cdebffae75c9b7ae77834f8e02f6`,
[ddm-inspect blob-splice](BLOB-SPLICE-CLI.md) edits logical bytes or
whole chunks in a mode 10 blob and validates the new snapshot before
publication. The installed tests verify exact frames, provider checks
and preservation of both inputs. Authenticated edits remain open under WD-029.

### DDM-88 SchemaDDM batch inspection CLI (13.3.4.6)

At `280126598a40314f95b2149417a1e2f562b701d6b70aceec7f79279537b19abf`,
[ddm-inspect schema-batch](SCHEMA-BATCH-CLI.md) verifies catalog bindings
and returns record ranges across separate files with optional frame bytes.
The installed tests cover all six inspection categories in 13.3.4.
Mixed layouts within one document remain open under WD-027.

### DDM-87 MAP inspection CLI (13.3.4.5)

At `7b555d990ebec96c1385c4c0cccb3a0d8ae362506c4acee15675de989dc6aa5e`,
[ddm-inspect map](MAP-INSPECTION.md) lists stored keys and selects
pairs by position or scalar identity in StandardDDM 1.1 fields and
StandardDDM or PackedDDM 1.1 list elements. It preserves stored widths
and registered value type IDs.

### DDM-86 Document-local registry CLI (13.3.4.4)

At `7a23b704fc4fb7decc7acab416d19712b437f3afea785777938f50abd45564b9`,
[ddm-inspect registry](REGISTRY-INSPECTION.md) lists field declarations
and custom type definitions after full validation. It supports field ID,
exact name and custom local type ID queries in the current document.

### DDM-85 ContainerDDM section inspection CLI (13.3.4.3)

At `853e10c0825491cb2c55ebca0a6b14365b5998e506d175d382340ff498ecd62f`,
[ddm-inspect sections](SECTION-INSPECTION.md) lists stored directory
entries or selects one ID without opening children. The dependency
query validates known children and returns sorted unique immediate
edges under a configurable reference limit.

### DDM-84 Catalog inspection CLI (13.3.4.2)

At `34fc33f27c9aa21b073d99032b646fb463ad84a31d11015f6aadb9ed12838e96`,
[ddm-inspect schema-catalog](SCHEMA-CATALOG-CLI.md) lists verified
layouts, finds physical matches and shows exact or latest descriptors.
Migration continues to require an explicit target key.

### DDM-83 Catalog migration CLI (13.3.5.1)

At `0315af7740e9c800b0632703da5ff1afb17dabb38e2cd011e8fcd859d28a881c`,
[ddm-inspect schema-migrate](SCHEMA-MIGRATION-CLI.md) verifies a selected
catalog migration in memory or publishes a fresh file. Both actions
report target sizes and stored cell counts.

### DDM-82 Schema inspection CLI (13.3.4.1)

At `b5896c83c0cef942204a37560e31f0cd88fa8eb86087bbd1b497e5e87196c283`,
[ddm-inspect schema](SCHEMA-INSPECTION.md) reports SchemaDDM 1.1
descriptors, physical field extents and mode 9 or 12 growth estimates.

### DDM-81 Block growth preview (7.1.8.5)

At `b2b02075a6ecca060defd88bd270bc8f9dde7c7c31abf5c715f780302e30200d`,
[preview_schema_overflows](SCHEMA-GROWTH-PREVIEW.md) reports per-field
capacities, gross slot growth, tail savings and projected size without
rewriting modes 9 and 12. Encoding and publication remain separate.

### DDM-80 Streaming batch field extents (7.1.9.7)

At `88d084ff364682c18d0bfe277c9af742c084c8ee4dce09bf8d3069966c4d3cce`,
[visit_records](SCHEMA-BATCH-VISITS.md) scans mixed files in order
with per-layout field positions and batch-wide early termination.
Single-document mixing remains open under WD-027.

### DDM-79 Retained batch pages (7.1.9.6)

At `00ee574aecfa891fd1fe1b0cb2ae228d4be2c7969d8a7422dc275c675e4a09da`,
[read_page](SCHEMA-BATCH-PAGES.md) retains complete encoded records
from separate verified files with bounded transfers and cleanup on
late failure. Single-document mixing remains open under WD-027.

### DDM-78 Batch record ranges (7.1.9.5)

At `dd5c6954fb40dbb29321a9d709bd770d0d7c9edf498c31818628e47b8d08f007`,
[range planning](SCHEMA-BATCH-RANGES.md) maps a global row interval
to complete records in separate files under segment and byte limits.
Mixed layouts within one document remain open.

### DDM-77 Mixed-layout file batches (7.1.9.4)

At `14b330d7a52e51fa249ccff55e18a7336d925df393439a9789431f74fdc162a9`,
[batch access](SCHEMA-BATCH.md) validates separately stored blocks
against exact keys and locates global rows across physical revisions.
Mixed layouts within one document remain open.

### DDM-76 Reverse physical layout lookup (7.1.9.3)

At `e9f9a8ac7c84a2be64af16f363ba9894e0de230e130dec402da194b583a8e851`,
[reverse lookup](SCHEMA-REVERSE-LOOKUP.md) validates a block and returns
all catalog keys with matching descriptors and feature envelopes.
Mixed layouts within one document remain open.

### DDM-75 Verified physical layout inventory (7.1.9.2)

At `f52415bab1f9b897986259ebd328cbe4b1cdb762fdf631a7f82e776a5cd1ce65`,
[layout inventory](SCHEMA-INVENTORY.md) verifies all matching physical
revisions and returns ordered keys, modes and field counts. Mixed
layouts within one document remain open.

### DDM-74 Latest physical layout (7.1.9.1)

At `9bd898887e2cd1aecf9b63e189e682cb4a63a99aa388664519f03628b2b63267`,
[bounded catalog lookup](LATEST-SCHEMA-LAYOUT.md) returns the complete
key and verified descriptor for the highest matching physical revision.
Mixed layouts within one document remain open.

### DDM-73 Automatic overflow discovery (7.1.8.4)

At `65173d7671c240f265284e7c959c53f11279b81fc1167136595b7b49936f624e`,
[overflow discovery](OVERFLOW-DISCOVERY.md) fits every overflowing
column in one mode 9 or 12 document. The caller bounds both new
capacities and gross added slot bytes. Wider 7.1.8 remains open.

### DDM-72 Multi-field capacity fitting (7.1.8.3)

At `4a36d6ee4198ff4a39c46df975e7244ef102d9a1b8db3f052c38598e21fb4628`,
[batch fitting](BATCH-BLOCK-FIT.md) sizes selected mode 9 and 12 fields
during one conversion. All columns must grow within their own ceilings
before encoding or publishing a fresh block. Wider 7.1.8 remains open.

### DDM-71 Hybrid block capacity (7.1.8.2)

At `8d808ebc8eb09ee749193c526f6ca25ef3c2a2411b19bfc3a971160c8897ebd3`,
[mode 12 fitting](HYBRID-BLOCK-FIT.md) preserves missing fields and
defaults, counts dynamic discriminators and distinguishes tagged NULLs
from bitmap NULLs. Both APIs matched the derived 58-byte result.

### DDM-70 Automatic block capacity (7.1.8.1)

At `7f3f29245c5769636723d9fb4313e0281e17447e8f49d0447ce1340a2c2239de`,
[mode 9 capacity fitting](SCHEMA-BLOCK-FIT.md) measures one column
during migration and publishes a validated snapshot. Both rows of
the two-tail fixture retained their second overflow payload.
Broader growth policies remain under 7.1.8.

### DDM-69 List layout conversion (6.2.7 and 6.2)

At `c1f4db44582a0567b6b357b12a7d63440157237490d1feb065ca29adf85aa1b2`,
[atomic list edits and the 6.2 review](LIST-LAYOUT-EDITS.md) cover
all 25 layout pairs across Standard modes 0–4. The independent
variable-to-fixed batch matched all 30 expected bytes. Both installed
libraries accepted a four-byte append to a three-byte fixed list
when the caller selected variable output.

### DDM-68 Nested list projection (6.2.6)

At `4a619a1db526003c213b83d84a10cd865ded32031e3052a81a97a730f7786395`,
[StandardDDM list projection](LIST-SCALAR-PATHS.md) verifies one item
in modes 0–4 and streams a selected scalar. Tests cover the independent
list registry, dynamic UNION selection, late sibling errors and an
8 MiB tuple child under a 4096-byte transfer limit.

### DDM-67 Verified field projection (6.1.8 and 6.1)

At `985d4e113d71950d5a65b75b5abe702ea619a11b585af070629355757e46c5da`,
[verified scalar projection and field-root review](VERIFIED-FIELD-PATHS.md)
cover selection and full nested validation on one forward cursor. Both
installed builds rejected an invalid sibling and a late duplicate SET
member after the requested value had been written.

### DDM-66 Storage recovery (5.2.8 and 5.2)

At `c627226a46d05f9ec014d9484926e54973cee76d4da434dd3f4046ba0ce63b72`,
[storage recovery tests and audit](STORAGE-RECOVERY.md) cover conditional
field rollback, interrupted writes and competing process recovery. Both
Linux configurations passed 30 repetitions of each publication test.

### DDM-65 Conditional Standard field transactions (5.2.7)

At `46a195e000f92c15eddd65824dbb4f8613a2e9fd0e9e2bfb411bd680a0f1f455`,
[conditional field commits](CONDITIONAL-FIELDS.md) compare the complete
snapshot under the POSIX mapped writer lock. Linux passed 50 repetitions
of publication_process with one writer paused at rename.
Windows rejects the conditional operation.

### DDM-64 Forward Blob transfers (5.2.6)

At `913186d47965cc4d93517775e16028cf85ada66e628d339b8a49cdc6aaceefa2`,
[exact Blob transfers](FORWARD-BLOB.md) report logical and encoded counts
and optional incremental SHA-256. The pipe example matched the independent
mode 10 fixture and recovered a cross-chunk range without seeking.

### DDM-63 Overflow compaction (5.2.5.3 and 5.2.5)

At `0a7ce9fce0f53d39a75b22e6e2add1e9dde9fb74bed5aa1119da180ae56f8eff`,
[OverflowStore compaction](OVERFLOW-COMPACTION.md) consolidates live payloads
and reports holes and copy cost. Both installed builds verified allocation,
identity, pin protection, reuse and rollback under memory limits.

### DDM-62 Overflow target lifetime (5.2.5.2)

At `610cae282effa312da94a3966ca987f4e8c31eb3901a4a60e893a17521b95952`,
[OverflowPin](OVERFLOW-LIFETIME.md) guards logical targets across moves.
Both installed builds rejected retired handles through 256 reuse rounds.
Compaction and fragmentation reporting remain open.

### DDM-61 Native overflow storage (5.2.5.1)

At `9f1a2cfeb08f1bb327ef4032fffe04f6a888fd6ffb43896247f3e5c637fc33c0`,
[OverflowStore](OVERFLOW-STORE.md) owns bounded extents and rejects stale
and foreign handles. Both installed builds passed the 1,024-step model
and failure tests. Release and compaction remain open.

### DDM-60 Segment publication (5.2.4.4 and 5.2.4)

At `fe4dd44eda1ed664051de9c3ce881955de91aa473b0c1bb1052fd5b56b5ac6cc`,
[publish_new_segment](SEGMENT-PUBLICATION.md) appends a required field
section to a new 1.1 container snapshot. Both configurations passed all
four growth policy regressions through source and installed clients.
WD-009 remains open for persisted decisions.

### DDM-59 Checked overflow and relocation (5.2.4.3)

At `634711a0f923d8c9f2fcc8571384ed06b43db558c91f371a3153c78a6c0a94c8`,
[capacity references](SCHEMA-RELOCATION.md) guard mode 9 and 12 edits.
Both installed builds rejected stale offsets and passed the exact spill
and compaction checks. WD-009 remains open for persisted policies.

### DDM-58 Physical capacity growth (5.2.4.2)

At `a15bb8bb50b85f995d024b2eecc4d7773e7fa7c89942131bb9120fdff1a59810`,
[mode 9 growth](SCHEMA-GROWTH.md) rewrites a single independent block
or publishes the next catalog layout revision. Both installed builds
verified the rebased tail and the old and new catalog entries. WD-009
remains open for persisted policies.

### DDM-57 Dynamic field growth (5.2.4.1)

At `d869313277b16e6dd4d882410cc7116262a84815e484ea152ad8edda48271a51`,
[replace_standard_fields](FIELD-GROWTH.md) checks each present root
STRING or BYTES payload independently of metadata widening. Both builds
passed the strict rejection and dynamic growth tests through the installed
API. WD-009 remains open for persisted policies.

### DDM-56 Standard field transaction (5.2.3)

At `190e9eae9e10da0fd606420ec08ca7ea63a0711c3fdbcffc23640b98bc3c773e`,
[commit_standard_fields](FIELD-TRANSACTION.md) plans a bounded batch
once, validates the staged file and atomically replaces the original.
Both configurations passed the rollback and installed consumer tests.
Callers control the directory and serialize writers.

### DDM-55 Storage integration (5.2.2.4 and 5.2.2)

At `db0f0562674c7b2f16977bc860954170ba7f639b4ef9cbec567a81f0d6ddaafb`,
[storage integration](STORAGE-INTEGRATION.md) covers retained reader
and lazy windows, bounded Blob output and staged Delta digest and copy
paths. Both provider configurations passed the source and installed
clients. Existing iostream paths remain supported.

### DDM-54 Seekable and forward-only streams (5.2.2.3)

At `11a81012538df05e03a25e510ce32ed780c6605415874b48da864933cf3529cc`,
[stream adapters](STREAM-ADAPTERS.md) expose checked seeks, bounds and
confirmed partial progress for input and output. Installed and source
clients passed in both configurations. Integration remains open in 5.2.2.4.

### DDM-53 File and mapped random access (5.2.2.2)

At `249aec5d684444de356bad2864393ceba9f8a355734f1aeeb160008f5a4c5882`,
[FileSource](FILE-SOURCE.md) shares a single handle and operation budget
across bounded sections. Both installed clients and source tests verified
mapped and buffered paths. Streams and parser integration remain open.

### DDM-52 Retained memory and bounded sections (5.2.2.1)

At `451446a633f52854b65e2c57be7ecaa389f4ec1330e1634a0cf51c6909eb1a6d`,
[MemorySource](MEMORY-SOURCE.md) retains shared bytes or an existing
view, checks nested extents and validates reads before copying. Source
and installed clients passed in both configurations. File and stream
adapters and integration remain open under 5.2.2.

### DDM-51 Shared encoding registry (5.1.3)

At `09ad7adac21c537cbf74d47318a1aad8ded7d4195b541e9593f929c9952bcfab`,
the [native registry](ENCODING-REGISTRY.md) describes eight transforms.
Preflight checks the concrete domain and plan against the same table
used for discovery. Both installed and source clients passed in both
provider configurations. WD-013 remains open.

### DDM-50 Width tables and prefix checkpoints (5.1.4)

At `3a544159ba1510bc1ff5d45e7e5cb4eef4f683ba048e956bb3ad72ad88c7f62f`,
[width tables](WIDTH-TABLES.md) validate exact payload sums and
checkpoint offsets once before bounded ordinal lookup. The caller
keeps the borrowed metadata stable. No persisted grammar was added.

### DDM-49 Physical access and shared encoding coverage (5.1.9.8, 5.1.9)

At `3057de5e33cb16c46ff40d90f7efbcb3359d55608724cfb1309823a2ad5686f4`,
[all eight checks](PHYSICAL-BENCHMARK.md#combined-519-verification)
passed in both configurations. The physical driver checks every
range, including sparse gaps, stored empty values and clipped tiles.
The inventory covers currently implemented shared encodings. Registry,
width table and signed packing work remain separate.

### DDM-48 Serialized sequence measurements (5.1.9.7)

At `044d143866f7bbe9e89611a918239c173dd819a1a550cfa86f9557003ad68a2e`,
[the sequence benchmark](SEQUENCE-BENCHMARK.md) compares eleven
profile/layout combinations with complete document checks. Specialized
sparse and tiled access measurements remain open under 5.1.9.

### DDM-47 Bit packing and frame measurements (5.1.9.6)

At `6e954a7d8412bc1f751b5287cf082092bf850ca3f35399b8ac173b299d090196`,
[the benchmark](BITS-BENCHMARK.md) compares direct and masked packing
and both frame orders at nine widths. Layout coverage under 5.1.9
remains open for review.

### DDM-46 Integer delta measurements (5.1.9.5)

At `e93525073dedc7509103648c4472c4b56a9bb5d1d21c9110ef917f516bddbf7b`,
[the delta benchmark](DELTA-BENCHMARK.md) compares both predictors
across four restart intervals with independent byte checks. Other
standalone encoding measurements remain open under 5.1.9.

### DDM-45 VARINT access measurements (5.1.9.4)

At `8ea49afa6b98e2759bf4f885353d28616f150b65ccd091901b72e7a4358f09ee`,
[the VARINT benchmark](VARINT-BENCHMARK.md) measures unsigned and
ZigZag transforms with three caller-side offset policies. Other
standalone encoding measurements remain open under 5.1.9.

### DDM-44 Prefix measurements (5.1.9.3)

At `8f51028b8f5fe7b01b7417a4dd9b12a9cbbb170e64fc52e9990115423d140d77`,
[the prefix benchmark](PREFIX-BENCHMARK.md) compares both reference
modes across five distributions and four restart intervals. Other
standalone encoding measurements remain open under 5.1.9.

### DDM-43 Capacity table measurements (5.1.9.2)

At `213217a37eb8d0cc2e9e04914aeb71fbfb21f76bdcaabf4fbb816e783bcbe2d2`,
[the capacity benchmark](CAPACITY-BENCHMARK.md) compares five placements
across five size distributions, including checked reads and relocation.
Other standalone encoding measurements remain open under 5.1.9.

### DDM-42 Ordered pipeline benchmarks (5.1.9.1)

At `e6b3fcfbe78398d2d204d05b550cd67c296a21c2385d08ea218812f80911c7c4`,
[the benchmark](PIPELINE-BENCHMARK.md) checks 100 combinations per sample.
It measures retained block costs and whole-block reconstruction for random
probes. Other shared encoding measurements remain open under 5.1.9.

### DDM-41 Capacity policies (5.1.8)

At `6b9032c8fb7b9c28fdc7cb3358ac3f9f652b08cbb4f54659cef450c6293b3ce7`,
[capacity policies](CAPACITY-POLICIES.md) place small values inline,
validate whole and chunked overflow and relocate values across disjoint
buffers. The policies operate in memory. File formats are unchanged.

### DDM-40 Native dictionary and RLE stages (5.1.7.6 and 5.1.7)

At `df1d4aadd7d5aa433658568862183a8f70d5360fcfc5af290746a143356b6c00`,
[repetition stages](REPETITION-STAGES.md) encode fixed-width slots
directly before optional compression and protection. Both stages
validate the full stream. File formats remain unchanged.

### DDM-39 Ordered execution (5.1.7.5)

At `6c9eeff6409ff2411c67129095cf51a8320dee2fb21e974e2c24157e4b601428`,
[ordered pipelines](ORDERED-PIPELINE.md) support opaque bytes, packed
UINT frames and packed first differences with optional Zstd and AES-GCM.
The inverse authenticates before decompression. Native dictionary and
RLE stages remain open. File formats are unchanged.

### DDM-38 Physical descriptors (5.1.7.4)

At `719f6bfa96e386b5a3a279539d93ea305a70b8206bd9b994b1995a05472bf1e7`,
[physical layouts](PHYSICAL-LAYOUTS.md) measure and locate inline,
sparse and tiled byte ranges under caller limits. The descriptors
leave logical interpretation and file formats unchanged.

### DDM-37 Encoding descriptors (5.1.7.1)

At `bd4f1900d9a19bc55642c52028d7962d53dc9e6b5cfc6c79f56352655b8d3f29`,
[encoding descriptors](ENCODING-DESCRIPTORS.md) expose dimensions,
required context and operation support for eight in-memory encodings.
Preflight checks metadata and budgets. File modes remain unchanged
and ordered composition remains open.

### DDM-36 Prefix and front coding (5.1.7.3)

At `66a4bc2a7f02239a53781d3c793986dda083634a2b9c9b2138331d51bd571588`,
[byte dictionary helpers](PREFIX-CODING.md) share prefixes with a block
anchor or the preceding value. Full validation and bounded lookup use
one scratch entry. PackedDDM mode 9 remains unchanged.

### DDM-35 Canonical VARINT and ZigZag (5.1.7.2)

At `f799dbfe25d73781bb0dba6d2e74a353a561414f4b3fc6db9d2f66539417cc66`,
[variable-length integer helpers](VARINT.md) measure, encode, validate
and restore fixed-width signed and unsigned slots. The plan is local
to memory. WD-013 and ordered composition remain open.

### DDM-34 Second differences (5.1.6.3)

At `94f61bbd26d515cd7a595427a38b3fb2a71806648a7ed0a61030795884fd971a`,
[second differences](SECOND-DELTAS.md) reset the predictor at each
checkpoint and validate every replayed slot with two slots of scratch.
Revision 1 applies to the in-memory plan only. File formats are unchanged.

### DDM-33 Integer deltas (5.1.6.2 and 5.1.6.4)

At `7c40b13324481c7c32b71e38404f1d54243691df60622ba64e8adbf00ea4ccbe`,
[first-order differences](INTEGER-DELTAS.md) support signed and unsigned
slots with explicit restart intervals and bounded indexed replay.
Second differences and persisted layouts remain outside this API.

### DDM-32 Integer frames (5.1.6.1)

At `124f4eab3aea56a24591723968644cb98ef074d451065d866546b715155c8f79`,
[integer frame helpers](INTEGER-FRAMES.md) plan, pack and reconstruct
fixed-width INT and UINT slots in memory. Base and residuals may both
exceed native widths. No persisted layout changed.

### DDM-31 Optional packed UINT buffers (5.1.5.3)

At `9e4ede20105a61a37a8fee209d140e2d650ec6b18ce4ab4d00b420dc3282b40d`,
[optional UINT packing](OPTIONAL-UINT-BITS.md) preserves missing,
explicit NULL and numeric zero through separate caller-owned masks.
Signed transforms and file-format extensions remain outside this API.

### DDM-30 Arbitrary-width UINT packing (5.1.5.1 and 5.1.5.4)

At `b07891d06b2b373ac8639de5151cddf299d1be7b16ae8fc02124894db3422002`,
[raw bit packing](UINT-BIT-PACKING.md) supports caller-owned unsigned
slots and indexed extraction beyond 64 bits. The DDM 1.1 mode 8 limit
remains 64 bits.

### DDM-29 Reader-based UINT encoding (8.1.8.6)

At `cecb4f7394fc846e56a6f1bad8a8904223f916acc2cf012edd623d1b48dae945`,
[encode_packed_uint_list](READER-UINT-ENCODING.md) writes the selected
layout without collecting input values. CLI optimization now requires
a fresh destination and retains the selected output in memory.

### DDM-28 Reader-based UINT planning (8.1.8.5)

At `f9f7d7d4aa13b2ce39fc432c8064074189095923767fab752cbd427396d04444`,
[plan_packed_uint_list](READER-UINT-PLANNING.md) powers both optimizer
previews without collecting the logical values. Real file output retains
the existing encoder and publication path.

### DDM-27 PackedDDM UINT planning (8.1.8.4)

At `00d14ecc6aa2eca4fa46c7c66e2f8172c1a499a298319efb9beefff52f694b8b`,
[plan_packed_uint](PACKED-UINT-PLANNING.md) estimates four complete
layouts without creating encoded output. Optimizer previews use this
path and identify variable winners. Input collection remains linear.

### DDM-26 compressed list traversal (8.1.4.1)

At `88bf644c9d256761a266558f2495b107af06db50e946f360596a915330c48d03`,
[visit_list](PACKED-VISITS.md) traverses PackedDDM modes 7, 8 and 9.
The UINT optimizer uses the visitor after checking packed input,
including dictionary entries outside the logical sequence.

### DDM-25 bit-packed UINT conversion (6.2.7.5)

At `91bfb1598b13ba5706126b9ca08f48aa65b070041d87dcb23c0c53006fe8d86a`,
[generic sequence writing and repacking](BIT-PACKED-SEQUENCES.md)
support explicit PackedDDM mode 8 through C++ and ddm-inspect.
Values must fit 64 significant bits. Readback removes high zero padding.

### DDM-24 sequence budgets (6.2.7.3 and 6.2.7.4)

At `36145384c14b1138544c8ed7208b186235ac8e6aefe52fb4bd2bc7f2d92b3855`,
[bounded sequence conversion and editing](SEQUENCE-BUDGETS.md) separate
list expansion from encoded output. PackedDDM run discovery and
dictionary lookup charge comparison work before inspecting payloads.

### DDM-23 ordered and bounded list edits (6.2.7.1 and 6.2.7.2)

At `67cbdb08fd1570fbfffe90339c32fcbc55c9bf5c542cf9066aaef498353a62c5`,
[StandardDDM list edits](ORDERED-LIST-EDITS.md) retain registry order,
including during compatible widening, and charge for shifted item views.
The mutation API covers standalone list modes 0 through 4.

### DDM-22 ordered tree metadata (6.1.8.2.12 and 6.1.8.3.12)

At `7bc4cefd210555a018fea644acde8c7624988e30fd87ea400b11d8d11659bbc8`,
[streamed field trees](ORDERED-TREE-FEATURES.md) accept the complete
borrowed envelope sequence, preserving optional payloads around the
required type registry through measured and EOF publication.

### DDM-21 registered tree construction (6.1.8.2.11 and 6.1.8.3.11)

At `fc24efa0a578e85f7e97d4b77b52ff514dcd11d0e6f1909c5bd3e4a383a48a0c`,
[registered trees](REGISTERED-TREES.md) preserve local IDs and validate
base framing for measured and EOF writes and verified publication.
Custom MAP keys and SET members remain unsupported.

### DDM-20 registered field streams (6.1.8.2.10 and 6.1.8.3.10)

At `64f3e7f7ca5e3864ca6304d6974ed8b3ffce424bd031ab70b907c34ac55f5e94`,
[registered streams](REGISTERED-STREAMS.md) use the local definition's
base for validation, return the selected local ID and preserve the
registry on import.

### DDM-19 opaque streams and dynamic scalars (6.1.8.2.9 and 6.1.8.3.9)

At `bf32e335c0ddd8c074fa5ed6e33540b4bd7bd3da101e5b484457b50f1255c7c5`,
[StandardDDM 1.1 field streams](OPAQUE-STREAMS.md) preserve OPAQUE
payloads and resolve direct DYNAMIC scalars. OPAQUE remains outside
canonicalization and collection identity rules.

### DDM-18 bounded numeric streams (6.1.8.2.8 and 6.1.8.3.8)

At `9893bc180edd2113063bbf7ebec4e444518b06821bdab4bd09677e9689843b85`,
[StandardDDM 1.1 numeric fields](NUMERIC-STREAMS.md) preserve FLOAT,
DECIMAL, TIMESTAMP and DURATION payloads during streaming and verified
publication. Raw DECIMAL construction requires explicit tree widths.

### DDM-17 streamed collections (6.1.8.2.7 and 6.1.8.3.7)

At `2f90b84a813c4b252fef50e2ed6d0a4455de3b4e97fec35ea1694c677d616df0`,
[MAP and SET construction](STREAMED-COLLECTIONS.md) supports measured
and EOF sources, sequential output and verified create-only publication.
The writer retains budgeted identities and streams ordinary values.

### DDM-16 collection projection (6.1.8.2.6)

At `6f1796e4737c4afaa97cc179810b3a9a6ed0d3207770ae7d5d66725cae290b4a`,
file, memory and forward readers can [project stored MAP slots and SET
members](MAP-SET-PATHS.md). Check uniqueness separately with DDM-15.

### DDM-15 MAP and SET validation (6.1.8.2.5 and 6.1.8.3.6)

At `3f1939a4fb4df95550afdd192706b8d712df6f3b6604b0aa51dd0e97427b7c57`,
whole-field validation and verified import check typed uniqueness within
each collection. Keys and members require bounded identity storage.
MAP values stream through the nested validator. See [limits, independent
vectors and measurements](MAP-SET-VALIDATION.md).

### DDM-14 nested EOF sources (6.1.8.3.5)

[Nested EOF writes](EOF-TREES.md) at 13c6d31 measure independent
leaf streams in a shared private file, then reuse DDM-13 construction
and DDM-12 verification. An external sink or fresh file can receive
the result. Explicit widths are required. DDM-17 adds MAP and SET.

### DDM-13 nested stream construction (6.1.8.2.4 and 6.1.8.3.4)

[Tree writing and publication](STREAMED-TREES.md) at a5296ab accept
explicit widths and known-length scalar leaves in RECORD, LIST, TUPLE
and UNION, including DYNAMIC field declarations. The fresh file path
runs DDM-12 validation before publication. DDM-14 and DDM-17 extend input
and collection support.

### DDM-12 bounded validation and import (6.1.8.2.3 and 6.1.8.3.3)

[Full traversal and verified import](NESTED-FIELD-IMPORT.md) at f8c2c9c
check every supported sibling on backed and forward readers. A fresh
file retains the original bytes after staging and verification. See DDM-13 for construction.

### DDM-11 nested scalar extraction (6.1.8.2.2)

[Path reads](NESTED-SCALAR-STREAMS.md) at d520ab5 traverse RECORD, LIST,
TUPLE and UNION with DYNAMIC resolution. Backed readers skip untouched
payloads by extent. Forward readers drain the remaining frames through
the declared document boundary. See DDM-16 for collection paths.

### DDM-10 unknown-length scalar sources (6.1.8.3.2)

[EOF sources](EOF-SCALAR-SOURCES.md) at 28097a6 accept one stream per
direct field. A shared private spool supplies the existing encoder for
forward output and verified fresh publication. The 8,388,611-byte case
used 65,616 peak charged live bytes and 16,777,258 temporary bytes.
Nested staging remains open.

### DDM-09 bounded scalar streams (6.1.8.2.1 and 6.1.8.3.1)

[API and measurements](SCALAR-STREAMS.md) at ac24121 cover direct
STRING, BYTES, INT, UINT, BOOL and NULL. Known-length inputs can feed
a forward output or a verified fresh file. A selective read reports
type and length even for empty values. The generated 8,388,611-byte
STRING used 65,568 peak charged live bytes. Dynamic and nested paths
remain open.

### DDM-08 authenticated section relocation (4.3.6.4.1)

[API, limits and evidence](AUTHENTICATED-RELOCATION.md) at 5506468 cover
explicit key resolution, encrypted dependency closure and disjoint merge.
The 54-byte independent envelope moves between offsets 23 and 89 intact.
Default calls still reject encrypted direct entries before key lookup.

### DDM-07 ContainerDDM merge (4.3.6.2.1)

[Contract and verification](CONTAINER-MERGE.md) at 15b24c3 cover deterministic
ID assignment, child REF_WIDTH growth, cyclic dependencies, verified
publication and refusal of unsafe remapping. In the 180-byte example,
the original section 9 and the incoming section 9 resolve to distinct
values. The incoming section moves to ID 1. General object remapping
and encrypted relocation remain outside this path.

### DDM-06 ContainerDDM extraction (4.3.5, 4.3.6.1, 4.3.6.3)

[Discovery, selection and publication](CONTAINER-EXTRACTION.md) at 668571d
cover immediate section-root edges, bounded traversal, stable relocation,
strict selection and fresh output. The independent 120-byte case exports
114 bytes and preserves the referenced field. Unknown extensions remain
opaque. Encrypted section relocation and ID remapping are outside this path.

### DDM-05 catalog migration (4.2.7–8)

[API and measurements](SCHEMA-MIGRATION.md) record f7cb1ea, the independent
revision and catalog bytes, the 16,384-row run and installed consumers.
Standalone schema files now support comparison, preview and verified
create-only migration. Names, custom registry mapping and external reference
remapping remain outside this path.

### DDM-04 safe publication and recovery

[Storage contract and verification](PUBLICATION.md) cover 12.2.4–6,
including the new destination restrictions and post-commit recovery.

### DDM-03 bounded BlobDDM ranges

[Measured results, failure positions, platform and compatible revisions](BLOB-SCALE.md)
cover the incremental directory, forward reads and opt-in parallel streams.
WD-029 remains open.

### DDM-02 mapped access and GCC recovery

The implementation tested at [6df3a1a](https://github.com/YoungLionOrganization/ddm-core/actions/runs/51419362020)
uses the [spec table](https://github.com/YoungLionOrganization/ddm-spec/blob/66379ee/docs/MAPPED-ACCESS.md),
[case definitions, commands and controls](https://github.com/YoungLionOrganization/ddm-conformance/blob/ef63eaf/docs/DDM-02.md)
and [inspection checker](https://github.com/YoungLionOrganization/ddm-runtime/blob/9feb201/docs/DDM-02.md).
The tested CI runner at 1de3938 and the delivered corpus at ef63eaf have
identical tools and fixtures. The legacy 397-case spec pin remains unchanged.

* 10.3.3.3. GCC 14.2 reproduced [the optimized build failure](https://github.com/YoungLionOrganization/ddm-core/actions/runs/51127048419/job/157887503195)
  at cf383b0. The child is initialized by section lookup. An unknown
  optional child leaves the optional disengaged and no path reads its
  payload. GCC diagnosed the move through a temporary. In src/lazy.cpp
  90d3359 builds the result directly after charging and updating the hit
  and recency state. tests/lazy.cpp covers both hit paths and eviction.
  Cache identity belongs to the immutable reader, including section and
  codec. Clearing increments its generation before dropping entries.
  Encrypted sections bypass admission and authenticated range reuse still
  requires fixed authorization. No broader cache approval is inferred.
* 10.4.4 and 10.4.6. src/window_source.hpp and src/document.cpp keep
  one aligned window per open file, with independent leases for held
  views. ReadLimits::mapping_window_bytes defaults to 1 MiB. Zero or
  a sub-page limit forces buffering. Fallback uses the same file handle
  on a failed mapping. Keep source bytes immutable until the last view
  is released. tests/view.cpp and M-retain through M-large exercise
  turnover. M-short truncates a separate buffered source only.
* 10.4.5.1–3. src/mapped_edit.cpp reuses staged publication in
  src/storage.cpp. MappedEdit::commit defaults to create_only. For
  replace_if_unchanged use open_conditional, which retains the original
  descriptor and exact bytes plus a private working copy. Cooperating
  POSIX writers lock the stable local directory through compare and
  replacement. Other writers must be serialized externally. Windows
  rejects conditional and directory-durable publication. Explicit replace
  requires opt-in. Resize, move, abort and visible commit invalidate
  mutable spans. Earlier failures permit retry. tests/revisions.cpp and
  tests/publication.cpp check conflict, same timestamp mutation, rollback,
  staging cleanup, retry and visible but unconfirmed directory durability.
* 10.4.5.4. include/ddm/numeric.hpp and src/numeric.cpp share checked
  decoding between retained and owning values. tests/numeric.cpp and
  M-types cover exact wide integers, failed narrowing, DECIMAL scale,
  malformed lengths and binary32/64 bits.

Local Linux builds passed 13 CTests each with mapping disabled and with
OpenSSL, Zstd and DEFLATE enabled. The independent corpus passed 397/397
per build, plus 19 lazy observations and 19 mapped cases in each requested
mode. Temporary incorrect expectations for LA-list and M-old failed.
The Python runtime model rejected altered and stale reports and observed
zero invocation, loader and host calls. Runtime and spec have no Actions
workflow. Their linked local checks and all four roadmap checks passed.

[Linux](https://github.com/YoungLionOrganization/ddm-core/actions/runs/51419362020/job/158883871313),
[Windows MSVC 19.52](https://github.com/YoungLionOrganization/ddm-core/actions/runs/51419362020/job/158883871488)
and [macOS 15 x64 AppleClang 17](https://github.com/YoungLionOrganization/ddm-core/actions/runs/51419362020/job/158883871213)
all reported the following for the 4,294,967,314-byte sparse file.
macOS and Windows each passed 12 native tests. The Linux-only linker
fault tests do not run on those hosts. Conditional publication passed
on Linux and macOS. Windows verified the unsupported result. macOS
arm64 acquisition failed on the earlier PR. The x64 result covers
only the architecture tested.

| Mode | Buffered calls / bytes | Cold / warm calls at final byte | Peak retained bytes |
|---|---:|---:|---:|
| 64 KiB mapping | 1 / 2 | 0 / 0 | 65,554 |
| Forced buffering | 12 / 99 | 1 / 1 | 18 |

Both [GCC](https://github.com/YoungLionOrganization/ddm-core/actions/runs/51419362020/job/158883871406)
and [Clang](https://github.com/YoungLionOrganization/ddm-core/actions/runs/51419362020/job/158883871556)
passed `make -j2 test && make test-inspect` with
`-O2 -Wall -Wextra -Wconversion -Werror`. Sanitizers and both provider
jobs passed along with the 397-case audit. The independent observations
supplement the baseline and do not constitute profile or release approval.

### DDM-01 bounded lazy access

At `20b17da`, `include/ddm/lazy.hpp`, `src/lazy.cpp` and `src/document.cpp`
implement 10.3.3.1–3. Open the immutable container with a shared
`ReadLimits::context`, then wrap it and any children in LazyReader using
the inherited context. Use `section` and pass the originating child and
its REFERENCE to `resolve_reference` for each hop. An independently
opened parent conflicts. Cycles consume steps without recursive expansion.
Reopen for a new generation or key context. Encrypted sections bypass
metadata caching. Clear drops cache entries across copies, leaving owned
views and immutable child handles usable. Borrowed memory must still
outlive readers. Cache residency includes the state size and conservative
parser allocation charges. Child metadata leases remain live with the
child. A separate LazyOptions context governs cache operations only.

`field_path_view` scans bounded framing and validates the selected subtree.
`record_field_view` selects a fixed-stride field. `blob_view` owns a logical
slice after chunk verification. File reads copy selected bytes, while
shared or mapped views may retain backing storage. Call `validate_all`
separately for whole-file claims. This applies the Reader access decision
and section-root draft in ddm-spec `1690407`. WD-007/008 remain open.

Local Linux GCC 14, CMake with OpenSSL, Zstd and DEFLATE enabled,
`ctest --test-dir /tmp/build --output-on-failure` passed 13/13 including
`tests/lazy.cpp` and `tests/document.cpp` (cancellation, chunk authorization,
iterators and checkpoints). ddm-conformance `589e941` passed 397 existing
cases and all 19 observations in `tools/lazy_cases.py`. LA-warm reduced
three reads (44 bytes) to zero across three hits with retained and peak
charges unchanged at 4,593 bytes. LA-evict retained the child and view.
DDM-01-R `ffa9601` passed four inspection simulations with zero effects.
See the supporting repositories for reproduction and scope.

### Chunk caching and traversal

At `c20aff6`, the mode 13 fixed-authorization policy in `src/lazy.cpp`
covers both `at` and `blob_range`. The default also avoids speculative
key lookups. `tests/lazy.cpp` reproduced the prior stale chunk on key
withdrawal and passed after the fix. It checks raw and Zstd hits, decoded
size accounting and repeated integrity failures with no admission (10.3.3.4).
The local GCC builds passed 14 CTest tests with benchmarks on and
13 each with optional providers enabled or mapping disabled. All three
Linux installations passed 397 cases against `3c84407` including
LAZY-CHUNK-RECHECK. The audit reconciled 701 assertions.

At `f901cf9`, `visit_map`, `visit_sections` and `visit_blob_chunks` in
`src/document.cpp` complete the visitor set (10.3.4.2).
`tests/document.cpp` verifies borrowed map spans, delayed malformed
entries, optional opaque sections, retained child accounting and corrupt
chunk handling. The three builds passed 396 cases against `264b85b`
including STD-VISIT-MAP-PAIR, CNT-VISIT-LATE and BLOB-VISIT-LATE.
The combined audit covered 699 assertions. See GETTING-STARTED.md for
lifetimes, selective validation and early stop behavior. Next cover
context propagation through lazy children and reference resolution.

### Sequential field and row scans

At `ab018b5`, `visit_fields` and `visit_records` in `src/document.cpp`
join `visit_list` for one-pass traversal (10.3.4.1).
`tests/document.cpp` and `tests/numeric.cpp` cover wire order, mixed
fields, cancellation, budgets, borrowed extents in six row layouts,
omitted versus empty versus null values and errors after a valid prefix.
The first version of the null-state test incorrectly expected a missing
first column on both rows. Row 1 contains a UINT and an explicit null.

Linux CTest passed 14/14 with the benchmark enabled and 13/13 on each
of the providers-on and mapping-off builds. All three installations
passed 390 cases at `a86b418` including STD-VISIT-DUPLICATE and
SCH-VISIT-LATE. The combined audit reconciled 691 assertions.
Map, directory and chunk callbacks are next.

### Indexed schema records

Core `08c7d27` passed 13/13 CTest tests and 386/386 candidate cases
(`0d01cd8`) on Linux x86-64 with providers off, with mapping disabled
and with OpenSSL, Deflate, LZ4 and Zstd enabled. The combined audit
covered all 685 assertions including SCH-INDEX-REVERSE, SCH-INDEX-SHORT,
SCH-INDEX-LATE and the exact PCK-DICTIONARY-REPACK file. Next test
sequential visitors with early termination and late errors.

Core `63dab53` implements optional sparse row boundaries in
`src/document.cpp` and accounts for the scan bound during migration in
`src/schema.cpp` (10.3.4.3). Linux `tests/numeric.cpp` compared intervals
1, 2, 4 and 9 with sequential boundaries and fields in modes 5–9 and 12.
With 256 rows and interval 4, boundary 255 skipped only three preceding
length headers. Migration fit the 48 KiB cap and matched the re-encoded
document. Without the index the same cap rejected the scan estimate.

At `08c7d27`, `tests/revisions.cpp` verified published overflow relocation
and compaction in modes 9 and 12 (7.1.7.3). Reopening the snapshot preserved
the neighboring row and unrelated column. Invalid publication left the
previous document unchanged. This completes the edits for an unchanged
schema (7.1.7). Width growth and block-local migration remain open.

### Lazy cache measurements

At `4b4a297`, `ddm-bench 3 lazy` scanned 1,024 UINT values per pass on
Linux x86-64, GCC 14.2, providers off. Both buffered and mapped runs had
1,024 cold misses, 1,024 warm hits and 1,022 speculative insertions with
two demand misses when prefetch was enabled. The 4 KiB run evicted 1,006
entries and retained 3,942 charged bytes. The 1 MiB cache retained 224,256
bytes. Timings under concurrent builds do not establish a speedup.
The optional CTest benchmark and `tests/lazy.cpp` passed, including
concurrent readers and malformed speculative values (10.3.6).

### Standard byte streams and packaging (6.1.8, 7.1.7.3, 14.4.5)

At `f358048` and `8886fec`, tests/document.cpp checks direct BYTES
streaming, exact 1.1 output, forward-only inputs and outputs, short reads,
and resource ceilings. All 13 CMake tests and the 376-case corpus
(`8c1eb24`) passed on Linux with mapping on, mapping off and all providers
enabled. The combined audit covered 666 assertions. At `aefb5f6`, a
known-size forward input also consumes and checks frames after selection.
All three Linux configurations passed the 383 cases at `05a9724`,
including two adjacent records with relocated overflow data. The remaining
stream work includes nested cursors and non-BYTES payloads. Publication
verification followed in `08c7d27` (see indexed schema records).

At `ae72bcb`, all 19 release tests passed. Source candidate archives of
`8886fec` yielded matching ZIP and TAR.GZ digests under UTC0 and HST10
on one Linux toolchain after normalizing Git archive settings. See
RELEASING.md. Cross-platform reproducibility and approval remain open.

### Indexed fields and LazyDDM (6.1.9, 10.3.3, 10.3.5)

At `2845af1`, tests/document.cpp checks optional field extents against
the scan path, with strict framing, missing IDs and selective payload
validation. Index allocations count against the opening budget.

At `9ac8914`, `8a45852` and `8cce012`, tests/lazy.cpp exercises invalidation
during a read, valid absence versus errors, separate source cancellation,
budgeted cache insertion and repeated authenticated access. Hits copy
owning values. Mode 13 cache retention requires explicit fixed authorization.
A cleared cache drops sequential history and retained entries across copies.

All 13 CMake tests and all 371 cases at `a551b25` passed with mapping off,
mapping on and optional providers enabled on Linux. The combined audit
covered 659 assertions. The new cases also exercise mixed Zstd and raw
edits and one-byte count overflow. Next add bounded StandardDDM field
streams and measure prefetch costs across backing types. Section caching
and broader independent review remain open.

### Chunk operations and resource checks (10.5.4, 6.1.7, 10.4.4)

At `2e49bdf`, tests/revisions.cpp verifies chunk insertion, replacement,
deletion, out-of-directory access and overflow against unequal lengths.
Mode 10 supports both byte and chunk coordinates. The mode 13 mutation
policy stays open under 10.5.5 and WD-029.

The opt-in tests/blob_stress.cpp at `1c8ed53` ran on Linux x86-64
with Release optimization and mapping disabled. A 4 KiB replacement
spanning two 1 MiB chunks in a 10 GiB sparse source produced a complete
second file. Both snapshots underwent full validation. The test compared
windows at both ends, across the edit and on the old reader. The tracked
peak was 4,197,848 bytes under a 16 MiB limit. Linux reported 8,448 KiB
peak RSS. Cumulative allocation charges reached 21,481,131,480 bytes.
See GETTING-STARTED.md to reproduce the test. CRC32C table checks at
`faca34f` compare 256 prefixes with the bitwise reference.

At `17a5ad9` and `6af6cf8`, tests/document.cpp and tests/view.cpp check
the canonical comparison frame boundary and lifetime of buffered copies.
All 13 CMake tests and 356 cases from `86ad471` passed in each Linux
configuration (mapping disabled, mapping enabled, all providers enabled).
The audit counted 637 distinct assertions. Next check mixed-codec edits,
count-width exhaustion and cancellation during buffered access.

### Views and blob edits (10.4.3, 10.5.4.2.1–3, 10.5.4.3)

At `96c03b3` and `2008b95`, tests/view.cpp and tests/document.cpp
distinguish raw storage, typed eligibility and retained authenticated
plaintext. See “When a view can share storage” in GETTING-STARTED.md.

At `18f0b33` and `8f530da`, tests/blob_stream.cpp and tests/revisions.cpp
cover indexed range planning, staged replacement, append and truncation.
A 4 KiB edit across two 64 KiB chunks in a 1 MiB file checks the full
result and original under a 192 KiB live allocation budget tracked by
OperationContext. This is not an RSS measurement. Corpus `2f3f6ec` passed
351 cases on Linux with mapping disabled, mapping enabled and all
providers enabled (631 distinct assertions across the three runs).

### Lazy and mapped evidence (10.3.1, 10.4.1–4)

Core `3b75e20` keeps the old buffer charged during private resize and
reuses capacity after shrinking. Tests at `f75a5e9` distinguish a retained
mapping from a copied range. Local CMake runs passed all 13 tests with
mapping enabled, disabled, and with optional providers enabled. Candidate
corpus `3995825` passed 316 cases in each configuration with 583 distinct
assertions. Early field access, late UTF-8 and truncation failures, zero
cache, retained subviews and private growth are covered. CI uses buffered
access for the disabled job and mapping for the enabled job. Large
windowed mappings and cross-platform fault evidence remain open.

### Compatibility and revision budgets (14.2.5, 2.3.3, 10.2.1)

Local `tests/version_skew.py` at `465253a` exercised the historical Core
`9f97a94` against the installed CLI from `c0f62f3`. Its 1.0 writer produced
the independent UINT fixture. Both readers decoded the original and
widened 1.0 bytes. The legacy reader rejected the 1.1 upgrade at byte 4.
Corpus `41c326a` verifies ordered opaque metadata during edits, rejects
unsafe width changes and exercises unknown required envelopes. Both builds
passed 307 cases, with 565 distinct assertions across the reports.

At `9f98ccc`, `973e3a5` and `c0f62f3`, snapshot and patch reads check
file limits before allocation, compaction accounts for simultaneous
buffers, and reconstruction plans the output extent before allocating it.
`tests/revisions.cpp` includes exact and insufficient budget checks. Both
CMake configurations passed 13 tests. Next expand independent lazy and
mapped evidence, including late corruption and private edits.

### Typed list conversion and storage replay (6.2.7, 10.1, 10.2)

At `ca2343b`, `DocumentReader::list_element_type()` exposes supported
homogeneous descriptors. Tests in `tests/document.cpp` and `tests/inspect.py`
exercise empty STRING round trips, nullable repacking, incompatible
PackedDDM conversion and rejection of empty non-UINT optimization.
Both CMake configurations passed 13 tests. Candidate corpus `146612d`
passed 298 scenarios in each local provider run and 553 distinct
assertions in the combined audit. This includes block reuse, late restore
failure, two physical delta encodings and failed chain compaction.
Next extend compatibility checks for legacy readers and unknown features.

### Reviewed layout claims (14.2.7)

At `ea2d009`, `scripts/test_release.py` passed 16 synthetic gate tests.
Summary-only approval no longer suffices. The CI audit matches each
claimed profile, version and layout to approved cases in the pinned
corpus. The checked-in manifest remains in candidate mode. All 72 vectors
still require independent approval.

### Per-layout operation evidence (14.2.6)

The CI conformance jobs use `ddm-conformance` runner `84bf148` to publish
separate Markdown tables and machine-readable operation counts for each
provider configuration. Local runs on Core `97e9d45` produced 64 groups
each, including explicit NOT_TESTED cells. Reads, writes and validations
are distinct from conversions and edits. Counts include the number of
expected nonzero exits. The initial matrix exposed missing direct
ImmutableDDM reads and DeltaDDM writer controls. A table only describes
layouts listed in the pinned manifest. Both matrix jobs and the combined
audit passed in [Core CI at acd6217](https://github.com/YoungLionOrganization/ddm-core/actions/runs/50375898178).
Candidate suite `c637f46` added exact DDMB restore checks, DeltaDDM
reader and writer controls, and post-operation source hashes. On Core
`97e9d45` both local configurations passed all 279 cases and the audit
confirmed 521 distinct assertions. Independent review remains open (14.2.7).

### Publication and cleanup (12.2.3, 12.2.4)

At `54f532d`, `src/storage.cpp` checks output limits before committing
documents, snapshots, streamed deltas, reconstructions and block restores.
`tests/document.cpp` reproduced replacement despite an error under the
previous ordering. It now checks old bytes and fresh-path absence, as
does `tests/revisions.cpp` for provider-dependent operations.
The [platform contract](GETTING-STARTED.md#publishing-files-safely-1223)
at `da0c52a` describes name conflicts, staging permissions and sync scope.

At `89814fa`, Linux CMake tests in `tests/publication.cpp` use linker
wrappers to inject temporary creation collision, disk full, short write,
interrupted and failed file sync, failed rename, failed parent sync and
cancellation after creation. They verify old or new contents, temporary
name cleanup, lease release and descriptor closure. The cancellation
control exposed a leaked descriptor before the fix. Both Linux provider
configurations passed 13/13 tests. At `011b89c` the same suite also exercised short input,
stream allocation failure after staging, and failed read-only mapping with
buffered fallback. Both Linux builds passed 13/13 tests. Broader platform
crash testing remains open.

### Stored section streaming (9.1.7)

At Core `8643b93`, `DocumentReader::stream_section_bytes` in `src/document.cpp`
copies stored bytes to an output stream. In `tests/document.cpp` a 131,075-byte
opaque file extent passed under a 4 KiB buffer cap. The encrypted control
made zero key requests. Both builds passed 12/12 CTest tests. Conformance
`dc0e345` tested both known children, an opaque child, an absent ID and
a ciphertext envelope. Both builds passed 251 cases, covering 482 distinct
assertions.

At `dcdeff0` and `97e9d45`, `src/storage.cpp` stages a directory and
forward-only inputs, validates the whole result and replaces one stored
section while copying siblings from a stable source. The shared planner
in `src/width_plan.hpp` selects widths using declared lengths.
`tests/document.cpp` checks input consumption, staging limits, rejection
before publication and shrinking and growing an opaque extent across
metadata boundaries. Each build passed 13/13 tests and its installed
consumer. Candidate corpus `b238630` passed 254 cases per build with
487 distinct assertions. CNT-STREAM-REPLACE verifies shifted offsets
and untouched bytes and CNT-STREAM-REPLACE-SHORT verifies output absence.
The strengthened audit at `abaf0b2` accepted both reports. Approval of
candidate evidence remains open.

### Packed UINT layout choices (8.1.8.1–8.1.8.3)

At Core `0358853`, `src/writer.cpp` and `tests/document.cpp` cover fixed,
inline variable, RLE and bit-packed machine UINT choices, optional
envelopes, count width transitions and rejection of unsupported offsets.
Offsets use Standard mode 4. The [independent worksheet](https://github.com/YoungLionOrganization/ddm-conformance/blob/c9d9c69261396af24432b4940ab81c706a2c2987a556afad203abedea27fc435/fixtures/packed-choice.md)
checks 29, 29, 31 and 26 byte outputs, selection and short budgets.
Both builds passed 12/12 CTest tests and 251 cases each. The combined
audit counted 477 distinct assertions.

The [layouts benchmark](../benchmarks/README.md) at `dc12f5f` produced
32 ranked samples across two distributions and four workloads with
three iterations per sample on a local unoptimized GCC 14 build.
For short runs, fixed had the lowest median random access time and RLE
the lowest median sequential time. Memory figures cover tracked allocations
only. Broader composition and automatic workload selection remain open.

### Schema relations (4.2.4.3)

At Core `106828c`, `validate_schema_relation` in `src/schema.cpp` supports
two declared IDs and one presence or exact numeric relation per call.
`tests/numeric.cpp` covers defaults, explicit nulls, INT/UINT/DECIMAL,
diagnostic paths, cancellation and work limits. Conformance `e4eb014`
cases SCH-RELATION-LESS, SCH-RELATION-EQUAL and SCH-RELATION-PRESENCE
verify comparison and failure locations. Both builds passed 12/12 CTest
tests and 242 cases each, with 468 distinct assertions across builds.
Constraint persistence remains open.

### Schema migration preview (4.2.7.3)

At Core `2da4b86`, `preview_schema_migration` in `src/schema.cpp` runs the
bounded in-memory conversion without writing a file. It reports full rewrite
bytes, field counts and raw missing/default/null counts. In `tests/numeric.cpp`
the preview matches actual output including nested width conversion.
Conformance `b3ac011` case SCH-PREVIEW checks the 39-to-44-byte conversion,
refusal to discard an ID and absence of output in both paths. Each provider
build passed 239 scenarios, covering 465 distinct assertions together.
Transactional publication and per-ID planning remain open.

### Standard list coverage and traversal (6.2.4, 6.2.5)

At Core `a60a90eb81062b47cbedc2a6a666a9fcb89ee40e20af8e5053863d83c6fa93da`,
`src/profile_writer.cpp` passed the [Standard worksheet](https://github.com/YoungLionOrganization/ddm-conformance/blob/d3350fde0bdd8e7fdb0b28fd86c73905f551a5ad840d5b53a60b839cb8ecdbc7/fixtures/standard-writer.md)
and associated `fixtures/cases.json` controls for modes 0–5. These compare
exact empty and single-item bytes with three-byte metadata, reject malformed
UTF-8 on read and write, and check nullable offsets and a nested registry
separately. Both provider configurations passed 238 cases each. The audit
counted 457 distinct assertions. These are candidate fixtures pending review.

`DocumentReader::visit_list` in `src/document.cpp` scans modes 0–4 once.
`tests/document.cpp` exercises limits, early stop and malformed tails.
Both builds passed 12/12 CTest tests. At `697efef`, opt-in sparse
checkpoints limit the headers scanned per variable lookup to the interval.
The same tests cover malformed tails, nulls and allocation caps. Against
conformance `523599f`, both builds passed 238 cases including reverse
reads and truncated opens, with 463 distinct assertions across builds.

The `benchmarks/bench.cpp` lists suite at `01ad49e` measured 2,048
variable strings in a fixed permutation. One local unoptimized GCC 14
run (three samples, medians) took 835 ms without checkpoints and 20 ms
with interval 32. Open cost rose from 0.005 to 0.608 ms. A visit took
7 ms. All three reads returned checksum 214528. These are observations
for that workload, not performance guarantees.

### Release evidence (14.4.7)

The [CI run for 2b9613b](https://github.com/YoungLionOrganization/ddm-core/actions/runs/50321554492)
passed all ten jobs including macOS and combined report auditing. The
newer source and corpus revisions above have separate local evidence.

At `647aa55`, CI and `scripts/release.py` share `scripts/conformance.json`.
All 14 synthetic history tests in `scripts/test_release.py` passed, including
mismatched full-length revisions. Readiness returned candidate and the gate
rejected the missing reviewed report. Final review remains open.

### Schema writer boundaries (7.1.6)

The candidate [writer worksheet](https://github.com/YoungLionOrganization/ddm-conformance/blob/0fa3af6bec39679c877b2e7bb81c80295b43e29679449a65d0b91c58ec765751/fixtures/schema-writer.md)
covers mode 5 fixed and inline records and modes 6, 7, 8, 9 and 12.
For one- and eight-byte metadata it checks exact zero- and single-row
writer output, duplicate IDs on read and write, and no output on rejection.
With Core `1e8ed9399a2a698df8e4ed037469552d36b7ed4b07739e95cb80306611199c5f`
both local provider configurations passed 218 cases each. The combined
coverage audit counted 419 distinct assertions. Independent fixture
approval is still pending.

### Schema record edits

At `6c224b9c983a4331139762995a8689f46c82ca8f29f33c746a47c0776b2f7ad1`,
`splice_schema_records` in `src/schema.cpp` copies validated row ranges
under an identical descriptor (7.1.7.1). At
`1e8ed9399a2a698df8e4ed037469552d36b7ed4b07739e95cb80306611199c5f`,
`record_extents` in `src/document.cpp` and `replace_schema_field` in
`src/profile_writer.cpp` rebuild the edited frame only (7.1.7.2).
`tests/numeric.cpp` exercises fixed and variable mode 5, modes 6–9 and
12, malformed input, count and size bounds, cancellation and preservation
of neighboring records. The two edits preserve the schema and field IDs.
Ordinals are positions, not persistent database IDs.

Local Linux x86-64 GCC 14.2 runs passed 12/12 CTest tests with providers
disabled and enabled. Candidate corpus
`3522bc10c6b450422fc367d38d7050d00573aeab05a66799f9fcd5c1b010a49c`
passed 176/176 in each configuration, including SCH-INLINE-APPEND,
SCH-INLINE-GROW, SCH-DEFAULTS-SET, SCH-OFFSET-TAIL-GROW and
SCH-CAPACITY-COMPACT. The combined audit found 335 distinct assertions.
Row-local tail compaction is exercised. Stable external overflow relocation
and publication under 7.1.7.3 remain open.

### FLOAT value API (3.1.7.1)

Core `3f8ed78351f8bf66d3d20f7bc14c7a8aedaa5ef9cfa2b39edcb02394388b120b`
implements raw IEEE values in `include/ddm/floating.hpp`, field conversion
in `src/numeric.cpp` and shared canonical conversion in `src/document.cpp`.
On Linux x86-64 with GCC 14.2, all 12 CTest tests passed, including
`tests/numeric.cpp` for payload and error boundaries. The installed-package
consumer in `tests/consumer/main.cpp` preserved a negative signaling NaN
through the StandardDDM 1.1 writer and reader.

Conformance `b371c8b08c89aaa38deab10213cb9d53988eb7615b3eacb621234a1d0057ed07`
uses spec `54794b8c401d15a8049cd33d59e1c215915940d66041fa10e52fe4c601215eaf`.
Both local runs (all four providers disabled and all enabled) passed 168
cases each with verified flags. The combined coverage audit counted 318
assertions, including the STD-FLOAT32 and STD-FLOAT64 raw and canonical
checks. These are candidate observations. Arithmetic, rounding and
cross-type comparison remain open under WD-010.

## Checkpoint at 8504254

The table describes that release candidate. The detailed baseline tables
record the original baseline for comparison.

| Area | Added and exercised | Open work |
| --- | --- | --- |
| StandardDDM | 1.1 mixed-root output from independently framed field and list children, nested-only registry declarations, and full validation of unused type descriptors. | List-root registry context, custom types, and independent checks of general writer output. |
| SchemaDDM | Mode 6 writing preserves omission and explicit NULL in the original presence layout. The C++ test matches the reference bytes with a 1.1 header. CLI vectors assert raw and resolved record values. | Logical schema migration, constraints, general hybrid layouts and independently verified writer output. |
| PackedDDM | One-pass list materialization for repacking, bounded decode for indexed codecs, and a CLI that explains its machine-width UINT encoding choice. | Signed and wider bit packing, general planner, composed block layouts and independently verified writer output. |
| ContainerDDM | Ordered directory metadata and bounded stored extent views for known, encrypted and opaque sections. | Public directory editing, stable object identities and relocation, and independent authentication and writer evidence. |
| ImmutableDDM | Snapshot copying validates the source and publishes a fresh path. The independent corpus checks exact bytes and existing-file rejection. | Content-addressed blocks, copy-on-write manifests, retained roots and garbage collection. |
| DeltaDDM | CLI generation and application of persisted byte edits. Bounded compaction verifies the digest chain and publishes the final snapshot. Independent vectors cover single-step reconstruction, corrupted target digests and behavior when SHA-256 is unavailable. | Semantic operations, streaming apply, persistent chain catalogs and independent chain vectors. |
| LazyDDM | Bounded shared caches, LRU and CLOCK policies, prefetch, and concurrent read tests. | Cross-implementation cache and budget evidence, wider access-path caching and streaming cursors. |
| MappedDDM | Retained byte and fixed scalar views. Mapped and buffered fallback tests cover backing lifetime. | Writable mapping, transactional commit, and an independent lifetime adapter. |
| BlobDDM | Raw and Zstd streaming writers and independent cross-chunk range tests, including bad CRC and range bounds. | Chunk encryption, mutable ranges, and large-object fault and memory measurements. |
| Common libraries | Bounded arbitrary-precision integer and exact decimal arithmetic, optional frame-based LZ4 and DEFLATE plus Zstd through a common compression interface, installable CMake package, and a runnable benchmark and fuzz build. | Wider metadata framing, custom registries, an operation-wide resource budget, general encoding composition, Merkle integrity and signatures. |

Local CMake verification exercised 11 test groups with all four optional
providers enabled and 11 with providers and mmap disabled. A separate project
configured and linked the installed package. The pinned independent CLI
corpus has 88 passing scenarios and 13 explicitly untested scenarios.
Its expectations cover selected reader and storage behavior, including
negative cases. The CI conformance matrix records both OpenSSL/Zstd settings
as separate artifacts. [Pinned corpus][current-corpus] · [CI](../.github/workflows/ci.yml)

The public v0.1.0 gate requires reviewed results for all nine profiles. The
candidate could be packaged while evidence and implementation items remained
open. See the [release guide](RELEASING.md).

[current-corpus]: https://github.com/YoungLionOrganization/ddm-conformance/tree/8a69c25c254f35af65f8e86090c68ea417053894e5ec5b64cd660b395aa85db8

## Status definitions

| Status | Meaning |
| --- | --- |
| COMPLETE | An implemented and exercised capability within the narrow scope of the row |
| PARTIALLY_IMPLEMENTED | A working subset with specific gaps |
| READ_ONLY | A parser exists for the layout and there is no corresponding layout writer |
| WRITE_ONLY | An encoder exists for the layout and there is no corresponding layout reader |
| IMPLEMENTED_BUT_UNTESTED | Code exists and the audited suite has no direct exercise for the named behavior |
| SPECIFICATION_ONLY | A design or draft rule exists and core has no implementation |
| NOT_IMPLEMENTED | The requested behavior has no implementation in core |
| BLOCKED | Completion requires a specific external decision or evidence |

`COMPLETE` on a narrow API row does not imply profile release readiness.
Compatibility below identifies the observed reader dispatch and writer version,
not an independent producer-by-reader compatibility result.

## Bootstrap and wire layout matrix

Versions in this table are wire versions. A layout marked R/W has both an
implementation that reads it and a public way to write it. Coverage evidence
uses `D` for [C++ document tests](../tests/document.cpp), `I` for [CLI tests](../tests/inspect.py),
and `F` for a draft fixture in the [companion inventory][fixtures].
A round trip checks the same implementation. Independent fixture testing here
means a checked-in vector was consumed or matched by an executable test.
Interoperability across implementations is `NOT_TESTED` for every layout.
An F reference by itself establishes draft fixture availability only.

| Profile and layout | Reader / writer versions | Logical data and coverage | Status and remaining work |
| --- | --- | --- | --- |
| Bootstrap, widths and field registry framing | R 1.0/1.1, W 1.0/1.1 | 16-byte prefix, five 1–8-byte width selections, little-endian header extent, UTF-8 registry names. Golden field vector and malformed width, magic/flags and truncation paths exercised through D/I. | PARTIALLY_IMPLEMENTED. Wider metadata and expanded header framing need a versioned design. |
| 1.1 optional feature envelopes | R/W 1.1 for field-root rebuilding | D/F cover opaque bytes, order and rejection for unsupported required features. The upgrade path preserves unchanged bytes. | PARTIALLY_IMPLEMENTED. Other profile builders lack envelope inputs. The repacker declines all envelopes. |
| StandardDDM field root | R/W 1.0/1.1 | Registry teaches static field types. Bodies store ID, length and value. D/I/F exercise the original 61-byte file, arbitrary-width integer preservation, lookup, writer and truncation. The candidate writer matches the golden field bytes. 1.1 supports dynamic, opaque and additional typed payloads. | PARTIALLY_IMPLEMENTED. The encoder couples registry declarations to body fields. It cannot express a declaration used only by a nested RECORD. No public field-registry enumeration, mutation or streaming writer. |
| StandardDDM list mode 0, heterogeneous | R 1.0/1.1, W 1.1 | Typed, length-delimited items including explicit NULL; I/F reader examples and truncated bodies. The heterogeneous writer mode has no direct baseline round-trip test. | PARTIALLY_IMPLEMENTED. Variable-size lookup scans prior framing. Nested RECORD keys need a registry, which list roots currently cannot carry. |
| StandardDDM list modes 1 and 2, homogeneous inline and fixed | R 1.0/1.1, W 1.1 | Shared logical type and individual lengths (1) or shared positive stride (2). I/F exercise non-native integer widths and truncated extents. | PARTIALLY_IMPLEMENTED. Mode 1 scans; mode 2 indexes directly. Fixed and homogeneous inline framing have no per-element nullability. Test every writer mode independently. |
| StandardDDM list mode 3, adaptive | R/W 1.1 | Shared type and per-block positive stride. General writer groups contiguous equal-width values. Existing PackedDDM adaptive cases exercise the same parser. | PARTIALLY_IMPLEMENTED. StandardDDM-specific boundary and independent fixture evidence remains incomplete. No planner, block-local mutation or per-block encoding variation. |
| StandardDDM list mode 4, offsets | R 1.0/1.1, W 1.1 | Optional validity bitmap and monotone offset table. I exercises valid empty vs NULL and invalid offsets; I also exercises repack to mode 4. | PARTIALLY_IMPLEMENTED. Writer interoperability and random nested access evidence are incomplete. |
| StandardDDM list mode 5, schema sequence | R/W 1.1 | Fixed or inline-variable fields share one schema descriptor. `encode_record_sequence` uses the schema writer and matching reader code. | IMPLEMENTED_BUT_UNTESTED. No dedicated StandardDDM mode 5 round-trip or independent exact-layout fixture is wired into the baseline. |
| StandardDDM mixed root | R 1.0/1.1 | Bounded field and list children in required directory entries 0 and 1. I covers both child access paths and a wrong child kind. | READ_ONLY. `encode_container` emits ContainerDDM. Add a mixed-root writer using bounded directory framing and independent child validation. |
| SchemaDDM mode 5, fixed and inline variable | R 1.0/1.1, W 1.1 | Shared schema ID, revision and physical widths. D/F cover fixed access, inline fields and truncated record boundaries. | PARTIALLY_IMPLEMENTED. Fixed records derive addresses directly, variable records scan envelopes. No schema constraint engine or record mutation. |
| SchemaDDM mode 6, presence and validity | R 1.0/1.1 | D/F cover missing, typed NULL and malformed bitmaps. | READ_ONLY. The writer emits successor mode 7 even when every field has no default. |
| SchemaDDM mode 7, presence, validity and defaults | R/W 1.1 | D/F cover raw absence, default resolution and present NULL. Defaults are length-delimited values. | PARTIALLY_IMPLEMENTED. No constraint enforcement beyond physical framing, required/optional and nullable checks. Revision does not drive migration. |
| SchemaDDM mode 8, fixed prefix and offset tail | R/W 1.1 | D/F cover fixed fields, variable spans, empty spans, record length and offset rejection. | PARTIALLY_IMPLEMENTED. Indexed fields within the chosen record, with sequential lookup of the record envelope. No bitmap or overflow combinations in this mode. |
| SchemaDDM mode 9, capacity and inline overflow tail | R/W 1.1 | D/F cover capacity boundaries, zero padding and contiguous overflow extents. Overflow is addressed within the same bounded record. | PARTIALLY_IMPLEMENTED. No shared overflow store, object relocation or transactional growth API. |
| SchemaDDM versioned or general hybrid layout | No general parser or writer | Dynamic descriptors are understood in existing layouts. The schema identity includes a revision. | SPECIFICATION_ONLY for coexisting physical schema revisions and independent logical schema evolution. A versioned descriptor and migration rules are needed. |
| PackedDDM modes 1, 2 and 3, inline, fixed and adaptive | R 1.0/1.1, W 1.1 | Shared type; inline lengths, positive shared stride or block-level strides. I/F cover non-native widths, block boundaries and truncation. D covers the general sequence writer. | PARTIALLY_IMPLEMENTED. No general adaptive encoding planner or block replacement API. |
| PackedDDM mode 5, fixed records | R 1.0/1.1, W 1.1 | D/F reader vectors; `encode_record_sequence` accepts fixed schema descriptors for this profile. A zero-width field is rejected. | PARTIALLY_IMPLEMENTED. Dedicated PackedDDM writer round-trip and independent writer comparison are missing. |
| PackedDDM mode 7, RLE | R/W 1.1 | Positive repeats and bounded runs for a shared type. I/F exercise run boundaries and nonpositive repeat or truncation rejection. D exercises the general writer and UINT convenience path. | PARTIALLY_IMPLEMENTED. No adaptive block integration or mutable runs. |
| PackedDDM mode 8, bit-packed UINT | R/W 1.1 for 1–64 bits | I/F exercise unused bits, truncation and non-byte-aligned indexing. D exercises `encode_packed_uint`, which can emit mode 8 when it wins its size comparison. | PARTIALLY_IMPLEMENTED. No explicit general writer mode, signed packing, null bitmap or widths above 64 bits. Those extensions need assigned framing. |
| PackedDDM mode 9, dictionary | R/W 1.1 | Shared logical type, payload entries, ordinal indices; I/F exercise index bounds and repack, D exercises writing. Writer deduplicates byte-identical entries. | PARTIALLY_IMPLEMENTED. No per-block dictionaries, logical interning or mutation. |
| Additional PackedDDM transforms | No profile dispatch | Width table, frame of reference, delta and composed encodings are design concepts. | SPECIFICATION_ONLY for their PackedDDM wire composition. |
| ContainerDDM bounded directory | R 1.0/1.1, W 1.1 | Nested complete child documents, section IDs, independent child widths, contiguous extents. D/I/F cover known and opaque optional sections and required unknown rejection during validation. Multi-level nesting and depth limits need direct vectors. | PARTIALLY_IMPLEMENTED. No directory enumeration/edit API, typed opaque section views, compaction, or section relocation workflow. |
| ContainerDDM authenticated section | R/W 1.1, OpenSSL required | AES-256-GCM extent with key ID, nonce, tag, and AAD tying it to the directory identity. D/F cover valid data, missing keys, AAD tampering and optional-provider behavior. | PARTIALLY_IMPLEMENTED. Whole section is authenticated into memory. No general transform descriptor, key lifecycle or authenticated blob chunks. |
| ContainerDDM section-root reference | R 1.0/1.1, raw payload input in 1.1 formats | Immediate-parent ContainerDDM section ID with child-local REF width. I validates known and dangling references. | PARTIALLY_IMPLEMENTED. No object-level target, identity registry, traversal limit, or writer API accepting parent context. Standalone validating writers cannot build children with these references directly. |
| ImmutableDDM snapshot semantics | Existing formats at fresh paths | D covers atomic fresh-path publication and existing-destination rejection, including delta output. No separate wire profile. | PARTIALLY_IMPLEMENTED. No content-addressed blocks, manifests, copy-on-write roots, Merkle verification, version management or garbage collection. |
| DeltaDDM mode 11, persistent byte edits | R/W 1.1; applying uses OpenSSL SHA-256 | D/F cover ordered base-coordinate edits, digest verification for both inputs and output, malformed extents and fresh-path publication. | PARTIALLY_IMPLEMENTED. No patch generation, semantic operations, streaming apply, chain validation or compaction. |
| LazyDDM access semantics | Existing readable formats via `open_file` | Bounded random file reads with deferred payload validation. D/I exercise selective access; many layouts still scan framing. No separate wire profile. | PARTIALLY_IMPLEMENTED. No reusable source interface, cursor iterator, cache, prefetch or deferred-error policy. |
| MappedDDM access semantics | Existing readable formats via `open_mapped` | D tests read-only mapping and copying reader ownership. POSIX and Windows have mapping paths with file fallback. | PARTIALLY_IMPLEMENTED. Public values are copies. No zero-copy or typed views, explicit fallback exercise, mutable mappings or transaction model. |
| BlobDDM mode 10, raw and single-frame Zstd chunks | R/W 1.1; raw built in, Zstd optional | D/F cover raw and compressed round trips, ranges spanning chunks, CRC errors and provider status. | PARTIALLY_IMPLEMENTED. No streaming import/export, append or range replacement, codec negotiation, per-chunk encryption or general large-blob memory evidence. |

Sources for layout dispatch and construction are [document.cpp](../src/document.cpp),
[writer.cpp](../src/writer.cpp), [profile_writer.cpp](../src/profile_writer.cpp),
the [1.0 bootstrap draft][bootstrap] and the [1.1 draft][format].

## Public API and common systems

| Public API or subsystem | Status | Implemented behavior and gap |
| --- | --- | --- |
| `BinaryReader::position/read_bytes/read_uint_le`, `BinaryWriter::position/write_bytes/write_uint_le` | PARTIALLY_IMPLEMENTED | Native-width integers and checked cursor operations. [Binary tests](../tests/binary.cpp) exercise success at widths 1–8, cursor/output preservation and overlapping writes. No arbitrary-width unsigned metadata or separately checked host-size narrowing. |
| `DocumentReader::open_memory/open_file/open_mapped/is_mapped` | PARTIALLY_IMPLEMENTED | Validates bootstrap and applicable descriptors, defers values, and shares backing state. File access is seek/read, with shared-state locking. Mapped data requires a stable file; untrusted external truncation is outside that lifetime contract. |
| `version/features/info/profile/root_kind` | COMPLETE | Expose parsed header and profile facts, widths and raw optional envelope order. Values remain tied to the reader lifetime where the API returns a span. |
| `field/at/section` | PARTIALLY_IMPLEMENTED | Selective bounded queries and absence. Coverage follows the layout matrix. No complete streaming iterator, typed registry enumeration or public descriptor enumeration. |
| `record_field/schema_info/resolved_record_field` | PARTIALLY_IMPLEMENTED | Logical schema ID/revision, original record lookup and fallback only for an absent field in an existing record. No distinct physical layout revision or registry selection. |
| `nested_at/nested_field/map_entry` | PARTIALLY_IMPLEMENTED | 1.1 supports LIST, TUPLE, RECORD, UNION, SET and MAP access. MAP values can nest. MAP keys and SET identities are restricted to the draft scalar identity set with padded-integer duplicate detection. No composite key equality or canonical reference-key design. |
| `FieldValue`, built-in INT/UINT and temporal types | PARTIALLY_IMPLEMENTED | Preserve raw arbitrary-width little-endian values under one logical ID per type. No public checked arithmetic, text conversion, signed/unsigned conversion, growth logic or native fast path for arithmetic. |
| FLOAT | PARTIALLY_IMPLEMENTED | Preserves IEEE binary32/binary64, validates payload width and canonicalizes signed zero and NaNs. No public FLOAT arithmetic, checked conversion, explicit rounding, or independent full bit-pattern matrix. |
| `decimal_parts` and DECIMAL | PARTIALLY_IMPLEMENTED | Validates and borrows the exact signed coefficient and exponent. Canonicalization removes trailing decimal zeros under a work budget. No arithmetic, scale/precision policy, rounding or text conversion. |
| `canonical_bytes` | PARTIALLY_IMPLEMENTED | Canonicalizes draft scalar and composite data, sorting RECORD fields and MAP/SET identities. Correctly excludes opaque and context-dependent references. Missing registry namespaces, public compare/equal/hash APIs and compatibility evidence for cross-registry identities. |
| Field registry and DYNAMIC/OPAQUE | PARTIALLY_IMPLEMENTED | Resolves document-local static declarations and version-gated dynamic descriptors; 1.1 OPAQUE preserves explicitly framed bytes. Unknown raw type IDs are unsupported when examined. No generic fallback for unknown field registry entries or undeclared IDs. No standalone registry API. |
| Type, Schema, Object, Reference and Profile registries | PARTIALLY_IMPLEMENTED | Built-in dispatch, a local schema descriptor and a container section index provide subsets. No custom type metadata, versioned registry catalog, inheritance/overrides, safe registry transactions, or object identities. |
| Encoding and Codec registries | NOT_IMPLEMENTED | Profile-specific code implements RAW, inline, fixed/adaptive widths, offsets, RLE, dictionary, bounded bit packing and optional Zstd. Reusable descriptors, registry dispatch and encoding pipelines are missing. |
| `resolve_reference` | PARTIALLY_IMPLEMENTED | Resolves the immediate container parent's section by ID, verifies target profile on open and keeps state alive. Full validation checks identity without recursively following reference edges. No arbitrary path or chain resolution. |
| `blob_size/blob_range` | PARTIALLY_IMPLEMENTED | Logical size and bounded range lookup across checksummed chunks, with exact Zstd output validation. The reader materializes each touched chunk and the returned range. |
| `delta_info/delta_edit/encode_delta_document/apply_delta_document/apply_snapshot_delta` | PARTIALLY_IMPLEMENTED | Persist and interpret base-coordinate byte edits, verify stored content identity with SHA-256 and validate the resulting document before publication. Edit enumeration copies insertion payloads. No semantic patching or chain management. |
| `encode_standard_fields`, both `encode_standard_fields_v1_1` overloads | PARTIALLY_IMPLEMENTED | Minimal bootstrap widths or explicit 1.1 context widths, retained feature envelopes and validation of the output. Context-dependent nested payloads are supplied preframed. No separate nested-only declarations or caller-defined general writer limits. |
| `encode_sequence/encode_record_sequence/encode_schema_records/encode_packed_uint` | PARTIALLY_IMPLEMENTED | Implements the modes in the layout matrix. Callers supply valid payload spans and explicit context widths except for the UINT helper. The helper compares fixed, RLE and bit-packed output sizes for machine-width UINT. |
| `encode_container/encode_encrypted_section/encode_blob` | PARTIALLY_IMPLEMENTED | Builders use bounded output buffers. Section encryption produces a standalone encrypted extent for a matching directory entry. No streaming sink or chunk/section mutation. |
| `publish_document/publish_snapshot/upgrade_document_file` | PARTIALLY_IMPLEMENTED | Same-directory staging, file flush and validation before replace or fresh-path publication. Upgrade changes the outer minor byte and preserves exact body bytes and child versions. No file conflict protocol, portable durability contract or crash/short-write fault harness. |
| `repack_sequence` and converter | PARTIALLY_IMPLEMENTED | Repack preserves selected values for supported list layouts and rejects records, structured profiles and feature envelopes. The CLI stages replacement after validation. No cross-schema or general cross-profile converter, streaming conversion, or automatic metadata width migration. |
| `crc32c` and `sha256` | PARTIALLY_IMPLEMENTED | CRC32C primitive and OpenSSL SHA-256 primitive tested with known digests. CRC32C checks stored blob chunks; SHA-256 verifies whole snapshot/delta bytes. No checksummed general sections, Merkle integrity or signatures. |
| `zstd_available/compress_zstd/decompress_zstd` | PARTIALLY_IMPLEMENTED | Optional bounded single-frame provider and exact expected output size. LZ4, DEFLATE, codec registry and a configurable decompression ratio are absent. |
| `aes_gcm_available/encrypt_aes256_gcm/decrypt_aes256_gcm` | PARTIALLY_IMPLEMENTED | Optional authenticated encryption using OpenSSL, random nonces, caller-owned AAD/key policy and distinct authentication/provider failures. No common provider interface or key rotation workflow. |
| `validate_all`, `ReadLimits` and errors | PARTIALLY_IMPLEMENTED | Typed reason, byte offset and optional field ID. Traverses known sections and recursively validates known values. Current limits cover header bytes, entries, value bytes, value depth and container depth. Missing aggregate work/allocation budget, independent limit classes and categorized diagnostics/reporting. |
| Analyzer, optimizer and CLI | PARTIALLY_IMPLEMENTED | `ddm-inspect` validates, analyzes basic header metrics, inspects one field or element, upgrades and repacks. Exit behavior and safe replacement have executable tests. No machine-readable reports, sections/records/keys tooling, full cost model, workload analyzer or deployment-grade command surface. |
| Test and benchmark infrastructure | PARTIALLY_IMPLEMENTED | Local binary, document, transform and CLI suites, a parser fuzz target, CI provider variants and platform builds. No benchmark executable, comprehensive property tests, dedicated per-layout fuzz targets or storage fault injection. |
| Conformance and release | BLOCKED | Draft companion vectors and a source candidate workflow are present. Reviewed executable compatibility evidence and a report assigning passing results to all four gate profiles are required for v0.1.0 release. |

Sources for public contracts and tooling are [binary.hpp](../include/ddm/binary.hpp),
[document.hpp](../include/ddm/document.hpp), [writer.hpp](../include/ddm/writer.hpp),
[storage.hpp](../include/ddm/storage.hpp), [transform.hpp](../include/ddm/transform.hpp),
[ddm-inspect.cpp](../tools/ddm-inspect.cpp) and the [release script](../scripts/release.py).

## Priority findings and dependencies

| Order | Finding | Affected code and required work |
| --- | --- | --- |
| 1 | Metadata and logical integer limits are separate. The format can preserve wide INT/UINT payloads today; core size/count/offset metadata uses `uint64_t`, width markers 1–8, fixed 16-byte bootstrap and two-byte header extent. | Start with [binary.cpp](../src/binary.cpp), [document.cpp](../src/document.cpp) and both writer paths. Add checked arbitrary-width primitives and a native narrowing boundary. A wire representation beyond the draft's 1–8 octets requires an explicit negotiated format decision and legacy vectors. Keep the current candidate bootstrap and field-body framing readable. |
| 2 | Resource budgets do not bound the complete operation. Entry and value limits can be spent repeatedly across values, records or sections. Delta apply copies all edits before checking the actual reconstruction, and canonicalization builds recursive intermediate buffers. Allocation errors are outside the current document error type's implemented handling. | Add aggregate allocation, logical output, work and recursion budgets to shared read/write paths. Apply bounds before allocation and distinguish resource failure from malformed spans and provider errors. Add injected failure and pathological-but-valid cases. |
| 3 | A type ID can be accepted without validation if no value exercises it. Homogeneous list/dictionary types are assigned at open, and schema types are stored in descriptors; empty sequences and zero-record schemas can therefore pass full validation with a declared type that would fail on a populated input. | Define version- and context-aware type checks for descriptor sites and enforce them independently of payload iteration. Keep intentionally opaque features and sections governed by their own optionality rules. Add positive empty and negative unsupported-descriptor vectors. |
| 4 | Dynamic framing is accepted more broadly in the reader than the current 1.1 description. The reader unwraps `DYNAMIC` in each typed child and selected sequence values. The draft assigns `DYNAMIC` to field-registry and schema descriptors and defines LIST/TUPLE items and UNION discriminators as types of actual values. | Resolve whether a typed item may carry a dynamic descriptor. Apply the resulting rule consistently across direct access, full validation and writing. Compatibility vectors should cover valid field use and the allowed outcome in item positions. |
| 5 | A reference-bearing child requires its enclosing directory during validation. The standalone builders fully validate their output before they can return it, so a caller cannot compose section-root references through those builders without separately constructing child bytes. Optional unknown sections have no public opaque-body accessor. | Provide container-aware child staging and validation, an opaque section enumeration/view API, and stable identity rules for nested and relocated objects. Add read/write evidence for valid reference composition, dangling IDs and preservation of unknown optional sections. |
| 6 | Composite framing gets parsed and copied more than once. Field/sequence scans validate owning vectors. Nested access validates the tree and then iterates again. Repacking indexes each item; modes 0 and 1 rescan from the start for each ordinal. Repacking also retains source widths even when the destination introduces a larger ordinal or offset. | Introduce shared bounded cursors or borrowed spans with explicit lifetime. Stream repacking in one pass, then plan destination widths, especially for context-dependent payloads. Budget both staged payloads and metadata arrays. Use the logical model to check preservation, including NULL vs missing and opaque data. |
| 7 | Schema evolution, canonical semantics and growth depend on stable registries. Currently a nested RECORD resolves the document field registry even when inside a list root whose registry must be empty. Canonical RECORD bytes sort numeric IDs with no namespace. The overflow tail is a local record encoding and supplies no general relocation machinery. | Extend schema/registry identity first. Version logical schema separately from physical layouts, define constraints and compatible width growth, and specify canonical namespace/reference identity before exposing cross-document hashes. Preserve original IDs, explicit nulls, unknown optional bytes and field lengths. |
| 8 | Several independent writer and reader paths duplicate framing or policy. Field roots, UINT packing and the general profile writer produce their own bootstraps. Memory payload parsing and random file parsing use different cursor paths. Some widths are dictated by the format, while `encode_container` derives length and offset widths from the output budget rather than actual size. | Keep wire-constant fields fixed where the draft assigns them, and centralize checked metadata emit/read rules for configurable widths. Keep both paths under the same tests before reducing duplication. Large blobs require a bounded source and sink, chunk budgets and incremental transforms. |
| 9 | Atomic visibility is tested for basic publication, but recovery and concurrent use need evidence. On POSIX the file is synced before rename or link; the parent directory is not synced after publication. A mapped reader also relies on stable underlying bytes during its lifetime. | Specify the durability guarantee per platform, add file and parent-directory persistence where promised, and test interrupted publication, existing-target preservation, disk-full/short I/O and mapping failure. These properties underpin the immutable block, delta chain and future mutation APIs. |
| 10 | Missing reusable encoders and transforms restrict profile parity and optimization. Current planner minimizes three machine-width UINT encodings; metadata, nested types, compression and random-access cost are outside the comparison. | Grow shared encoding descriptors, version negotiation, codec provider integration and schema-aware conversion before adding a general planner. Couple each wire addition with an assigned identifier, malformed tests and an independent vector. Add comparable workload measurements before claiming performance. |
| 11 | No published interoperability result closes the release gate. A documentation vector, same-core round trip, candidate archive and green CI build each supply different evidence. | Turn the companion vectors into a reviewed runnable corpus with exact revision pins. Record positive, negative, version and legacy-producer cases per layout, and record results for StandardDDM, SchemaDDM, PackedDDM and ContainerDDM in the manifest's reviewed report. |

## Incremental verification log

### 2.1.5, 2.1.5.1–2.1.5.3, 2.1.6 — Checked arithmetic, narrowing, stream cursors & bounded sub-cursors
- Implementation: [binary.hpp](../include/ddm/binary.hpp), [binary.cpp](../src/binary.cpp), [stream_io.hpp](../src/stream_io.hpp), [document.cpp](../src/document.cpp), [writer.cpp](../src/writer.cpp), [profile_writer.cpp](../src/profile_writer.cpp), [revisions.cpp](../src/revisions.cpp), [blob_stream.cpp](../src/blob_stream.cpp), [reencode.hpp](../src/reencode.hpp), [schema.cpp](../src/schema.cpp).
- Tests: `test_checked_arithmetic_and_narrowing` and `test_bounded_subcursors` in [tests/binary.cpp](../tests/binary.cpp), `stream_cursor_contract` in [tests/blob_stream.cpp](../tests/blob_stream.cpp).
- Observed verification: CMake GCC (`g++` 13.3.0 `-O2 -Wall -Wextra -Wconversion -Werror`) 12/12 passed; CMake Clang (`clang++` 18.1.3 `-Wall -Wextra -Wconversion -Werror`) 12/12 passed; CMake GCC ASan/UBSan (`g++` 13.3.0 `-DDDM_ENABLE_SANITIZERS=ON -O1 -g -Wall -Wextra -Wconversion -Werror`) 12/12 passed.

### 2.2.4, 2.2.7 — Shared header framing and safe feature-envelope preservation
- Implementation: [header.hpp](../src/header.hpp), [writer.hpp](../include/ddm/writer.hpp), [storage.hpp](../include/ddm/storage.hpp), [document.cpp](../src/document.cpp), [reencode.hpp](../src/reencode.hpp), [writer.cpp](../src/writer.cpp), [profile_writer.cpp](../src/profile_writer.cpp), [blob_stream.cpp](../src/blob_stream.cpp), [storage.cpp](../src/storage.cpp), [schema.cpp](../src/schema.cpp).
- Tests: `test_feature_envelopes_and_repack` in [tests/document.cpp](../tests/document.cpp); schema feature preservation and widening rejection in [tests/numeric.cpp](../tests/numeric.cpp).
- Observed verification: CMake GCC (`g++` 13.3.0 `-O2 -Wall -Wextra -Wconversion -Werror`) 12/12 passed; CMake Clang (`clang++` 18.1.3 `-Wall -Wextra -Wconversion -Werror`) 12/12 passed; CMake GCC ASan/UBSan (`g++` 13.3.0 `-DDDM_ENABLE_SANITIZERS=ON -O1 -g -Wall -Wextra -Wconversion -Werror`) 12/12 passed.

### 2.1.7, 2.1.7.1–2.1.7.3, 2.1.8 — Centralized fixed-point metadata width planning and boundary tests
- Implementation: [writer.hpp](../include/ddm/writer.hpp), [width_plan.hpp](../src/width_plan.hpp), [writer.cpp](../src/writer.cpp), [profile_writer.cpp](../src/profile_writer.cpp).
- Tests: `test_width_planning_and_boundaries` in [tests/document.cpp](../tests/document.cpp) covering 1..8-byte boundaries (`255/256`, `65535/65536`, up to `UINT64_MAX`), fixed-point nested cascade, independent `offset`/`length`/`id` widening, and `reject` vs `reencode` outcomes.
- Observed verification: CMake GCC (`g++` 13.3.0 `-O2 -Wall -Wextra -Wconversion -Werror`) 12/12 passed; CMake Clang (`clang++` 18.1.3 `-Wall -Wextra -Wconversion -Werror`) 12/12 passed; CMake GCC ASan/UBSan (`g++` 13.3.0 `-DDDM_ENABLE_SANITIZERS=ON -O1 -g -Wall -Wextra -Wconversion -Werror`) 12/12 passed.

### 6.1.6, 6.1.6.1–6.1.6.4 — Automatic width growth and complete nested re-encoding
- Implementation: [writer.hpp](../include/ddm/writer.hpp), [reencode.hpp](../src/reencode.hpp), [width_plan.hpp](../src/width_plan.hpp), [writer.cpp](../src/writer.cpp).
- Tests: `test_automatic_width_growth` in [tests/document.cpp](../tests/document.cpp) covering 255->256 LEN transitions, independent ID/TYPE/REFERENCE widening across RECORD/LIST/MAP/SET/TUPLE/UNION/DECIMAL/DYNAMIC/CUSTOM_TYPE, `reencode_container_section` REFERENCE migration, opaque rejection under `reencode`, and atomic rejection under `reject` policy and output budget overflow.
- Observed verification: CMake GCC (`g++` 13.3.0 `-O2 -Wall -Wextra -Wconversion -Werror`) 12/12 passed (0.88s); CMake Clang (`clang++` 18.1.3 `-Wall -Wextra -Wconversion -Werror`) 12/12 passed (0.88s); CMake GCC ASan/UBSan (`g++` 13.3.0 `-DDDM_ENABLE_SANITIZERS=ON -O1 -g -Wall -Wextra -Wconversion -Werror`) 12/12 passed (3.65s).

### 2.3, 2.3.3–2.3.7 — Unified operation context, independent resource accounting, cancellation, boundary translation and deterministic diagnostic paths
- Implementation: [context.hpp](../include/ddm/context.hpp), [document.hpp](../include/ddm/document.hpp), [error_boundary.hpp](../src/error_boundary.hpp), [document.cpp](../src/document.cpp), [writer.cpp](../src/writer.cpp), [profile_writer.cpp](../src/profile_writer.cpp), [reencode.hpp](../src/reencode.hpp), [width_plan.hpp](../src/width_plan.hpp), [storage.cpp](../src/storage.cpp), [revisions.cpp](../src/revisions.cpp), [lazy.cpp](../src/lazy.cpp), [blob_stream.cpp](../src/blob_stream.cpp), [integer.cpp](../src/integer.cpp), [decimal.cpp](../src/decimal.cpp), [numeric.cpp](../src/numeric.cpp), [schema.cpp](../src/schema.cpp), [schema_catalog.cpp](../src/schema_catalog.cpp), [semantic_delta.cpp](../src/semantic_delta.cpp), [mapped_edit.cpp](../src/mapped_edit.cpp), [block_manifest.cpp](../src/block_manifest.cpp), [stream_io.hpp](../src/stream_io.hpp), [ddm-inspect.cpp](../tools/ddm-inspect.cpp).
- Tests: `test_operation_context_and_diagnostics` in [tests/document.cpp](../tests/document.cpp), `OperationContext`/cancellation/deadline/migration/delta tests in [tests/numeric.cpp](../tests/numeric.cpp), `test_operation_context` in [tests/lazy.cpp](../tests/lazy.cpp), `operation_context_and_boundaries` in [tests/blob_stream.cpp](../tests/blob_stream.cpp), and `exercise_operation_context` in [tests/revisions.cpp](../tests/revisions.cpp).
- Observed verification: CMake GCC (`g++` `-O2 -Wall -Wextra -Wconversion -Werror`) 12/12 passed (2.28s); CMake Clang (`clang++` `-Wall -Wextra -Wconversion -Werror`) 12/12 passed (3.40s); CMake GCC ASan/UBSan (`g++` `-DDDM_ENABLE_SANITIZERS=ON -O1 -g -Wall -Wextra -Wconversion -Werror`) 12/12 passed (4.46s).

### 3.2.6 — Lazy borrowed composite traversal, streaming canonicalization and streaming SHA-256
- Implementation: [transform.hpp](../include/ddm/transform.hpp), [transform.cpp](../src/transform.cpp) (move-only `Sha256Hasher`), [view.hpp](../include/ddm/view.hpp) (`BorrowedFieldValue`, `BorrowedMapEntry`, `CompositeNodeView`), [document.hpp](../include/ddm/document.hpp), and [document.cpp](../src/document.cpp) (`DocumentReader::nested_at_view`, `nested_field_view`, `map_entry_view`, `visit_composite_iterative`, `stream_canonical_bytes`, `canonical_sha256`).
- Tests: `Sha256Hasher` tests in [tests/transform.cpp](../tests/transform.cpp) and `test_lazy_composite_and_streaming_canonical` in [tests/document.cpp](../tests/document.cpp) covering zero-copy borrowed child/field/map views, iterative pre-order traversal (`max_value_depth`, `max_nodes`, early stop, cancellation), byte-for-byte canonical parity across scalars and >8-entry unsorted `RECORD`/`SET`/`MAP` trees, duplicate rejection before streaming output, `canonical_sha256` parity, and `< 4096`-byte peak/cumulative allocation caps with zero net materialization on a 32 KiB+ nested tree.
- Observed verification: CMake GCC OFF (`-O2 -Werror`) 12/12 passed (0.99s); CMake GCC ON (`-DDDM_WITH_OPENSSL=ON -DDDM_WITH_DEFLATE=ON`) 12/12 passed (1.49s); CMake Clang OFF (`-Werror`) 12/12 passed (1.46s); CMake GCC ASan/UBSan ON 12/12 passed (6.55s).

### 6.1.7, 6.1.7.1–6.1.7.4 — StandardDDM nested composite and standalone list mutations
- Implementation: [writer.hpp](../include/ddm/writer.hpp) (`TypedValueInput`, `NestedPathSegment`, `NestedMutation`, `mutate_standard_nested`, `ListMutation`, `mutate_standard_list`), [writer.cpp](../src/writer.cpp), and [profile_writer.cpp](../src/profile_writer.cpp).
- Tests: `test_standard_nested_and_list_mutations` in [tests/document.cpp](../tests/document.cpp) covering `RECORD`/`LIST`/`TUPLE`/`MAP`/`SET`/`UNION`/`DYNAMIC` mutations, canonical `expected` and key/element uniqueness checks, unambiguous `field_name` vs duplicate-name rejection, `mutate_standard_list` across modes `0..4` (`offsets` nullability/offsets, `adaptive` block regrouping, `fixed` stride guard, `variable`, `heterogeneous` conversion, 1.0 version and `list_registry_feature` preservation), opaque protection, and 1->2B width growth under `WidthGrowthPolicy::reject` vs `reencode`.
- Observed verification: CMake GCC OFF 12/12 passed; CMake GCC ON (`-DDDM_WITH_OPENSSL=ON -DDDM_WITH_DEFLATE=ON`) 12/12 passed (1.42s); CMake Clang OFF 12/12 passed (1.44s); CMake GCC ASan/UBSan ON 12/12 passed (6.87s); Makefile `make test CXX=g++ CXXFLAGS="-std=c++20 -O2 -Wall -Wextra -Wconversion -Werror"` passed.

### 9.1.6, 9.1.8 — ContainerDDM directory width growth, mutation preflight and mixed-profile cross-version coverage
- Implementation: [writer.hpp](../include/ddm/writer.hpp) (`plan_container_mutation`, 6-arg `mutate_container` with `WidthGrowthPolicy`) and [profile_writer.cpp](../src/profile_writer.cpp) (`emit_directory`, `prepare_container_mutation`, `encode_directory`, `plan_container_mutation`, `mutate_container`).
- Tests: `test_container_growth_and_mixed_profiles` in [tests/document.cpp](../tests/document.cpp) covering 1B -> 2B -> 4B directory offset width growth, `plan_container_mutation` growth diagnostics, `WidthGrowthPolicy::reject` vs `reencode`, section-local insertion/replacement/removal, encrypted section AAD preservation, and mixed `StandardDDM`/`SchemaDDM`/`PackedDDM` containers across `v1.0` and `v1.1`.
- Observed verification: CMake GCC OFF 12/12 passed (0.97s); CMake GCC ON (`-DDDM_WITH_OPENSSL=ON -DDDM_WITH_DEFLATE=ON`) 12/12 passed (1.46s); CMake Clang OFF 12/12 passed (1.43s); CMake GCC ASan/UBSan ON 12/12 passed (7.45s); Makefile `make -j2 test CXX=g++ CXXFLAGS="-std=c++20 -O2 -Wall -Wextra -Wconversion -Werror"` passed.

### 2.2.8 — Independent header negotiation, version-skew, unknown-bit and header-limit conformance vectors
- Independent fixtures and tooling: `ddm-conformance@a89368aa36d4767c58514434a1b40d3621c96e6442ec3ee9e34ea417f28c9b2f` ([fixtures/header-negotiation.md](../../ddm-conformance/fixtures/header-negotiation.md), [fixtures/cases.json](../../ddm-conformance/fixtures/cases.json), [tools/adapter/main.cpp](../../ddm-conformance/tools/adapter/main.cpp), [tools/lint_corpus.py](../../ddm-conformance/tools/lint_corpus.py), [tools/test_runner.py](../../ddm-conformance/tools/test_runner.py)).
- Coverage: 22 hand-crafted cases across v1.0 (25B) and v1.1 (41B) vectors exercising bad magic, truncated bootstrap, unsupported major/minor versions, v1.0 rejection of v1.1-only profiles (`BlobDDM`/`DeltaDDM`) and float types, unknown base header flags, zero/9-byte metadata widths, invalid root kind, `header_size < 16` / past EOF, truncated registry, v1.0 trailing header bytes, v1.1 optional vs unknown-required feature envelopes, invalid envelope flags, feature ID 0, duplicate feature IDs, and truncated envelopes.
- Observed verification against `ddm-core@91c0aa9b873310415028aad05ef0e032f662f0e7aa679862acc9bde6b34c58c3`:
  - `python3 tools/lint_corpus.py --self-test`: `PASS` (`44 vectors, 148 cases, 278 assertions, 0 not_tested`).
  - `python3 tools/test_runner.py`: `PASS` (mock checks verify runner logic only).
  - `run_vectors.py` Release Providers-OFF (`ddm-inspect` + `ddm-conformance-adapter`): `PASS: 148 | FAIL: 0 | ERROR: 0 | NOT_TESTED: 0`.
  - `run_vectors.py` Release Providers-ON (`--openssl --deflate`): `PASS: 148 | FAIL: 0 | ERROR: 0 | NOT_TESTED: 0`.

## Verification at the baseline revision

- The exact core commit passed the five observed CI jobs. These covered Linux
  GCC and Clang Make builds, the Windows MSVC CMake build, Linux ASan/UBSan
  and the 2,000-run single-seed parser fuzz smoke, and a Linux CMake build
  with Zstd and OpenSSL enabled. [GitHub Actions run][ci]
- CMake registers four test groups for binary primitives, documents,
  transforms and the inspect CLI. Make exposes corresponding test commands and the fuzz smoke.
  CI coverage builds shared code paths with providers enabled and disabled.
  macOS, AArch64, ThreadSanitizer, dedicated target fuzzing, fault injection,
  independently executed full conformance and benchmark metrics are
  `NOT_TESTED` for this baseline. [CI workflow](../.github/workflows/ci.yml)
- The local release-manifest commands returned `ddm-core v0.1.0` from
  `check`, `candidate` from `readiness`, and a nonzero gate result
  requesting a reviewed conformance report. The manifest's report field is
  unset. The workflow can stage a commit-stamped candidate when CI passes.
  [Release manifest](../release/release.json) · [Publish workflow](../.github/workflows/publish.yml)

[spec]: https://github.com/YoungLionOrganization/ddm-spec/tree/741201b4b2b0d17d37f938e7b98ee978e0460f3ba8602b3f6e898c969701f436
[bootstrap]: https://github.com/YoungLionOrganization/ddm-spec/blob/741201b4b2b0d17d37f938e7b98ee978e0460f3ba8602b3f6e898c969701f436/BOOTSTRAP-DRAFT.md
[format]: https://github.com/YoungLionOrganization/ddm-spec/blob/741201b4b2b0d17d37f938e7b98ee978e0460f3ba8602b3f6e898c969701f436/FORMAT-1.1.md
[conformance]: https://github.com/YoungLionOrganization/ddm-conformance/tree/e143653adda5cfc2249e0aeb12a9f90e583d1406e6117a774caabe770b670e46
[fixtures]: https://github.com/YoungLionOrganization/ddm-conformance/tree/e143653adda5cfc2249e0aeb12a9f90e583d1406e6117a774caabe770b670e46/fixtures
[ci]: https://github.com/YoungLionOrganization/ddm-core/actions/runs/47182392195

### Release evidence (14.2.7)

The corpus check now requires positive output evidence from a cited
approved case per profile. All 18 release tests passed locally, including
negative-only claims and unrelated positive cases. The report remains
absent. Independent review, the full layout matrix and release approval
remain outstanding.
