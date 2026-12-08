# DDM Core — Granular Delivery Roadmap

Audit baseline: `898d6798977bf362f62c9c469b6c9bdf610948692f9a547443950b147a231bd5` (2026-12-08). Specification: [ddm-spec](https://github.com/YoungLionOrganization/ddm-spec). Architecture contract: [ARCHITECTURE.md](ARCHITECTURE.md). Detailed historical/current evidence: [IMPLEMENTATION-STATUS.md](docs/IMPLEMENTATION-STATUS.md).

## Rules for agents and maintainers

Track unresolved wire decisions in [WIRE-DECISIONS-OPEN.md](docs/WIRE-DECISIONS-OPEN.md); the COLOR design candidate is in [COLOR-DESIGN.md](docs/COLOR-DESIGN.md). Design approval and implementation evidence are separate.

- Stable hierarchical requirement IDs match ARCHITECTURE.md. Add new IDs without renumbering existing ones. A checkbox is a narrow independently checkable deliverable, not a profile completion claim.
- `[x]` means the narrow capability is documented as implemented/exercised in the baseline repository audit (or directly visible configuration). It does **not** mean a new test run was performed for this documentation change. `[ ]` means incomplete, missing, unverified or awaiting a spec decision; do not infer that all underlying code is absent.
- Parent checkboxes are derived: checked only if every child is checked. When a task is partially complete, split it into stable new child IDs and record evidence; never mark an entire parent complete because one case passed.
- Before ticking an implementation item, record source path, exact test/fixture and verified revision; for independent conformance record actual report and pin. No fake results or release shortcuts. Update evidence in the status document or the relevant leaf. If new evidence contradicts a tick, reopen it.
- Work in dependency order: P0 = 2, 3, 4, 5, 12; existing nine profiles = 6–10; tooling and evidence = 13–14; new eleven profiles = 11 after existing profile foundations; integration = 15. Independent non-conflicting tasks may proceed; future profiles do not replace first-release tasks.
- The current nine-profile release remains blocked: `release/release.json` has no reviewed conformance report. A source candidate, green CI or corpus scenario count is not full conformance.
- Keep the old milestone intent: bounded primitives -> bootstrap/registry -> logical values -> Standard/Schema/Packed -> storage/transforms -> tooling/release. Current exact requirements below supersede the coarse milestone table, without changing the spec.


## 1. Governance and delivery gates

- [ ] 1.1 Governance and scope
  - [x] 1.1.1 Maintain C++20 reference library and portable binary model — baseline evidence: AGENTS.md; DESIGN.md; ddm-spec/DECISIONS.md
  - [x] 1.1.2 Keep format and library versions distinct — baseline evidence: AGENTS.md; DESIGN.md; ddm-spec/DECISIONS.md
  - [ ] 1.1.3 Define approved capability matrix by version, profile, layout and read/write direction
  - [ ] 1.1.4 Keep database/runtime integration contracts separate
  - [ ] 1.1.5 Record wire decisions in ddm-spec before allocating identifiers
  - [ ] 1.1.6 Enforce incremental engineering workflow
  - [ ] 1.1.7 Maintain architecture and roadmap traceability

- [ ] 1.2 Release order and dependency gates
  - [x] 1.2.1 Keep existing nine profiles as first completion scope — baseline evidence: release/release.json; docs/RELEASING.md; .github/workflows/ci.yml
  - [ ] 1.2.2 Resolve P0 safety and registry/schema foundation before dependent work
  - [ ] 1.2.3 Close existing nine profile gaps before claiming the next advanced profiles
  - [ ] 1.2.4 Require reviewed nine-profile passing evidence for public v0.1.0
  - [ ] 1.2.5 Gate DB and runtime expansion behind proven core semantics


## 2. Binary core and operation context

- [ ] 2.1 Binary primitives, bounds and metadata widths
  - [x] 2.1.1 Read and write 1–8-byte little-endian metadata — baseline evidence: include/ddm/binary.hpp; src/binary.cpp; tests/binary.cpp
  - [x] 2.1.2 Check cursor, byte extent and native-width overflow — baseline evidence: include/ddm/binary.hpp; src/binary.cpp; tests/binary.cpp
  - [x] 2.1.3 Represent arbitrary-width logical magnitude and checked native narrowing — baseline evidence: include/ddm/binary.hpp; src/binary.cpp; tests/binary.cpp
  - [ ] 2.1.4 Add negotiated metadata widths beyond eight bytes
  - [ ] 2.1.5 Unify checked read/write, seek and subspan arithmetic
    - [ ] 2.1.5.1 Checked add/subtract/multiply and ceiling division for host offsets
    - [ ] 2.1.5.2 Checked magnitude-to-native narrowing
    - [ ] 2.1.5.3 Unify memory and stream cursor contracts
  - [ ] 2.1.6 Implement bounded sub-cursors with absolute diagnostic origin
  - [ ] 2.1.7 Centralize width planning and capacity prediction
    - [ ] 2.1.7.1 Calculate independent metadata maxima
    - [ ] 2.1.7.2 Plan recursive framing and size to a fixed point
    - [ ] 2.1.7.3 Expose reject versus re-encode outcome
  - [ ] 2.1.8 Test metadata widening at each 255/256, 65535/65536 and larger boundary

- [ ] 2.2 Universal bootstrap and feature negotiation
  - [x] 2.2.1 Recognize 16-byte 1.0/1.1 bootstrap and magic 44 44 4D 00 — baseline evidence: ddm-spec/BOOTSTRAP-DRAFT.md; FORMAT-1.1.md; src/document.cpp; tests/document.cpp
  - [x] 2.2.2 Decode independent width bytes and bounded header registry — baseline evidence: ddm-spec/BOOTSTRAP-DRAFT.md; FORMAT-1.1.md; src/document.cpp; tests/document.cpp
  - [x] 2.2.3 Preserve 1.1 optional envelopes in field-root rebuilds — baseline evidence: ddm-spec/BOOTSTRAP-DRAFT.md; FORMAT-1.1.md; src/document.cpp; tests/document.cpp
  - [ ] 2.2.4 Support safe feature-envelope preservation in every eligible writer and conversion
  - [ ] 2.2.5 Design negotiated extended header size, profile/version identifiers and directory discovery
  - [ ] 2.2.6 Define required versus optional capabilities at every scope
  - [ ] 2.2.7 Implement shared header builder and parser across profile dispatch
  - [ ] 2.2.8 Add independent version-skew, unknown-bit and header-limit vectors

- [ ] 2.3 Operation context, resource management and errors
  - [x] 2.3.1 Charge reader metadata, indexes and buffers to cumulative allocation budget — baseline evidence: include/ddm/document.hpp; src/document.cpp; src/stream_io.hpp
  - [x] 2.3.2 Expose bounded reader limits and typed diagnostics — baseline evidence: include/ddm/document.hpp; src/document.cpp; src/stream_io.hpp
  - [ ] 2.3.3 Define one explicit operation context propagated through every child, provider and transform
    - [ ] 2.3.3.1 Account aggregate input, logical output and decoded node count
    - [ ] 2.3.3.2 Account allocated, materialized and retained bytes
      - [ ] 2.3.3.2.1 Charge metadata/container allocations
      - [ ] 2.3.3.2.2 Charge transform and canonical intermediates
      - [ ] 2.3.3.2.3 Charge retained cache/view ownership
    - [ ] 2.3.3.3 Account arithmetic, canonicalization and reference work
    - [ ] 2.3.3.4 Account decompression and temporary disk storage
    - [ ] 2.3.3.5 Integrate shared budget with writer, migration, optimizer and conversion
  - [ ] 2.3.4 Add cancellation and deadline checkpoints without corrupting state
  - [ ] 2.3.5 Translate allocation/IO/provider failure at public boundaries
  - [ ] 2.3.6 Guarantee deterministic diagnostic paths
  - [ ] 2.3.7 Test budget exhaustion across nested valid values and all transform stages


## 3. Logical type system

- [ ] 3.1 Logical types and exact numeric semantics
  - [x] 3.1.1 Keep exactly one INT and one UINT logical Type ID — baseline evidence: include/ddm/integer.hpp; decimal.hpp; numeric.hpp; tests/integer.cpp; tests/decimal.cpp; tests/numeric.cpp
  - [x] 3.1.2 Decode arbitrary-width INT two's complement and UINT magnitude — baseline evidence: include/ddm/integer.hpp; decimal.hpp; numeric.hpp; tests/integer.cpp; tests/decimal.cpp; tests/numeric.cpp
  - [x] 3.1.3 Provide bounded arbitrary-precision integer arithmetic — baseline evidence: include/ddm/integer.hpp; decimal.hpp; numeric.hpp; tests/integer.cpp; tests/decimal.cpp; tests/numeric.cpp
  - [x] 3.1.4 Provide exact decimal arithmetic and typed numeric comparison — baseline evidence: include/ddm/integer.hpp; decimal.hpp; numeric.hpp; tests/integer.cpp; tests/decimal.cpp; tests/numeric.cpp
  - [x] 3.1.5 Validate UTF-8 byte lengths and embedded zero — baseline evidence: include/ddm/integer.hpp; decimal.hpp; numeric.hpp; tests/integer.cpp; tests/decimal.cpp; tests/numeric.cpp
  - [x] 3.1.6 Preserve NULL, MISSING, empty values, zero and false — baseline evidence: include/ddm/integer.hpp; decimal.hpp; numeric.hpp; tests/integer.cpp; tests/decimal.cpp; tests/numeric.cpp
  - [ ] 3.1.7 Complete FLOAT precision and arithmetic policies
    - [ ] 3.1.7.1 Expose FLOAT binary32/binary64 value API
    - [ ] 3.1.7.2 Implement arithmetic and checked precision conversion
    - [ ] 3.1.7.3 Define FLOAT equality, ordering and hashing
    - [ ] 3.1.7.4 Review alternate/arbitrary precision encodings
  - [ ] 3.1.8 Complete temporal and extended scalar contracts
  - [ ] 3.1.9 Define checked casts and operation-specific coercion
  - [ ] 3.1.10 Complete type support matrix by context and wire version

- [ ] 3.2 Composite types, canonicalization and semantic identity
  - [x] 3.2.1 Read and validate nested RECORD/LIST/TUPLE/MAP/SET and typed payloads — baseline evidence: src/document.cpp; src/reencode.hpp; include/ddm/numeric.hpp; tests/document.cpp
  - [x] 3.2.2 Canonicalize built-in scalar and compound values with context — baseline evidence: src/document.cpp; src/reencode.hpp; include/ddm/numeric.hpp; tests/document.cpp
  - [x] 3.2.3 Use namespaced scalar custom canonical identity — baseline evidence: src/document.cpp; src/reencode.hpp; include/ddm/numeric.hpp; tests/document.cpp
  - [ ] 3.2.4 Specify stable canonical compound identity across registry contexts
    - [ ] 3.2.4.1 Distinguish physical, canonical, typed logical and numeric equality
    - [ ] 3.2.4.2 Resolve cross-document field identity via schema/registry context
    - [ ] 3.2.4.3 Define reference identity and canonical form
  - [ ] 3.2.5 Define duplicate policy and equality for all key-capable types
    - [ ] 3.2.5.1 Review TUPLE and RECORD as composite MAP keys
    - [ ] 3.2.5.2 Review LIST, MAP and custom composite keys
    - [ ] 3.2.5.3 Support composite SET uniqueness
  - [ ] 3.2.6 Support lazy borrowed composite traversal and streaming canonical hashes
  - [ ] 3.2.7 Implement recursive lossless width re-encoding for every supported context
  - [ ] 3.2.8 Add independent canonical fixtures for scalar, composite, custom and reference cases


- [ ] 3.3 COLOR (candidate 0x0A) — format-aware fixed-size values (design pending)
  - [ ] 3.3.1 Allocate one logical COLOR type and separate format namespace
    - [ ] 3.3.1.1 Review Type ID allocation in ddm-spec
    - [ ] 3.3.1.2 Define ColorFormatId registry and descriptor lifecycle
    - [ ] 3.3.1.3 Add COLOR capability dispatch for approved version
  - [ ] 3.3.2 Define COLOR semantics within the existing wire layout and fixed-extent rules
    - [ ] 3.3.2.1 Reuse existing per-value LEN slot as COLOR Format ID without new field
    - [ ] 3.3.2.2 Preserve LENGTH_WIDTH and define unknown-format negotiation policy
    - [ ] 3.3.2.3 Define fixed channel order, byte order and padding rules
    - [ ] 3.3.2.4 Implement reader and writer with exact byte-boundary checks
    - [ ] 3.3.2.5 Resolve nested, dynamic, schema and existing fixed-layout contexts without adding per-value fields
    - [ ] 3.3.2.6 Centralize type-aware extent resolution for parsing and skipping
    - [ ] 3.3.2.7 Test unchanged slot width and unsupported-reader rejection
  - [ ] 3.3.3 Define COLOR format and color-space semantics
    - [ ] 3.3.3.1 Specify integer gray, RGB332/565/555, RGB/BGR and alpha-packed formats
    - [ ] 3.3.3.2 Specify CMYK, HSV/HSL and high-precision formats
    - [ ] 3.3.3.3 Define shared color-space/profile identity and alpha mode
    - [ ] 3.3.3.4 Define raw bytes, channel and packed unsigned accessor semantics
    - [ ] 3.3.3.5 Review custom formats, palette references and HDR extensions
  - [ ] 3.3.4 Implement packed homogeneous COLOR arrays and zero-copy access
    - [ ] 3.3.4.1 Implement immutable ColorFormatDescriptor and borrowed ColorView
    - [ ] 3.3.4.2 Implement owning fixed-format ColorArray and retained ColorArrayView
    - [ ] 3.3.4.3 Implement zero-copy/mapped and lazy fixed-format access
    - [ ] 3.3.4.4 Implement SoA channel buffers and bulk iteration
    - [ ] 3.3.4.5 Implement staged mutation, slicing and bounded growth
  - [ ] 3.3.5 Implement adaptive mixed-format storage and exact palettes
    - [ ] 3.3.5.1 Implement local format/context dictionary and bit-packed tag plane
    - [ ] 3.3.5.2 Implement RAM-only blocked packed arena with bounded O(1)-in-N lookup
    - [ ] 3.3.5.3 Evaluate optional dense pools and rank-based indexing against packed arena
    - [ ] 3.3.5.4 Implement homogeneous format runs and adaptive blocks
    - [ ] 3.3.5.5 Implement exact palette/dictionary and constant/RLE encodings
    - [ ] 3.3.5.6 Integrate memory/storage cost planner and bounded fallback
    - [ ] 3.3.5.7 Implement same-width mixed-format direct indexing
    - [ ] 3.3.5.8 Implement general mixed-width block and microblock checkpoint lookup
    - [ ] 3.3.5.9 Implement arbitrary format cardinality and local dictionary selection
    - [ ] 3.3.5.10 Evaluate weighted width rank, compact local offsets and vectorized prefix sums
    - [ ] 3.3.5.11 Implement bounded block-level mutation and compact arena lifecycle
    - [ ] 3.3.5.12 Verify all memory transforms preserve exact original bytes and descriptor identity
  - [ ] 3.3.6 Provide explicit loss-aware conversion and typed equality
    - [ ] 3.3.6.1 Implement safe integer channel extraction, packing and exact expansion
    - [ ] 3.3.6.2 Implement explicit rounding and gamut/alpha policy
    - [ ] 3.3.6.3 Implement color-space transforms and optional ICC provider interface
    - [ ] 3.3.6.4 Define and implement typed canonical equality/hash and comparison
    - [ ] 3.3.6.5 Expose typed constructors, conversion reports and optional application adapters
  - [ ] 3.3.7 Validate COLOR independently and measure memory/performance
    - [ ] 3.3.7.1 Create independent exact wire fixtures for all approved formats
    - [ ] 3.3.7.2 Verify existing and new reader/writer compatibility
    - [ ] 3.3.7.3 Test malformed packed, mixed, palette and nullable collections
    - [ ] 3.3.7.4 Test lifecycle, concurrent reads and mutation failures
    - [ ] 3.3.7.5 Benchmark 1M/10M/100M colors under representative distributions
    - [ ] 3.3.7.6 Record reviewed conformance and update supported capability matrix
    - [ ] 3.3.7.7 Benchmark millions per format and arbitrary mixed format cardinality
    - [ ] 3.3.7.8 Test ordinary API and wire serialization independent of memory mode


  - [ ] 3.3.8 Transparent generic value access and RAM-only optimization
    - [ ] 3.3.8.1 Integrate COLOR descriptor and exact byte view with generic FieldValue/value access
    - [ ] 3.3.8.2 Integrate common field lookup and indexed collection access
    - [ ] 3.3.8.3 Keep RAM metadata private and preserve selected existing wire profile
    - [ ] 3.3.8.4 Provide ownership-safe lazy views and no allocation per stored color
    - [ ] 3.3.8.5 Integrate transparent lossless memory planner and generic operations

  - [ ] 3.3.9 Expand COLOR format registry and bit-exact semantic contracts
    - [ ] 3.3.9.1 Review gray-alpha, channel permutations and packed/high-precision formats
    - [ ] 3.3.9.2 Review print, perceptual, cylindrical, tristimulus and video formats
    - [ ] 3.3.9.3 Define one immutable descriptor table and generated dispatch metadata
    - [ ] 3.3.9.4 Verify context representation through approved existing metadata
    - [ ] 3.3.9.5 Separate structural, descriptor-semantic and application validation
    - [ ] 3.3.9.6 Implement exact identity and explicit typed channel access contract
  - [ ] 3.3.10 Implement private adaptive memory planner and optimized block access
    - [ ] 3.3.10.1 Implement homogeneous blocks and shared fixed-width descriptor fast paths
    - [ ] 3.3.10.2 Implement dominant-descriptor exceptions and bounded rank access
    - [ ] 3.3.10.3 Evaluate global/local tag dictionaries and width-class rank indexes
    - [ ] 3.3.10.4 Evaluate compact direct-offset and bounded prefix/LUT acceleration
    - [ ] 3.3.10.5 Implement memory accounting and deterministic planner policy
    - [ ] 3.3.10.6 Implement exact palette/constant/run access policy and bounded cache
    - [ ] 3.3.10.7 Measure block/microblock and storage-mode crossover points
  - [ ] 3.3.11 Integrate transparent loading, lifecycle and reproducible performance gates
    - [ ] 3.3.11.1 Implement streamed bounded block builder and zero-copy eligibility
    - [ ] 3.3.11.2 Integrate ordinary field/element API, visitor and serializer across all RAM modes
    - [ ] 3.3.11.3 Implement bounded copy-on-write mutation and compaction
    - [ ] 3.3.11.4 Test exact selector/extent dispatch across parser, skip, writer and reencoder
    - [ ] 3.3.11.5 Fuzz exact identity, mixed format indexes, budget and ownership boundaries
    - [ ] 3.3.11.6 Record reproducible memory and latency benchmarks through public API

- [ ] 3.4 UUID (candidate 0x0B) — fixed-width identity
  - [ ] 3.4.1 Approve UUID logical identity and interoperable wire contract
    - [ ] 3.4.1.1 Review candidate Type ID and feature/version activation
    - [ ] 3.4.1.2 Define exact 16-byte scalar and context dispatch
    - [ ] 3.4.1.3 Define RFC octet order and explicit GUID adapter
    - [ ] 3.4.1.4 Define variant/version, Nil/Max and unknown layout policy
  - [ ] 3.4.2 Implement generic UUID API and exact identity operations
    - [ ] 3.4.2.1 Implement UuidView and fixed owning UUID value
    - [ ] 3.4.2.2 Implement strict canonical text and explicit representation adapters
    - [ ] 3.4.2.3 Implement exact equality, lexicographic ordering and hashing
    - [ ] 3.4.2.4 Integrate UUID schema, registry identity, index and delta adapters
    - [ ] 3.4.2.5 Implement checked version-specific inspection
  - [ ] 3.4.3 Implement optional safe UUID generation
    - [ ] 3.4.3.1 Implement v4 generation with secure entropy provider
    - [ ] 3.4.3.2 Implement v7 generation with clock and monotonicity policy
    - [ ] 3.4.3.3 Review interoperable legacy and name-based generation
    - [ ] 3.4.3.4 Test injectable clock/entropy, concurrent generation and failure
  - [ ] 3.4.4 Implement lossless packed UUID memory independent of wire
    - [ ] 3.4.4.1 Implement fixed-stride UUID array and retained/mapped view
    - [ ] 3.4.4.2 Implement optional exact dictionary, constant and run modes
    - [ ] 3.4.4.3 Evaluate common-prefix and constant-bit block elision
    - [ ] 3.4.4.4 Implement bounded mutation and planner integration
  - [ ] 3.4.5 Verify UUID conformance and performance
    - [ ] 3.4.5.1 Publish independent RFC sample and malformed wire fixtures
    - [ ] 3.4.5.2 Test text/GUID, identity/hash and generic serialization integration
    - [ ] 3.4.5.3 Fuzz packed modes, views, budget and mutation
    - [ ] 3.4.5.4 Benchmark 1M/10M/100M mixed UUIDs through public API

- [ ] 3.5 GRADIENT (candidate 0x0C) — exact ordered color ramps
  - [ ] 3.5.1 Approve one GRADIENT logical type and unchanged wire framing
    - [ ] 3.5.1.1 Review candidate Type ID and feature/version negotiation
    - [ ] 3.5.1.2 Review exact versioned eight-item GRADIENT tuple-body grammar
    - [ ] 3.5.1.3 Define nested COLOR and numeric extent resolution
    - [ ] 3.5.1.4 Review existing dynamic, fixed/variable schema, packed and offset contexts
    - [ ] 3.5.1.5 Integrate writer, reader, skip, validation and recursive width migration
  - [ ] 3.5.2 Define gradient geometry, modes and exact ordered stops
    - [ ] 3.5.2.1 Define RAMP, LINEAR, RADIAL and CONIC candidate geometry
    - [ ] 3.5.2.2 Define PAD, REPEAT and REFLECT domain semantics
    - [ ] 3.5.2.3 Define exact position and hard-edge semantics
    - [ ] 3.5.2.4 Define explicit interpolation and midpoint hints
    - [ ] 3.5.2.5 Review further geometry/curve revisions without inventing logical types
  - [ ] 3.5.3 Provide explicit gradient evaluation and generic value API
    - [ ] 3.5.3.1 Implement GradientView and generic stop/ramp/geometry access
    - [ ] 3.5.3.2 Implement ordered interval lookup and analytical ramp sampling
    - [ ] 3.5.3.3 Implement color-space, hue and alpha interpolation via COLOR engine
    - [ ] 3.5.3.4 Implement spatial sampling with explicit transform/context
    - [ ] 3.5.3.5 Define typed equality/hash and canonical identity boundary
    - [ ] 3.5.3.6 Provide optional Qt/CSS/GPU adapters and diagnostics
  - [ ] 3.5.4 Implement compact gradient and shared ramp memory engine
    - [ ] 3.5.4.1 Implement fixed-stop-count direct indexing and variable stop range directory
    - [ ] 3.5.4.2 Integrate shared COLOR arena across mixed gradient stops
    - [ ] 3.5.4.3 Integrate exact typed packed position and geometry arenas
    - [ ] 3.5.4.4 Implement exact ramp, full-gradient and position-pattern interning
    - [ ] 3.5.4.5 Implement compact mode/descriptor dictionaries and adaptive planner
    - [ ] 3.5.4.6 Implement bounded lazy/mapped access and derived sample cache
    - [ ] 3.5.4.7 Implement block-level mutation and snapshot-safe copy-on-write
  - [ ] 3.5.5 Verify independent gradient wire and evaluation conformance
    - [ ] 3.5.5.1 Publish independent positive and malformed wire vectors
    - [ ] 3.5.5.2 Test evaluation endpoints, hard stops, spread, hints and geometry
    - [ ] 3.5.5.3 Fuzz exact packed arenas, ranges, palettes, hints and lifetime
    - [ ] 3.5.5.4 Test generic API, reencoder, canonicalization and save/reopen
    - [ ] 3.5.5.5 Benchmark 1M/10M gradients and millions of mixed stops

## 4. Registries, schemas and object identity

- [ ] 4.1 Field and type registries
  - [x] 4.1.1 Persist document-local field ID, name and type declarations — baseline evidence: include/ddm/document.hpp; writer.hpp; src/document.cpp; src/writer.cpp; src/list_registry.hpp
  - [x] 4.1.2 Enumerate, atomically declare and rename fields — baseline evidence: include/ddm/document.hpp; writer.hpp; src/document.cpp; src/writer.cpp; src/list_registry.hpp
  - [x] 4.1.3 Carry required registry for list-root nested records — baseline evidence: include/ddm/document.hpp; writer.hpp; src/document.cpp; src/writer.cpp; src/list_registry.hpp
  - [x] 4.1.4 Persist namespaced scalar and compound custom type definitions — baseline evidence: include/ddm/document.hpp; writer.hpp; src/document.cpp; src/writer.cpp; src/list_registry.hpp
  - [ ] 4.1.5 Implement hierarchical file/section/schema/nested registry lookup
    - [ ] 4.1.5.1 Persist document and section scope linkage
    - [ ] 4.1.5.2 Persist schema and nested-record scope linkage
    - [ ] 4.1.5.3 Implement explicit overrides and inheritance cycle rejection
      - [ ] 4.1.5.3.1 Validate override precedence
      - [ ] 4.1.5.3.2 Detect inheritance cycles
    - [ ] 4.1.5.4 Expose context-sensitive registry lookup API
  - [ ] 4.1.6 Persist registry identity and revision plus aliases and retired IDs
    - [ ] 4.1.6.1 Persist stable field and type identities across local ID assignments
    - [ ] 4.1.6.2 Persist retired identities and reject reuse
    - [ ] 4.1.6.3 Define alias and rename migration
  - [ ] 4.1.7 Expose validated registry enumeration and editing for all registry kinds
    - [ ] 4.1.7.1 Add controlled scope creation, retirement and removal APIs
    - [ ] 4.1.7.2 Add type/schema declaration and registry merge APIs
    - [ ] 4.1.7.3 Preserve opaque optional metadata and validate required declarations
  - [ ] 4.1.8 Add registry-level negative and versioned compatibility fixtures

- [ ] 4.2 Schema catalog and constraints
  - [x] 4.2.1 Separate logical schema revision and physical layout identity — baseline evidence: include/ddm/schema.hpp; src/schema.cpp; src/schema_catalog.cpp; tests/document.cpp
  - [x] 4.2.2 Enforce required, nullable, type, length, item-count and exact numeric constraints in selected records — baseline evidence: include/ddm/schema.hpp; src/schema.cpp; src/schema_catalog.cpp; tests/document.cpp
  - [x] 4.2.3 Migrate compatible records and compound framing by field ID — baseline evidence: include/ddm/schema.hpp; src/schema.cpp; src/schema_catalog.cpp; tests/document.cpp
  - [ ] 4.2.4 Persist full constraint and width-policy metadata
    - [ ] 4.2.4.1 Persist logical constraints and default values
    - [ ] 4.2.4.2 Persist width and encoding policies
    - [ ] 4.2.4.3 Support deterministic bounded cross-field constraints
    - [ ] 4.2.4.4 Version and validate migration metadata
  - [ ] 4.2.5 Support stable field identity across schema and registry evolution
  - [ ] 4.2.6 Support multiple physical layouts per logical schema in one document
  - [ ] 4.2.7 Implement transactional schema migration with dry-run report
    - [ ] 4.2.7.1 Plan source/target schema and identity mapping
    - [ ] 4.2.7.2 Plan logical and physical conversions independently
    - [ ] 4.2.7.3 Report rewrite scope, cost and data-loss risk
    - [ ] 4.2.7.4 Stage, verify and publish migration
  - [ ] 4.2.8 Add independent migration and catalog vectors for incompatible and compatible revisions

- [ ] 4.3 Objects, references and portable identity
  - [x] 4.3.1 Resolve immediate-container section-root references — baseline evidence: src/document.cpp; src/profile_writer.cpp; include/ddm/document.hpp
  - [x] 4.3.2 Stage parent-scoped children and validate finished container — baseline evidence: src/document.cpp; src/profile_writer.cpp; include/ddm/document.hpp
  - [ ] 4.3.3 Define stable object identity separate from location
  - [ ] 4.3.4 Implement document, section, page/slot and nested object resolution
    - [ ] 4.3.4.1 Define and resolve SECTION_ROOT/OBJECT targets
    - [ ] 4.3.4.2 Define FIELD/RECORD/COLLECTION_ITEM target paths
    - [ ] 4.3.4.3 Define cross-container reference framing
    - [ ] 4.3.4.4 Define external resource targets and trust boundaries
  - [ ] 4.3.5 Define dangling, invalid, duplicate and cyclic references independently
  - [ ] 4.3.6 Support reference graph enumeration, remapping and relocation tables
    - [ ] 4.3.6.1 Create relocation plan with old/new extents and identity
    - [ ] 4.3.6.2 Implement collision-safe container merging
    - [ ] 4.3.6.3 Implement dependency-aware extraction
    - [ ] 4.3.6.4 Handle authenticated relocation
  - [ ] 4.3.7 Define explicit external resource resolver contract
  - [ ] 4.3.8 Test movement, reference cycles, dangling targets, generation reuse and cross-container conversion


## 5. Shared encodings and storage

- [ ] 5.1 Reusable encodings and descriptors
  - [x] 5.1.1 Support existing fixed, inline, adaptive and offset-indexed layouts — baseline evidence: src/profile_writer.cpp; src/compression.cpp; ddm-spec/FORMAT-1.1.md
  - [x] 5.1.2 Support existing RLE, dictionary and machine-width UINT bit packing — baseline evidence: src/profile_writer.cpp; src/compression.cpp; ddm-spec/FORMAT-1.1.md
  - [ ] 5.1.3 Define shared encoding registry and capability descriptors
  - [ ] 5.1.4 Implement width tables and prefix checkpoints
  - [ ] 5.1.5 Implement signed and arbitrary-precision bit packing
    - [ ] 5.1.5.1 Implement explicit unsigned arbitrary-width bitpack writer and reader
      - [ ] 5.1.5.1.1 Implement arbitrary-width extraction
      - [ ] 5.1.5.1.2 Implement arbitrary-width emission
      - [ ] 5.1.5.1.3 Test non-native widths independently
    - [ ] 5.1.5.2 Specify and implement signed packing transform
    - [ ] 5.1.5.3 Implement optional presence/validity for packed values
    - [ ] 5.1.5.4 Test zero-width, padding, final partial byte and overflow
  - [ ] 5.1.6 Implement frame-of-reference and delta encodings
    - [ ] 5.1.6.1 Implement FOR base and residual encoding
    - [ ] 5.1.6.2 Implement signed first-order delta with restart points
    - [ ] 5.1.6.3 Implement delta-of-delta encoding
    - [ ] 5.1.6.4 Implement random lookup checkpoints and bound reconstruction work
  - [ ] 5.1.7 Support dictionary, RLE, bitpack, delta and compression composition
    - [ ] 5.1.7.1 Define reusable encoding descriptor and supported-operation matrix
    - [ ] 5.1.7.2 Specify and implement ZigZag and VARINT where applicable
    - [ ] 5.1.7.3 Specify and implement prefix and front coding where applicable
    - [ ] 5.1.7.4 Specify SMALL_INLINE, sparse and tiled encoding descriptors
    - [ ] 5.1.7.5 Implement ordered composition
  - [ ] 5.1.8 Implement fixed capacity, overflow references, chunked and small-value optimization as reusable policies
  - [ ] 5.1.9 Benchmark all encodings on representative distributions

- [ ] 5.2 Storage abstraction and mutation planning
  - [x] 5.2.1 Share checked stream transfers in parser, Blob and staged delta paths — baseline evidence: include/ddm/storage.hpp; src/storage.cpp; src/stream_io.hpp; src/reencode.hpp
  - [ ] 5.2.2 Unify memory, file, mmap, stream and bounded section Source/Sink interfaces
    - [ ] 5.2.2.1 Implement common memory and bounded section source contracts
    - [ ] 5.2.2.2 Implement file and mapped random-access sources
    - [ ] 5.2.2.3 Implement seekable and nonseekable stream source and sink
    - [ ] 5.2.2.4 Integrate reader/writer, lazy, blob, delta and transforms incrementally
  - [ ] 5.2.3 Implement plan-stage-validate-publish mutation transaction
  - [ ] 5.2.4 Implement explicit growth policies REJECT/WIDEN/RELOCATE/OVERFLOW
    - [ ] 5.2.4.1 Define STRICT/REJECT and VALUE_GROW policy
    - [ ] 5.2.4.2 Define BLOCK_GROW and SCHEMA_GROW policy
    - [ ] 5.2.4.3 Define OVERFLOW_REF and RELOCATE policy
    - [ ] 5.2.4.4 Define NEW_SEGMENT and transactional publication policy
  - [ ] 5.2.5 Add stable allocation/relocation and free-space management interfaces
    - [ ] 5.2.5.1 Implement common overflow allocation/read/replace
    - [ ] 5.2.5.2 Implement relocation/release and reference validation
    - [ ] 5.2.5.3 Implement compaction and fragmentation reporting
  - [ ] 5.2.6 Implement bounded nonseekable reading and writing where layout permits
  - [ ] 5.2.7 Ensure atomicity under concurrent readers and writers
  - [ ] 5.2.8 Test disk full, interrupted IO, permission failure and concurrent mutation


## 6. StandardDDM

- [ ] 6.1 StandardDDM (0x01) — field roots
  - [x] 6.1.1 Read registered field root in wire 1.0/1.1 — baseline evidence: src/document.cpp; src/writer.cpp; tests/document.cpp; tests/inspect.py
  - [x] 6.1.2 Write field roots and exact 61-byte golden example — baseline evidence: src/document.cpp; src/writer.cpp; tests/document.cpp; tests/inspect.py
  - [x] 6.1.3 Read/write dynamic and opaque fields for supported 1.1 framing — baseline evidence: src/document.cpp; src/writer.cpp; tests/document.cpp; tests/inspect.py
  - [x] 6.1.4 Replace nested registered RECORD members atomically — baseline evidence: src/document.cpp; src/writer.cpp; tests/document.cpp; tests/inspect.py
  - [x] 6.1.5 Perform explicit metadata-width conversion with nested re-encoding — baseline evidence: src/document.cpp; src/writer.cpp; tests/document.cpp; tests/inspect.py
  - [ ] 6.1.6 Automate width growth when values or metadata exceed current width
    - [ ] 6.1.6.1 Plan LEN width transition from 255 to 256 bytes
    - [ ] 6.1.6.2 Plan independent ID/TYPE/REF/OFFSET growth
    - [ ] 6.1.6.3 Validate nested RECORD/LIST/MAP/SET/TUPLE/UNION/DECIMAL/REFERENCE migration
      - [ ] 6.1.6.3.1 Re-encode composite lengths and counts
      - [ ] 6.1.6.3.2 Re-encode DECIMAL metadata and REFERENCE IDs
      - [ ] 6.1.6.3.3 Reject unknown context-dependent framing
    - [ ] 6.1.6.4 Add atomic auto-width mutation and failure tests
  - [ ] 6.1.7 Add insert/delete/replace for nested lists, maps, sets, tuples and mixed paths
    - [ ] 6.1.7.1 Implement list append and insert
    - [ ] 6.1.7.2 Implement list replace, erase, move and clear
    - [ ] 6.1.7.3 Implement map insert/replace/erase and set membership mutation
    - [ ] 6.1.7.4 Implement tuple replacement and nested path resolution
  - [ ] 6.1.8 Add streaming field reader and writer with nested cursor
    - [ ] 6.1.8.1 Define begin document/registry/field and finish lifecycle
    - [ ] 6.1.8.2 Implement chunked field payload write and bounded read
    - [ ] 6.1.8.3 Support seekable backpatch, two-pass or bounded staging
  - [ ] 6.1.9 Add optional field indexes and deterministic lookup behavior

- [ ] 6.2 StandardDDM — lists, mixed roots and nested layouts
  - [x] 6.2.1 Read heterogeneous mode 0, homogeneous inline 1 and fixed 2 — baseline evidence: src/profile_writer.cpp; src/document.cpp; tests/document.cpp
  - [x] 6.2.2 Read/write adaptive mode 3 and offset/validity mode 4 — baseline evidence: src/profile_writer.cpp; src/document.cpp; tests/document.cpp
  - [x] 6.2.3 Read/write shared-schema mode 5 and mixed root — baseline evidence: src/profile_writer.cpp; src/document.cpp; tests/document.cpp
  - [ ] 6.2.4 Add independent positive and malformed writer fixtures for each mode separately
  - [ ] 6.2.5 Improve variable list ordinal lookup and streaming cursor
  - [ ] 6.2.6 Support nested composites and dynamic unions under consistent type rules
  - [ ] 6.2.7 Enable mutation and conversion across list modes while preserving semantics


## 7. SchemaDDM

- [ ] 7.1 SchemaDDM (0x02) — physical records
  - [x] 7.1.1 Read/write fixed and inline mode 5 — baseline evidence: src/profile_writer.cpp; src/schema.cpp; src/schema_catalog.cpp; tests/document.cpp
  - [x] 7.1.2 Read/write presence/validity mode 6 and defaults mode 7 — baseline evidence: src/profile_writer.cpp; src/schema.cpp; src/schema_catalog.cpp; tests/document.cpp
  - [x] 7.1.3 Read/write fixed prefix and offset tail mode 8 — baseline evidence: src/profile_writer.cpp; src/schema.cpp; src/schema_catalog.cpp; tests/document.cpp
  - [x] 7.1.4 Read/write bounded capacity/overflow mode 9 — baseline evidence: src/profile_writer.cpp; src/schema.cpp; src/schema_catalog.cpp; tests/document.cpp
  - [x] 7.1.5 Read/write hybrid presence/capacity mode 12 — baseline evidence: src/profile_writer.cpp; src/schema.cpp; src/schema_catalog.cpp; tests/document.cpp
  - [ ] 7.1.6 Complete independently verified exact writer vectors for every physical layout
  - [ ] 7.1.7 Implement record-level insert/update/delete and overflow relocation
    - [ ] 7.1.7.1 Implement record append/insert and delete
    - [ ] 7.1.7.2 Implement fixed/variable field replacement
    - [ ] 7.1.7.3 Implement overflow target relocation and compaction
  - [ ] 7.1.8 Implement automatic transactional width growth and block-local migration
  - [ ] 7.1.9 Implement mixed layout IDs/revisions and queryable layout catalog


## 8. PackedDDM

- [ ] 8.1 PackedDDM (0x03) — sequences and optimizer
  - [x] 8.1.1 Read/write fixed, variable, adaptive and fixed record arrays — baseline evidence: src/profile_writer.cpp; src/transform.cpp; tools/ddm-inspect.cpp; tests/document.cpp
  - [x] 8.1.2 Read/write RLE, dictionary and UINT bit packing for supported widths — baseline evidence: src/profile_writer.cpp; src/transform.cpp; tools/ddm-inspect.cpp; tests/document.cpp
  - [x] 8.1.3 Produce exact independent fixed-sequence writer fixture — baseline evidence: src/profile_writer.cpp; src/transform.cpp; tools/ddm-inspect.cpp; tests/document.cpp
  - [x] 8.1.4 Repack bounded sequences in one pass and expose UINT layout choice — baseline evidence: src/profile_writer.cpp; src/transform.cpp; tools/ddm-inspect.cpp; tests/document.cpp
  - [ ] 8.1.5 Implement arbitrary-precision signed and unsigned encoding and width planning
  - [ ] 8.1.6 Implement per-block width tables, frame-of-reference, delta and composable encodings
  - [ ] 8.1.7 Implement block-local mutation, append, split and merge
    - [ ] 8.1.7.1 Implement block append/insert/erase and replace
    - [ ] 8.1.7.2 Implement split/merge/widen/repack block
    - [ ] 8.1.7.3 Implement per-block encoding changes with stable logical type
  - [ ] 8.1.8 Implement workload-aware cost planner with memory/latency constraints
    - [ ] 8.1.8.1 Support explicit fixed/inline/offset/bitpack layout request
    - [ ] 8.1.8.2 Measure encoded bytes and all metadata overhead
    - [ ] 8.1.8.3 Measure random/sequential decode, encode and mutation cost
  - [ ] 8.1.9 Add vectorized paths with scalar equivalence and portable fallback


## 9. ContainerDDM

- [ ] 9.1 ContainerDDM (0x14) — directories and composition
  - [x] 9.1.1 Read/write ordered bounded directory with child-local headers — baseline evidence: src/profile_writer.cpp; src/document.cpp; src/section_transform.hpp; tests/document.cpp
  - [x] 9.1.2 Expose stored known, transformed and opaque section spans — baseline evidence: src/profile_writer.cpp; src/document.cpp; src/section_transform.hpp; tests/document.cpp
  - [x] 9.1.3 Insert, replace, remove and reorder stored sections by ID — baseline evidence: src/profile_writer.cpp; src/document.cpp; src/section_transform.hpp; tests/document.cpp
  - [x] 9.1.4 Support optional AES-256-GCM authenticated sections — baseline evidence: src/profile_writer.cpp; src/document.cpp; src/section_transform.hpp; tests/document.cpp
  - [ ] 9.1.5 Implement stable object registry, cross-container references and relocation
  - [ ] 9.1.6 Implement automatic directory width growth and section-local mutation
  - [ ] 9.1.7 Support streaming container construction, section extraction and replacement
  - [ ] 9.1.8 Test required mixed-profile Standard/Schema/Packed file across versions


## 10. Storage/access profiles

- [ ] 10.1 ImmutableDDM (0x0C) — content-addressed snapshots
  - [x] 10.1.1 Store and reuse fixed-size SHA-256-addressed blocks — baseline evidence: include/ddm/blocks.hpp; revisions.hpp; src/block_manifest.cpp; src/revisions.cpp; tests/revisions.cpp
  - [x] 10.1.2 Persist block manifest and verify Merkle root — baseline evidence: include/ddm/blocks.hpp; revisions.hpp; src/block_manifest.cpp; src/revisions.cpp; tests/revisions.cpp
  - [x] 10.1.3 Stream capture and restore one block at a time — baseline evidence: include/ddm/blocks.hpp; revisions.hpp; src/block_manifest.cpp; src/revisions.cpp; tests/revisions.cpp
  - [ ] 10.1.4 Implement durable snapshot catalog, naming, parent roots and retention
    - [ ] 10.1.4.1 Persist snapshot ID, optional name, parent, root manifest and Merkle root
    - [ ] 10.1.4.2 Implement create/open/list/find/rename snapshot operations
    - [ ] 10.1.4.3 Implement compare/verify/restore/delete/retain/release operations
    - [ ] 10.1.4.4 Validate version graph and retention metadata
  - [ ] 10.1.5 Implement copy-on-write updates and content-defined chunking policy
  - [ ] 10.1.6 Implement safe reachability-based garbage collection
    - [ ] 10.1.6.1 Mark roots, active readers and pending publication manifests
      - [ ] 10.1.6.1.1 Mark published retained roots
      - [ ] 10.1.6.1.2 Mark active readers and pending publications
    - [ ] 10.1.6.2 Plan and report dry-run garbage collection
    - [ ] 10.1.6.3 Implement crash-safe quarantine or two-phase sweep
    - [ ] 10.1.6.4 Test GC with concurrent readers/publication and symlink traversal attempts
  - [ ] 10.1.7 Support signatures, manifest verification policy and independent catalogs

- [ ] 10.2 DeltaDDM (0x0D) — physical and semantic revisions
  - [x] 10.2.1 Persist and apply bounded byte edits with digest guards — baseline evidence: include/ddm/revisions.hpp; semantic_delta.hpp; src/revisions.cpp; src/semantic_delta.cpp
  - [x] 10.2.2 Compact verified delta chains and generate distant equal-width edits — baseline evidence: include/ddm/revisions.hpp; semantic_delta.hpp; src/revisions.cpp; src/semantic_delta.cpp
  - [x] 10.2.3 Stream file delta generation/application — baseline evidence: include/ddm/revisions.hpp; semantic_delta.hpp; src/revisions.cpp; src/semantic_delta.cpp
  - [x] 10.2.4 Support guarded root-field SET, REMOVE, ADD and SUBTRACT — baseline evidence: include/ddm/revisions.hpp; semantic_delta.hpp; src/revisions.cpp; src/semantic_delta.cpp
  - [ ] 10.2.5 Define persistent semantic patch grammar and operation IDs
    - [ ] 10.2.5.1 Define semantic patch header and base/optional target identity
    - [ ] 10.2.5.2 Define operation envelope, typed path and expected condition grammar
    - [ ] 10.2.5.3 Persist and validate patch reader/writer
  - [ ] 10.2.6 Implement nested record/list/map/set paths and collection operations
    - [ ] 10.2.6.1 Implement root/nested field and collection item path
    - [ ] 10.2.6.2 Implement map key, object, section and schema-record paths
    - [ ] 10.2.6.3 Implement INSERT/REPLACE/MOVE/COPY/APPEND/MERGE/CLEAR operations
    - [ ] 10.2.6.4 Implement EXPECTED_TYPE/EXPECTED_VERSION/EXPECTED_HASH guards
    - [ ] 10.2.6.5 Implement exact nested numeric ADD/SUBTRACT with growth
  - [ ] 10.2.7 Implement persistent chain catalogs, checkpoints and bounded replay
    - [ ] 10.2.7.1 Persist chain ID, base, delta sequence and intermediate target identities
    - [ ] 10.2.7.2 Implement list/validate/append/open-version operations
    - [ ] 10.2.7.3 Implement compact and recommend snapshot operations
  - [ ] 10.2.8 Add transactional conflict detection and independent semantic vectors
    - [ ] 10.2.8.1 Implement atomic multi-operation batch and explicit ordering
    - [ ] 10.2.8.2 Implement advanced streaming multi-range diff
    - [ ] 10.2.8.3 Verify conflict and rollback against independent vectors

- [ ] 10.3 LazyDDM (0x0E) — bounded access policy
  - [x] 10.3.1 Use bounded shared cache with LRU/CLOCK and prefetch — baseline evidence: include/ddm/lazy.hpp; src/lazy.cpp; tests/lazy.cpp
  - [x] 10.3.2 Exercise concurrent reader access in existing tests — baseline evidence: include/ddm/lazy.hpp; src/lazy.cpp; tests/lazy.cpp
  - [ ] 10.3.3 Unify lazy source and section caching with per-operation budgets
    - [ ] 10.3.3.1 Add lazy section and reference resolution
    - [ ] 10.3.3.2 Add lazy nested record, record sequence, collection and blob views
    - [ ] 10.3.3.3 Cache registry/schema metadata, section descriptors and resolved values
    - [ ] 10.3.3.4 Cache decompressed chunks safely
  - [ ] 10.3.4 Implement general streaming iterators and random access checkpoints
    - [ ] 10.3.4.1 Implement field/sequence/record iterators
    - [ ] 10.3.4.2 Implement map/section/chunk iterators
    - [ ] 10.3.4.3 Implement optional checkpoints for variable-width random access
  - [ ] 10.3.5 Implement cancellation, negative cache and invalidation policy
  - [ ] 10.3.6 Measure cold/warm cache, eviction, memory and prefetch benefit

- [ ] 10.4 MappedDDM (0x0F) — retained views and writable snapshots
  - [x] 10.4.1 Expose retained byte and fixed scalar views over mapped/buffered backing — baseline evidence: include/ddm/view.hpp; mapped_edit.hpp; src/mapped_edit.cpp; tests/view.cpp
  - [x] 10.4.2 Support private writable snapshots with bounded resize and fresh-path publication — baseline evidence: include/ddm/view.hpp; mapped_edit.hpp; src/mapped_edit.cpp; tests/view.cpp
  - [ ] 10.4.3 Define zero-copy eligibility per layout and transform
  - [ ] 10.4.4 Implement safe page/window mapping and bounded fallback
  - [ ] 10.4.5 Implement transactional edit lifecycle, concurrency and durability contracts
    - [ ] 10.4.5.1 Define CREATE_ONLY, REPLACE_IF_UNCHANGED and EXPLICIT_REPLACE policies
    - [ ] 10.4.5.2 Implement optimistic conflict detection
    - [ ] 10.4.5.3 Validate private edit, resize and commit state lifecycle
    - [ ] 10.4.5.4 Implement arbitrary-width typed views
  - [ ] 10.4.6 Test map failure, external truncation policy, retained views and large offsets

- [ ] 10.5 BlobDDM (0x10) — streaming, chunks and ranges
  - [x] 10.5.1 Read/write raw, Zstd, LZ4 and zlib-wrapped DEFLATE chunks — baseline evidence: include/ddm/blob_stream.hpp; src/blob_stream.cpp; tests/blob_stream.cpp
  - [x] 10.5.2 Stream logical ranges with per-chunk integrity — baseline evidence: include/ddm/blob_stream.hpp; src/blob_stream.cpp; tests/blob_stream.cpp
  - [x] 10.5.3 Read/write mode 13 authenticated chunks using AES-256-GCM — baseline evidence: include/ddm/blob_stream.hpp; src/blob_stream.cpp; tests/blob_stream.cpp
  - [ ] 10.5.4 Implement partial range mutation and append/truncate
    - [ ] 10.5.4.1 Implement append/replace/remove chunk
    - [ ] 10.5.4.2 Implement replace/insert/erase logical range
      - [ ] 10.5.4.2.1 Map logical range to affected chunks
      - [ ] 10.5.4.2.2 Stage affected chunks and directory
      - [ ] 10.5.4.2.3 Validate and publish range mutation
    - [ ] 10.5.4.3 Implement truncate and validate reconstructed range
  - [ ] 10.5.5 Define encrypted chunk reuse, nonce uniqueness and key rotation
    - [ ] 10.5.5.1 Define chunk identity, AAD and reuse eligibility
    - [ ] 10.5.5.2 Implement mutation with fresh nonce and authentication tag
    - [ ] 10.5.5.3 Implement caller-owned key rotation policy
  - [ ] 10.5.6 Implement alternative fixed/adaptive/content-defined chunking and sparse ranges
    - [ ] 10.5.6.1 Implement variable and content-defined chunk descriptors
    - [ ] 10.5.6.2 Implement sparse regions and deduplicated chunks
    - [ ] 10.5.6.3 Implement external blob resolver contract
  - [ ] 10.5.7 Implement bounded parallel processing and incremental range indexing
  - [ ] 10.5.8 Measure multi-gigabyte streaming, random range latency and fault recovery
    - [ ] 10.5.8.1 Exercise generated or sparse-file logical blobs above 4 GiB
    - [ ] 10.5.8.2 Exercise large authenticated and compressed streams
    - [ ] 10.5.8.3 Record peak working memory and throughput


## 11. Advanced physical profiles

- [ ] 11.1 RowPageDDM (0x04) — slotted pages
  - [ ] 11.1.1 Specify versioned page header and slot grammar
    - [ ] 11.1.1.1 Grammar or interface review
    - [ ] 11.1.1.2 Acceptance evidence
  - [ ] 11.1.2 Implement page reader and slot lookup
  - [ ] 11.1.3 Implement page writer with configurable page size
  - [ ] 11.1.4 Implement insert/update/delete and overflow pages
  - [ ] 11.1.5 Implement compaction, fragmentation and free-space accounting
  - [ ] 11.1.6 Expose page-level mutation plan and recovery metadata hook
  - [ ] 11.1.7 Add independent exact page vectors, malformed overlap and crash-injection tests

- [ ] 11.2 ColumnarDDM (0x05) — columns and row groups
  - [ ] 11.2.1 Specify column header, row-group and directory grammar
    - [ ] 11.2.1.1 Grammar or interface review
    - [ ] 11.2.1.2 Acceptance evidence
  - [ ] 11.2.2 Implement directory reader with explicit offset origin
  - [ ] 11.2.3 Implement fixed UINT/INT and FLOAT column readers/writers
  - [ ] 11.2.4 Implement variable STRING/BYTES offsets
  - [ ] 11.2.5 Implement independent presence and validity bitmaps
  - [ ] 11.2.6 Implement schema-derived versus self-describing column descriptors
  - [ ] 11.2.7 Implement adaptive row groups and per-column encoding/compression
  - [ ] 11.2.8 Implement nested LIST/RECORD and optional columns
  - [ ] 11.2.9 Implement projection, column pruning and row-range scans
  - [ ] 11.2.10 Implement min/max, null count, dictionary statistics and zone maps
  - [ ] 11.2.11 Implement predicate pushdown, batch/vector scans and late materialization
  - [ ] 11.2.12 Implement block-local update delta, replacement and compaction
  - [ ] 11.2.13 Add 64-byte local example and full-file independent positive/negative vectors
  - [ ] 11.2.14 Benchmark projection, selective predicate, nested reads and row-group adaptation

- [ ] 11.3 KeyValueDDM (0x06) — typed key/value stores
  - [ ] 11.3.1 Specify key/value record grammar and admissible canonical key types
    - [ ] 11.3.1.1 Grammar or interface review
    - [ ] 11.3.1.2 Acceptance evidence
  - [ ] 11.3.2 Implement bounded sequential and indexed lookup
  - [ ] 11.3.3 Implement writer with deterministic index and variable value framing
  - [ ] 11.3.4 Implement insert/update/delete/tombstone and atomic replacement
  - [ ] 11.3.5 Implement ordered range scan and hash index integration
  - [ ] 11.3.6 Add independent fixtures and distribution benchmarks

- [ ] 11.4 IndexDDM (0x07) — index structures
  - [ ] 11.4.1 Specify index descriptor, key comparator and target identity
    - [ ] 11.4.1.1 Grammar or interface review
    - [ ] 11.4.1.2 Acceptance evidence
  - [ ] 11.4.2 Implement bounded B-tree/B+tree page reader and search
  - [ ] 11.4.3 Implement hash index and collision handling
  - [ ] 11.4.4 Implement index construction and incremental update
  - [ ] 11.4.5 Implement range scans and validation against source
  - [ ] 11.4.6 Add independent structure vectors and benchmark lookup/range/update

- [ ] 11.5 SortedRunDDM (0x08) — immutable sorted runs
  - [ ] 11.5.1 Specify sorted-run header, block index, key order and sequence metadata
    - [ ] 11.5.1.1 Grammar or interface review
    - [ ] 11.5.1.2 Acceptance evidence
  - [ ] 11.5.2 Implement bounded block and point lookup
  - [ ] 11.5.3 Implement run writer and sparse index generation
  - [ ] 11.5.4 Implement range iterator and multi-run merge primitives
  - [ ] 11.5.5 Implement compaction plan and immutable publication
  - [ ] 11.5.6 Add independent sorted/corrupt run vectors and write-amplification benchmarks

- [ ] 11.6 JournalDDM (0x09) — append records and recovery framing
  - [ ] 11.6.1 Specify record framing, sequence, transaction identity and checksum
    - [ ] 11.6.1.1 Grammar or interface review
    - [ ] 11.6.1.2 Acceptance evidence
  - [ ] 11.6.2 Implement streaming append/read with bounded records
  - [ ] 11.6.3 Implement checkpoint and replay cursor APIs
  - [ ] 11.6.4 Implement durability hooks and segment rotation
  - [ ] 11.6.5 Implement repair/truncate as explicit operation
  - [ ] 11.6.6 Add fault-injected torn-write, checksum, replay and sequence tests

- [ ] 11.7 EventDDM (0x0A) — ordered events
  - [ ] 11.7.1 Specify event identity, timestamp/sequence and schema payload
    - [ ] 11.7.1.1 Grammar or interface review
    - [ ] 11.7.1.2 Acceptance evidence
  - [ ] 11.7.2 Implement bounded append and sequential reader
  - [ ] 11.7.3 Implement index by sequence and time
  - [ ] 11.7.4 Implement filtering, subscription cursor and retention hooks
  - [ ] 11.7.5 Implement immutable segments and replay/dedup contracts
  - [ ] 11.7.6 Add exact fixtures and append/replay benchmarks

- [ ] 11.8 GraphDDM (0x0B) — vertices and edges
  - [ ] 11.8.1 Specify graph descriptors and stable node/edge identity
    - [ ] 11.8.1.1 Grammar or interface review
    - [ ] 11.8.1.2 Acceptance evidence
  - [ ] 11.8.2 Implement vertex and edge readers and writers
  - [ ] 11.8.3 Implement adjacency indexes and neighbor iteration
  - [ ] 11.8.4 Implement node/edge mutation with referential integrity
  - [ ] 11.8.5 Implement compact CSR-style and dynamic adjacency layouts
  - [ ] 11.8.6 Add independent fixtures for cycles, dangling edges and sparse IDs

- [ ] 11.9 SparseDDM (0x11) — sparse collections
  - [ ] 11.9.1 Specify sparse coordinate/index and default semantics
    - [ ] 11.9.1.1 Grammar or interface review
    - [ ] 11.9.1.2 Acceptance evidence
  - [ ] 11.9.2 Implement coordinate and compressed sparse layouts
  - [ ] 11.9.3 Implement point and range reads with logical shape
  - [ ] 11.9.4 Implement sparse writer and update/merge
  - [ ] 11.9.5 Implement encoding and index adaptation
  - [ ] 11.9.6 Add independent empty, huge shape, duplicate and malformed vectors

- [ ] 11.10 TimeSeriesDDM (0x12) — time-indexed samples
  - [ ] 11.10.1 Specify timestamp base, unit, series identity and sample schema
    - [ ] 11.10.1.1 Grammar or interface review
    - [ ] 11.10.1.2 Acceptance evidence
  - [ ] 11.10.2 Implement time-block reader and writer
  - [ ] 11.10.3 Implement time-range lookup and per-block statistics
  - [ ] 11.10.4 Implement append, late arrival and compaction policies
  - [ ] 11.10.5 Implement compression and downsampling interfaces
  - [ ] 11.10.6 Add independent timestamp boundary, negative delta and corrupt block vectors

- [ ] 11.11 TensorDDM (0x13) — multidimensional data
  - [ ] 11.11.1 Specify rank, shape, element type, order, stride and storage descriptors
    - [ ] 11.11.1.1 Grammar or interface review
    - [ ] 11.11.1.2 Acceptance evidence
  - [ ] 11.11.2 Implement dense contiguous and strided reader/writer
  - [ ] 11.11.3 Implement tiled and chunked tensors
  - [ ] 11.11.4 Implement sparse tensor integration and nullable semantics
  - [ ] 11.11.5 Implement bounded slicing, reshape and block update
  - [ ] 11.11.6 Add independent rank-zero/empty, overflow, non-native width and malformed shape vectors


## 12. Security and publication

- [ ] 12.1 Compression, encryption, integrity and trust
  - [x] 12.1.1 Support optional Zstd, LZ4, DEFLATE and OpenSSL AES-256-GCM — baseline evidence: include/ddm/compression.hpp; transform.hpp; src/compression.cpp; src/transform.cpp; tests/transform.cpp
  - [x] 12.1.2 Check blob CRC, snapshot SHA-256 and authenticated section/chunk framing — baseline evidence: include/ddm/compression.hpp; transform.hpp; src/compression.cpp; src/transform.cpp; tests/transform.cpp
  - [ ] 12.1.3 Define codec, encryption, hash and signature registry descriptors
    - [ ] 12.1.3.1 Separate wire algorithm identifiers from provider identifiers
    - [ ] 12.1.3.2 Expose common availability/validate/encode/decode/authenticate interface
    - [ ] 12.1.3.3 Define descriptor and authenticated metadata scope
  - [ ] 12.1.4 Implement generic bounded transform pipeline for eligible layouts
  - [ ] 12.1.5 Define key ownership, AAD, nonce and key-rotation contracts
  - [ ] 12.1.6 Implement generic integrity and Merkle verification for sections and blocks
    - [ ] 12.1.6.1 Implement reusable block and section checksum descriptors
    - [ ] 12.1.6.2 Implement reusable block and section hashes
    - [ ] 12.1.6.3 Implement partial Merkle proofs and root verification
  - [ ] 12.1.7 Implement digital signature envelope and explicit trust policy
    - [ ] 12.1.7.1 Select vetted signature provider and review format allocation
    - [ ] 12.1.7.2 Define physical versus canonical logical signature coverage
    - [ ] 12.1.7.3 Implement verify/sign with caller trust policy
  - [ ] 12.1.8 Test corrupted tags, wrong keys, swapped chunks, compression bombs and provider matrix

- [ ] 12.2 Safe publication and recovery
  - [x] 12.2.1 Sync POSIX parent directory after durable publication — baseline evidence: src/storage.cpp; src/revisions.cpp; docs/RELEASING.md; tests/revisions.cpp
  - [x] 12.2.2 Exercise staged-write fault preserving prior file and cleaning temporary output — baseline evidence: src/storage.cpp; src/revisions.cpp; docs/RELEASING.md; tests/revisions.cpp
  - [ ] 12.2.3 Specify platform durability and atomic replacement guarantees
  - [ ] 12.2.4 Implement injected failure at every commit phase
    - [ ] 12.2.4.1 Inject disk-full, short read/write, allocation and mapping failure
    - [ ] 12.2.4.2 Inject interrupted flush, rename and directory sync
    - [ ] 12.2.4.3 Inject temporary path collision and existing-target conflict
  - [ ] 12.2.5 Implement safe temporary file ownership and path handling
  - [ ] 12.2.6 Test multi-process writers, concurrent readers, disk full and power-loss simulation


## 13. Tools and API

- [ ] 13.1 Analyzer and validator
  - [x] 13.1.1 Provide JSON analysis and bounded full document validation — baseline evidence: tools/ddm-inspect.cpp; include/ddm/document.hpp; tests/inspect.py
  - [ ] 13.1.2 Separate structural, semantic, reference, integrity and full validation modes
  - [ ] 13.1.3 Expose reusable library analysis/validation reports
  - [ ] 13.1.4 Account for every occupied byte
  - [ ] 13.1.5 Report distributions and access costs per profile/layout
    - [ ] 13.1.5.1 Report logical type, width, null/missing and registry distributions
    - [ ] 13.1.5.2 Report schema layouts, packed blocks and overflow
    - [ ] 13.1.5.3 Report snapshot/delta/cache/blob metrics
    - [ ] 13.1.5.4 Expose human-readable, JSON and CSV where appropriate
  - [ ] 13.1.6 Implement validation limits and safe partial diagnostics
  - [ ] 13.1.7 Add exact report fixtures and schema-version compatibility tests

- [ ] 13.2 Adaptive optimizer and lossless converter
  - [x] 13.2.1 Provide bounded sequence repacking and existing UINT optimization — baseline evidence: include/ddm/writer.hpp; src/profile_writer.cpp; tools/ddm-inspect.cpp
  - [ ] 13.2.2 Define semantic conversion contract
  - [ ] 13.2.3 Build compatibility matrix of supported source/target profiles and layouts
  - [ ] 13.2.4 Implement a dry-run conversion/optimization plan
  - [ ] 13.2.5 Implement profile-independent logical cursor and streaming conversion
  - [ ] 13.2.6 Implement workload-aware optimizer with Pareto objectives
    - [ ] 13.2.6.1 Expose optimization objectives
    - [ ] 13.2.6.2 Estimate metadata, payload, CPU, IO and mutation amplification
    - [ ] 13.2.6.3 Evaluate valid candidate Pareto frontier and honor explicit layout pin
  - [ ] 13.2.7 Verify semantic equivalence before atomic publication
  - [ ] 13.2.8 Add independent cross-profile conversion and optimizer oracle tests

- [ ] 13.3 CLI and public C++ API
  - [x] 13.3.1 Expose installable DDM::Core and ddm-inspect CLI — baseline evidence: tools/ddm-inspect.cpp; include/ddm; docs/GETTING-STARTED.md
  - [ ] 13.3.2 Complete public API for registries, schemas, values, references, storage and tools
  - [ ] 13.3.3 Provide stable commands for inspect/analyze/validate/convert/optimize
  - [ ] 13.3.4 Provide commands for registry/schema, section, key, record and range inspection
  - [ ] 13.3.5 Provide safe snapshot/delta/blob and migration operations
  - [ ] 13.3.6 Define ABI/API evolution and language-binding boundary


## 14. Testing, performance and release

- [ ] 14.1 Verification: local tests, properties, fuzzing and fault injection
  - [x] 14.1.1 Maintain existing binary, document, transform, integer, decimal, view, lazy, blob, revisions and CLI test infrastructure — baseline evidence: tests; CMakeLists.txt; Makefile
  - [x] 14.1.2 Maintain parser fuzz target, sanitizers and installed consumer test — baseline evidence: tests; CMakeLists.txt; Makefile
  - [ ] 14.1.3 Build positive/negative tests per requirement and layout
  - [ ] 14.1.4 Add property tests for checked arithmetic, canonicalization, re-encoding and conversion
  - [ ] 14.1.5 Add dedicated fuzz targets for registry, schema, each profile, transform and mutation
  - [ ] 14.1.6 Add concurrency and ThreadSanitizer coverage
  - [ ] 14.1.7 Add fault injection for storage, provider, allocation and stream IO
  - [ ] 14.1.8 Record coverage and gaps by requirement ID

- [ ] 14.2 Independent conformance and compatibility
  - [x] 14.2.1 Pin and execute independent corpus with provider configurations — baseline evidence: ddm-conformance; .github/workflows/ci.yml; docs/IMPLEMENTATION-STATUS.md
  - [x] 14.2.2 Use independent CLI and installed C++ adapter — baseline evidence: ddm-conformance; .github/workflows/ci.yml; docs/IMPLEMENTATION-STATUS.md
  - [ ] 14.2.3 Provide positive and negative vectors for each supported mode and type
    - [ ] 14.2.3.1 Add positive exact byte vectors for every reader layout
    - [ ] 14.2.3.2 Add malformed/truncated vectors for every structural boundary
    - [ ] 14.2.3.3 Add writer exact-byte fixtures independently of writer code
  - [ ] 14.2.4 Provide independent writer byte comparisons and cross-reader interoperability
  - [ ] 14.2.5 Test wire 1.0/1.1 version skew and unknown features
  - [ ] 14.2.6 Publish per-profile read/write/validation evidence with explicit NOT_TESTED cells
  - [ ] 14.2.7 Require reviewed report for each of nine v0.1.0 profiles

- [ ] 14.3 Benchmarks and performance
  - [x] 14.3.1 Provide runnable benchmark executable — baseline evidence: benchmarks/bench.cpp; benchmarks/README.md
  - [ ] 14.3.2 Measure stored bytes including all metadata, throughput and latency
  - [ ] 14.3.3 Benchmark fixed/variable/width table/bitpack/FOR/RLE/dictionary/adaptive encodings
  - [ ] 14.3.4 Benchmark Standard/Schema/Packed and future row/column profiles
  - [ ] 14.3.5 Benchmark full-copy vs block snapshots, byte vs semantic delta and buffered/lazy/mapped reads
  - [ ] 14.3.6 Add regression baselines and reproducible workload generator

- [ ] 14.4 Build, distribution and release
  - [x] 14.4.1 Maintain C++20 CMake/Make, installed package consumer and optional providers — baseline evidence: CMakeLists.txt; Makefile; release/release.json; scripts/release.py; .github/workflows
  - [x] 14.4.2 Maintain Linux GCC/Clang, Windows MSVC, macOS, sanitizer, provider and conformance CI definitions — baseline evidence: CMakeLists.txt; Makefile; release/release.json; scripts/release.py; .github/workflows
  - [x] 14.4.3 Maintain manifest-driven source candidate staging — baseline evidence: CMakeLists.txt; Makefile; release/release.json; scripts/release.py; .github/workflows
  - [ ] 14.4.4 Add AArch64, broader provider combinations and ThreadSanitizer coverage
  - [ ] 14.4.5 Add reproducible source ZIP/TAR.GZ checksums and install verification on supported platforms
  - [ ] 14.4.6 Run release.py check, readiness and gate on final candidate
    - [ ] 14.4.6.1 Run existing Make and CMake tests before and after change
    - [ ] 14.4.6.2 Run enabled/disabled provider matrices and installed consumer
    - [ ] 14.4.6.3 Run manifest check, readiness and gate
  - [ ] 14.4.7 Review tested commit, spec/corpus pin, ancestry and release-only tree differences
  - [ ] 14.4.8 Publish v0.1.0 only after authorized release and reviewed evidence


## 15. Function and database integration

- [ ] 15.1 Function metadata, DDM-IR and runtime boundary
  - [ ] 15.1.1 Specify function and dependency registry metadata
    - [ ] 15.1.1.1 Grammar or interface review
    - [ ] 15.1.1.2 Acceptance evidence
  - [ ] 15.1.2 Specify FUNCTION_REF and closure value framing
    - [ ] 15.1.2.1 Grammar or interface review
    - [ ] 15.1.2.2 Acceptance evidence
  - [ ] 15.1.3 Implement inert metadata reader/writer and inspection
  - [ ] 15.1.4 Define universal/multi-language implementation selection contract
    - [ ] 15.1.4.1 Grammar or interface review
    - [ ] 15.1.4.2 Acceptance evidence
  - [ ] 15.1.5 Specify separate DDM-IR/runtime trust and sandbox integration
    - [ ] 15.1.5.1 Grammar or interface review
    - [ ] 15.1.5.2 Acceptance evidence
  - [ ] 15.1.6 Add negative metadata and unknown required capability vectors

- [ ] 15.2 Database integration boundary and long-term program
  - [ ] 15.2.1 Define stable storage interfaces for row, column, KV, LSM, graph, time-series and hybrid engines
    - [ ] 15.2.1.1 Grammar or interface review
    - [ ] 15.2.1.2 Acceptance evidence
  - [ ] 15.2.2 Define database catalog interchange and schema evolution interface
    - [ ] 15.2.2.1 Grammar or interface review
    - [ ] 15.2.2.2 Acceptance evidence
  - [ ] 15.2.3 Define page/record manager and buffer pool integration
    - [ ] 15.2.3.1 Grammar or interface review
    - [ ] 15.2.3.2 Acceptance evidence
  - [ ] 15.2.4 Define WAL/checkpoint/MVCC integration contract
    - [ ] 15.2.4.1 Grammar or interface review
    - [ ] 15.2.4.2 Acceptance evidence
  - [ ] 15.2.5 Define index and scan interfaces for planner/executor
    - [ ] 15.2.5.1 Grammar or interface review
    - [ ] 15.2.5.2 Acceptance evidence
  - [ ] 15.2.6 Define single-file and multi-file catalog/maintenance integration
    - [ ] 15.2.6.1 Grammar or interface review
    - [ ] 15.2.6.2 Acceptance evidence
  - [ ] 15.2.7 Require separate DB crash, concurrency, query correctness and runtime evidence


## Release evidence checklist (cross-reference; not a separate completion score)

Use 14.2 and 14.4 for the authoritative tasks. A release report must list each required profile, every claimed layout/version, actual pass/fail/not-tested, exact core/spec/corpus revisions, provider configuration, compiler and reviewer. Construct comparable Standard/Schema/Packed logical records, corrupt each structural boundary, exercise unknown required/optional features and cross-section references, and verify every claimed capability. Do not count a documentation-only commit as an implementation milestone.

## Audit provenance

The checkboxes above are conservative, based on the current section of [IMPLEMENTATION-STATUS.md](docs/IMPLEMENTATION-STATUS.md), the prior roadmap, repository structure and build/release definitions at the baseline. Historical audit tables may describe superseded gaps. The latest current section is preferred when it explicitly reports a newer exercised capability. No new binaries, tests, or CI jobs were executed in this documentation change. Re-evaluate against current HEAD before starting work.

