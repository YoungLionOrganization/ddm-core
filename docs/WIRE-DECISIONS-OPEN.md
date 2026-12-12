# Open wire decisions and decision register

Updated 2026-12-08. This is a persistent backlog of unresolved wire contracts, not a normative allocation table. Read [architecture](../ARCHITECTURE.md), [roadmap](../ROADMAP.md), [DDM specification decisions](https://github.com/YoungLionOrganization/ddm-spec/blob/main/DECISIONS.md) and applicable versioned grammar. Do not implement speculative codes as existing 1.0/1.1 behavior. A design note or test-only prototype is not approval.

## Review protocol

Each decision has a permanent WD identifier; keep resolved entries and link the approved ddm-spec decision, version, compatible reader/writer behavior, independently authored positive and malformed vectors, affected roadmap requirements and implementation evidence. Record rejected alternatives and costs. If decisions are split, retain the old ID and add child IDs. Required-feature negotiation must fail before parsing unsupported framing. Independent physical length/offset boundaries must remain recoverable for unknown optional data. No change to old wire rules without explicit version negotiation.

| ID | Unresolved decision | Related roadmap | Required outcome |
| --- | --- | --- | --- |
| WD-001 | Metadata widths greater than 8 bytes | 2.1.4, 2.1.7 | Extended magnitude framing, checked host narrowing, allocation limits and legacy vectors; logical INT/UINT already independent of native width. |
| WD-002 | Bootstrap/header extent beyond 65535 bytes | 2.2.5 | Versioned bootstrap, header discovery and bounds; do not reinterpret current 16-byte prefix. |
| WD-003 | Extended profile ID, profile version and root options | 2.2.5, 2.2.6 | Separate identifier namespace, required/optional capabilities and version negotiation. |
| WD-004 | Section directory placement, inheritance and extension discovery | 2.2.5–2.2.8, 9.1.6 | Explicit offset origin, width scope, compatibility and skipping rules. |
| WD-005 | Registry scope and inheritance wire grammar | 4.1.5 | File/section/schema/nested scope linkage, precedence, override and cycle rejection. |
| WD-006 | Persistent registry identity, aliases and retirement | 4.1.6–4.1.7 | Stable namespaces, ID non-reuse, migration and explicit remapping. |
| WD-007 | Stable Object Identity and relocation | 4.3.3–4.3.6, 9.1.5 | Object identity and generation independent of physical location; define stale/dangling references. |
| WD-008 | Cross-container and external reference grammar | 4.3.4, 4.3.7 | Stable target identity, version/hash and explicit bounded resolver, no automatic IO. |
| WD-009 | Persisted growth policies and overflow/segment grammar | 4.2.4, 5.2.4–5.2.5, 7.1.8 | STRICT, value/block/schema growth, relocate, overflow and new segment semantics; exact policy identifiers remain proposals. |
| WD-010 | FLOAT arithmetic, canonical NaN and extended precision | 3.1.7, 3.1.9 | Width/precision/rounding, equality and order; version alternative encodings; preserve existing binary32/64. |
| WD-011 | Cross-registry canonical compound identity | 3.2.4–3.2.5 | Stable field/custom/ref identity; distinct physical, logical, numeric equality; composite keys and SET uniqueness. |
| WD-012 | Persistent semantic delta | 10.2.5–10.2.8 | Versioned typed paths, guards, operations, conflicts, atomic application and compatibility. |
| WD-013 | General encoding registry and composition | 5.1.3–5.1.8, 12.1.3–12.1.4 | Encoding descriptors, bit order, width table, signed/wide bitpack, FOR, deltas and ordered transforms; exact length and budget checks. |
| WD-014 | General integrity and digital signature framing | 12.1.6–12.1.7 | Versioned covered bytes, physical vs logical canonical signatures, trust/provider policy and independent vectors. |
| WD-015 | RowPageDDM grammar | 11.1 | Page/slot/generation/overflow, compaction and recovery contract. |
| WD-016 | ColumnarDDM grammar | 11.2 | Row group/column descriptors, null/presence/offset framing, schema inference and independent full-file example. |
| WD-017 | KeyValueDDM grammar | 11.3 | Key identity, comparator, index, collision and tombstone semantics. |
| WD-018 | IndexDDM grammar | 11.4 | Node/bucket and target identity, source generation, exact validation. |
| WD-019 | SortedRunDDM grammar | 11.5 | Run/block/restart/index, ordering and tombstones. |
| WD-020 | JournalDDM grammar | 11.6 | Record/sequence/checksum, committed prefix, explicit recovery mode. |
| WD-021 | EventDDM grammar | 11.7 | Event identity, ordering, timestamp and replay semantics. |
| WD-022 | GraphDDM grammar | 11.8 | Stable vertices/edges, adjacency, cycles and properties. |
| WD-023 | SparseDDM grammar | 11.9 | Shape, coordinate/index order, duplicate and implicit-default semantics. |
| WD-024 | TimeSeriesDDM grammar | 11.10 | Time base, sample schema, delta/restart and late-arrival policy. |
| WD-025 | TensorDDM grammar | 11.11 | Shape/order/stride, tiles, sparse/null semantics and safe bounds. |
| WD-026 | Temporal/extended scalar and dynamic descriptor contexts | 3.1.8, 3.1.10 | Units/epoch, supported payload types, legal DYNAMIC locations; independent empty descriptor checks. |
| WD-027 | Persistent schema policies and mixed physical layouts | 4.2.4–4.2.8, 7.1.9 | Logical vs layout identities, constraints, mixed layouts, migration/remapping. |
| WD-028 | Snapshot catalog/retention/GC and delta catalogs | 10.1.4–10.1.7, 10.2.7 | Durable roots, reader pins, reachability and chain identity. |
| WD-029 | Authenticated reuse, key rotation and Blob chunk mutation | 10.5.4–10.5.6, 12.1.5 | Define authenticated scope, fresh nonces and safe reuse after placement changes. |
| WD-030 | Function/closure and inert metadata grammar | 15.1 | Function and dependency identity, signature, captured values and no implicit execution. |
| WD-031 | Built-in COLOR logical type candidate 0x0A | 3.3.1 | Check allocation with ddm-spec; distinct ColorFormat IDs; required feature/version, legacy unknown-type behavior. |
| WD-032 | COLOR type-aware interpretation of existing LEN slot | 3.3.2 | Owner clarified: preserve existing slot position and full LENGTH_WIDTH; no added format field or physical layout. COLOR interprets it as Format ID; width derived from descriptor. Structural lengths unchanged. Review existing feature/version negotiation, dynamic wrappers, fixed/offset contexts, skipping and unknown-format safety before activation. |
| WD-033 | COLOR format, color-space and alpha semantics | 3.3.3, 3.3.6 | Versioned component order, packed bits, sample kind, transfer function, primaries, reference white, profile, alpha, rounding/gamut policy; independent vectors. |
| WD-034 | COLOR packed RAM representation independent of wire profile | 3.3.4–3.3.8 | All formats mixed, bit-exact lossless storage, blocked packed arena with O(1)-in-N indexed access, shared descriptors, tag/checkpoint alternatives, ordinary generic value API, mutation and measured cost; no mandatory object/offset per element or memory layout persisted to wire. |

| WD-035 | Expanded COLOR descriptor semantics and registry evolution | 3.3.9 | Review candidate formats, fixed width, stable allocation, accepted raw bit patterns, profile/context representation and unsupported combinations. No new physical field. |
| WD-036 | COLOR RAM planner policy and lookup/lifecycle evidence | 3.3.10–3.3.11 | Review private block modes, global/local tag costs, memory ceilings, generic API, copy-on-write and reproducible benchmarks. Do not persist RAM metadata. |

| WD-037 | UUID logical type allocation, RFC octet order and wire activation | 3.4.1–3.4.2 | Candidate 0x0B; actual LEN=16, existing framing, exact RFC bytes, variant/version inspection, unknown layout and key/canonical contract; independent fixtures. |
| WD-038 | UUID generation and optional providers | 3.4.3 | Explicit secure entropy/clock, v4/v7 policy, legacy/name-based compatibility, privacy and failure semantics; storage independent. |
| WD-039 | UUID packed RAM and exact compression modes | 3.4.4–3.4.5 | Fixed stride, optional exact dictionary/prefix/constant bits, no extra version tags or wire metadata; verify memory and public API latency. |

| WD-040 | GRADIENT allocation and existing-framing payload grammar | 3.5.1 | Candidate 0x0C, actual LEN, existing typed tuple/list body, resolved COLOR slot semantics, context/profile compatibility and version gate. |
| WD-041 | GRADIENT geometry, stops, spread, interpolation and hints | 3.5.2 | Review candidate mode IDs and exact numeric positions, duplicate edges, coordinate domains, hints, profile context and extension scope. |
| WD-042 | GRADIENT evaluation, generic API and identity | 3.5.3 | Explicit sampling, output precision and loss policy, alpha/hue/color-space, spatial degeneracies and typed canonical/key contract. No implicit evaluation. |
| WD-043 | GRADIENT packed RAM, shared ramps and conformance | 3.5.4–3.5.5 | Flat exact stops, general numeric/COLOR arenas, compact range indexes, shared immutable ramps, cache/lifecycle and reproducible performance; no RAM metadata on wire. |

Status: every row above is OPEN. Earlier reviewed subfeatures may exist; the broader contract remains unresolved. For COLOR see [COLOR-DESIGN.md](COLOR-DESIGN.md). The owner requested this new logical type and fixed-format storage direction; numeric allocation and final framing are still proposed pending review.

## Decision record template

- ID / date / owner:
- Status: OPEN / PROPOSED / APPROVED / SUPERSEDED / REJECTED
- Affected format versions, profiles and contexts:
- Invariant and requirements:
- Alternatives and total byte/CPU/memory cost:
- Chosen binary grammar (field order, width, bounds, offset origin, unknown required/optional behavior):
- Old reader/new file; new reader/old file:
- Independent positive and malformed vectors:
- ddm-spec decision link; core implementation/test commits; conformance pin and report:

## WD-010 review · 2026-12-13 · Core 3.1.7.4

Codex reviewed [the alternative layouts](https://github.com/YoungLionOrganization/ddm-spec/blob/d3b93b02dbfb048b8454811476530ab84b46edba9c64d73b8a8cc9fb15e04948/docs/OPEN-WIRE-DECISIONS.md#core-3174--alternatives-reviewed-for-the-11-draft)
against DDM 1.1 and the [candidate FLOAT cases](https://github.com/YoungLionOrganization/ddm-conformance/blob/4bd7c0063e95af3d986bd6e623384eabff66d4b07087e67a64efa765b0f1561e/fixtures/canonical-values.md).
The two 16-bit encodings cannot be selected by extent alone. Wider and
variable-precision formats need new bounds and canonical semantics. Defer
all four. Keep the existing binary32 and binary64 meanings, reject widths
2 and 16, and require version negotiation and independent review before
activating an alternative. Core arithmetic is a local API policy. This
engineering assessment does not close WD-010 or ratify a format change.
