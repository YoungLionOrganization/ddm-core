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
| Bootstrap and registries | Candidate header, width checks, field registry, embedded section registries | Versioned feature envelopes, custom type definitions, registry inheritance, and full schema registry |
| Logical values | NULL, BOOL, stored arbitrary-width INT and UINT, UTF-8 STRING, BYTES, section-root references | Exact decimal, FLOAT, temporal values, nested records and collections, custom values and canonical comparison |
| StandardDDM | Field, list and mixed roots. Heterogeneous, variable, fixed and nullable offset-indexed lists. | Block-adaptive and schema-record lists, nested composites, unions, and preservation of opaque optional fields |
| SchemaDDM | Fixed and inline records, nullable and optional fields | Tail and offset record layouts, defaults, dynamic fields, capacity and overflow layouts, schema evolution |
| PackedDDM | Fixed and variable sequences, adaptive blocks, and fixed record arrays | Full scalar and schema combinations, limit cases, and independent layout-level release evidence |
| ContainerDDM | Bounded mixed sections, local headers and registries, unknown optional sections, section-root references | Expanded reference targets, extension framing, transformed sections and release-level compatibility fixtures |
| Encoding and storage | Bounded reads, checked offsets and strides, indexed access, and candidate StandardDDM field writing | Remaining codecs, general file writing and growth, blob chunks, snapshots, deltas, compression, encryption and mapped views |
| Tools | `ddm-inspect` reports file framing, validates supported layouts and selects StandardDDM fields and elements | Semantic analyzer, optimizer, loss-aware converter, and complete validation and reporting |

Current format decisions are in the [bootstrap draft](https://github.com/YoungLionOrganization/ddm-spec/blob/main/BOOTSTRAP-DRAFT.md). Each supported layout needs a reviewed positive and negative vector. The release gate records complete results by profile. A passing CI build alone only establishes the behavior exercised by that suite.

## A repeatable release check

1. Construct one logical record with a UINT, a nullable string and a collection. Create compatible StandardDDM, SchemaDDM and PackedDDM representations wherever the chosen layout admits that shape.
2. Record the logical result, expected encoding metadata and exact consumed byte ranges. Include independent fixtures for layouts the shared record cannot represent.
3. Truncate each structural boundary, corrupt one width or offset and supply one unknown required feature. Record the error category and the point at which further parsing stops.
4. Compare release results with the pinned conformance suite, including any schemes that preserve unknown values opaquely. Attach the implementation revision, suite revision, compiler, flags and architecture. Record missing coverage as open work.
