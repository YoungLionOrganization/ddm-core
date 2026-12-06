# Reference core delivery roadmap

The milestones below describe engineering work. Release claims require evidence for each supported profile, its version and every required layout. Use sections 5–17 of the [master brief](https://github.com/YoungLionOrganization/ddm-spec/blob/main/SOURCE.md) when linking an implementation to its format requirements.

| Milestone | Prerequisite | Deliverable and acceptance evidence |
|---|---|---|
| 1. Bounded primitives | A borrowed byte buffer | Read/write 1–8 byte little-endian metadata in fixed memory. Test widths 3, 5 and 8, truncated input, oversized length, integer overflow and insufficient output. Check cursor and output after each failure. Initial implementation and boundary tests are available on main. |
| 2. Bootstrap and registry | Versioned header grammar and allocation tables | Read the fixed prefix before interpreting variable-width fields. Resolve field, type, schema and reference namespaces per scope. Test unknown required features, conflicting registry definitions and a section-local ID reused in another section. |
| 3. Logical values | Stable payload rules for each supported type | Exercise arbitrary-precision signed and unsigned integers on both sides of 8-byte limits, exact decimal normalization and UTF-8 byte lengths. Keep distinct expectations for an absent field, null, an empty string and empty bytes. |
| 4. StandardDDM | Root and collection framing | Decode field, list and mixed roots. Cover static, union and dynamic fields, homogeneous and heterogeneous lists, maps, sets, tuples, nested records, custom types and references. Test a valid unknown optional field and a child length extending past its parent. |
| 5. SchemaDDM | Logical schema, layout version and width policy | Cover fixed records, inline variable lengths, a fixed prefix with variable tail, indexed offsets, nullable records, sparse optional fields, dynamic fields and versioned records. Reconstruct each field from its schema and compare logical results across layouts. |
| 6. PackedDDM | Collection descriptors, overflow and block rules | Cover fixed and variable sequences, block-adaptive widths and fixed record arrays. Include a three-byte width, an outlier crossing a block boundary and a final partial block. Validate random lookup against a sequential scan. |
| 7. Storage and transforms | Section publication and reference rules | Verify relocation, overflow, immutable snapshots, deltas, lazy and mapped reads, and chunked blobs. Force a metadata width upgrade independently from payload growth. A previously published snapshot must still resolve its objects. |
| 8. Tooling and release | Stable file diagnostics and conformance cases | Analyze physical costs, validate structure and convert known layouts. Verify behavior with opaque optional extensions. Publish platform results and known limitations with the corresponding spec and fixture revisions. |

## Current implementation and release gaps

| Area | In main | Still required |
|---|---|---|
| Bootstrap and registries | Legacy 1.0 and draft 1.1, bounded metadata, opaque optional envelopes, document-local fields and persistent namespaced custom types | Registry inheritance, retired identities and stable object identities |
| Logical values | Built-in scalar and compound values, canonical encoding, namespaced custom scalar identity, bounded integer and exact decimal arithmetic | Floating-point operations and cross-registry compound identity |
| StandardDDM | Read and write field, list and mixed roots, including adaptive and shared-schema sequences and a required list registry. Atomically declare and rename fields and replace nested RECORD members. Explicit width conversion preserves nested framing. | Automatic width growth, list mutation and streamed field output |
| SchemaDDM | Read and write modes 5–9 and 12, enforce logical rules, inspect and persist physical layouts and migrate compatible compound framing by field ID | Persisted policy metadata, mixed physical layouts in one document and transactional growth |
| PackedDDM | General list and fixed-record writers, RLE, dictionary and a UINT packing optimizer | General signed bit packing, width tables, delta and frame-of-reference composition, and independent writer coverage |
| ContainerDDM | Editable bounded directories, opaque payload preservation, parent-scoped child writing and AES-GCM sections | Stable object identities, cross-container reference semantics and relocation |
| Storage and transforms | Mapped views and private writable snapshots, lazy caches, streamed BlobDDM with optional chunk authentication, deduplicated blocks with streamed snapshots and Merkle manifests, streamed byte deltas and guarded root-field operations | Snapshot catalog, nested and persisted semantic deltas, partial blob mutation and signatures |
| Tools and verification | JSON analysis, bounded sequence repacking, UINT optimization, source packaging, executable independent fixtures, and a staged-file write fault test | General conversion and optimization, broader storage fault injection, and reviewed complete profile results |

See the [implementation status](docs/IMPLEMENTATION-STATUS.md) for current verified behavior and specific release blockers.

Current format decisions are in the [bootstrap draft](https://github.com/YoungLionOrganization/ddm-spec/blob/main/BOOTSTRAP-DRAFT.md). Each supported layout needs a reviewed positive and negative vector. The release gate records complete results by profile. A passing CI build alone only establishes the behavior exercised by that suite.

## A repeatable release check

1. Construct one logical record with a UINT, a nullable string and a collection. Create compatible StandardDDM, SchemaDDM and PackedDDM representations wherever the chosen layout admits that shape.
2. Record the logical result, expected encoding metadata and exact consumed byte ranges. Include independent fixtures for layouts the shared record cannot represent.
3. Truncate each structural boundary, corrupt one width or offset and supply one unknown required feature. Record the error category and the point at which further parsing stops.
4. Compare release results with the pinned conformance suite, including any schemes that preserve unknown values opaquely. Attach the implementation revision, suite revision, compiler, flags and architecture. Record missing coverage as open work.
