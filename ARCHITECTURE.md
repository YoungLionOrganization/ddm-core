# DDM Core — Master Architecture and Engineering Contract

> Status: engineering requirements, not a new wire specification. Audit date: 2026-12-08.
> Baseline core revision: `898d6798977bf362f62c9c469b6c9bdf610948692f9a547443950b147a231bd5`. Read [ROADMAP.md](ROADMAP.md) for live, granular completion state.

## How to use this document

Persistent unresolved decisions: [WIRE-DECISIONS-OPEN.md](docs/WIRE-DECISIONS-OPEN.md). Review these before assigning new identifiers or changing framing.

This is the persistent context for humans and coding agents working on the Dynamic Data Model C++20 reference core. It consolidates the established DDM design, the prior completion prompts, the current implementation audit and the full long-term architecture. It deliberately distinguishes an implemented subset, a design target and a frozen wire rule. A requirement here is not permission to claim that it is implemented.

**Authority order:** owner-approved invariants and decisions in [ddm-spec/DECISIONS.md](https://github.com/YoungLionOrganization/ddm-spec/blob/main/DECISIONS.md); the applicable versioned [bootstrap grammar](https://github.com/YoungLionOrganization/ddm-spec/blob/main/BOOTSTRAP-DRAFT.md), [1.1 grammar](https://github.com/YoungLionOrganization/ddm-spec/blob/main/FORMAT-1.1.md), [schema catalog](https://github.com/YoungLionOrganization/ddm-spec/blob/main/SCHEMA-CATALOG-1.md) and [immutable storage](https://github.com/YoungLionOrganization/ddm-spec/blob/main/IMMUTABLE-STORAGE.md); reviewed independent fixtures; this engineering contract; historical draft examples. If these conflict, do not invent a wire rule: record the discrepancy and seek a versioned decision. Do not silently rewrite existing data. [DESIGN.md](DESIGN.md) remains the detailed core engineering notes and [IMPLEMENTATION-STATUS.md](docs/IMPLEMENTATION-STATUS.md) preserves the audit history. The master source brief is reproduced in the appendix as a historical design reference; its provisional numeric assignments and earlier release scope are not normative merely because they are reproduced.

## Architectural model

```text
Applications / bindings        Database engine / explicit runtime (separate)
             |                               |
Public logical document / value / schema / reference APIs
             |
Validation + analysis + conversion + optimization
             |
Profile dispatch: 20 layouts, storage semantics and access policies
             |
Shared encoding, registry, schema, identity, checked mutation planning
             |
Bounded Source/Sink, cache, mapping, integrity, provider, publication
             |
Checked binary primitives and operation-wide resource context
```

The dependency arrows point downward. Lower layers do not depend on CLI, DB or runtime. A logical value is independent of its storage width; a physical layout describes placement; storage semantics describe revision/mutation; access policy describes when/how bytes are read. These are orthogonal: e.g. a ColumnarDDM section may be immutable, compressed and lazily accessed through a ContainerDDM. Compose shared components, not 20 duplicated parsers. Core owns the bytes and their safety, not database query language or automatic function execution.

### Invariants that must never be weakened

- Exactly one INT type and one UINT type. Physical width is arbitrary for logical integers; current metadata width markers are restricted to 1–8 bytes. Host integer width is not a wire type.
- A registered field body is **ID | LEN | VALUE**, not ID | TYPE | LEN | VALUE. The header's registry resolves the type. A heterogeneous item or dynamic/union field carries a discriminator only where needed. Fixed/shared widths omit per-value LEN only if exact byte extent is determinable from validated context. Never add a per-value LENLEN without a negotiated specification.
- Every value must have an exact recoverable byte extent before it is decoded or skipped. Explicit LEN is mandatory in dynamic frames. Fixed stride, checked offsets or schema-provided width are permitted alternatives, not an exception to bounds checking.
- NULL, MISSING, empty STRING/BYTES/LIST/MAP, zero and false are distinct. A default is a resolved view, not a mutation of absent data.
- Metadata widths (ID, TYPE, LEN, REF, OFFSET) and value widths are independent. Growth can require widening only a slot, block, section or descriptor. No unchecked arithmetic, narrowing or hidden lossy cast.
- Registries and schemas resolve identity in scope. Numeric local IDs are not global identity. References must survive relocation; never serialize native pointers.
- Unknown optional length-delimited data is preserved or explicitly reported as unsupported by a transformation; unknown required data prevents a successful decode. No silent data loss.
- All inputs are untrusted. Authenticate before exposing plaintext, limit work before allocating, do not execute stored functions, and do not access external resources implicitly.
- No performance, conformance or release claim without reproducible evidence. Never bypass the release gate.

### Baseline and scope

The current audit reports nine partially implemented profiles (Standard, Schema, Packed, Container, Immutable, Delta, Lazy, Mapped, Blob). Eleven advanced profiles are specification/planning work, not implemented merely by an enum or document. The current audit records 126 executable independent scenarios per provider configuration. The public release manifest still has `conformance_report: null`. Historical counts (88, 101, 116, 119) belong to earlier revisions. The first reader decision historically covered Standard/Schema/Packed plus mixed Container; the current release tooling requires evidence for all nine. Do not narrow that current gate. Current docs-only audit is not a new CI execution.

### Engineering conventions

Work from current main and inspect local changes. Do not reimplement completed behavior. Use an English Conventional Commit for each meaningful increment, together with directly dependent tests. Keep a buildable tree; no force push, hard reset, history rewrite or artificial test removal. For a new wire behavior, commit the decision and independent vector in the appropriate companion repositories and pin the revisions. A blocked design decision stops only dependent work. For each requirement below, the acceptance unit is a public or internal observable contract plus tests, not a stub, enum, comment or README claim. For a new profile, the descriptor must specify grammar, offsets/origin, widths, count, nullability, encoding, limits, version and compatibility before writing bytes. Add a bounded reader, writer, mutation policy, independent positive and negative vectors, API documentation and benchmark evidence separately. Not every profile must support in-place mutation; unsupported operations must reject safely.

## Implementation workflow per requirement

1. Identify the numeric ID in ROADMAP.md; inspect the linked core files, specification revision and relevant fixtures.
2. Determine dependencies, version/profile scope, existing code and exact observable gap. Add or update tests first where practicable.
3. Implement the smallest safe increment; maintain one operation budget, checked extents, explicit ownership and error contracts. Preserve legacy bytes and unknown optional data.
4. Test empty/boundary/invalid inputs and failure atomicity where applicable. A same-core round trip does not replace independent fixture verification. Record commands, revisions, provider settings and actual results.
5. Update the exact roadmap leaf only if its acceptance is met; leave remaining leaves open. Commit source and directly dependent tests together. Continue independent open work. Do not publish public releases without authorization.

## Numbered requirements

The numeric IDs below are stable and shared with ROADMAP.md. Section headings are thematic, not evidence of completion. The requirement text defines intended behavior; the roadmap holds current status. The appendix contains detailed original examples and future program context.


## 1. Governance and delivery gates

### 1.1. Governance and scope

**Implementation/evidence surface:** AGENTS.md; DESIGN.md; ddm-spec/DECISIONS.md.

#### 1.1.1. Maintain C++20 reference library and portable binary model

Keep the library independent of database engines, language runtimes and GUI applications.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 1.1.2. Keep format and library versions distinct

DDM wire 1.0/1.1 are not the core package v0.1.0; never infer wire compatibility from SemVer.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 1.1.3. Define approved capability matrix by version, profile, layout and read/write direction

Unknown or draft features are not release claims; publish a precise capability manifest.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 1.1.4. Keep database/runtime integration contracts separate

Expose bounded page, identity, catalog, journal and function metadata interfaces; do not implement or execute a database or VM as a side effect of decoding.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 1.1.5. Record wire decisions in ddm-spec before allocating identifiers

Include compatibility, alternatives, byte grammar, error cases and reviewed fixtures; preserve old vectors.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 1.1.6. Enforce incremental engineering workflow

Read current HEAD, local changes, tests and roadmap; preserve working code; commit meaningful English Conventional Commits; never hard-reset or force-push.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 1.1.7. Maintain architecture and roadmap traceability

Stable numeric requirement IDs; no renumbering on insertion; update evidence and only the matching leaf in a change.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 1.2. Release order and dependency gates

**Implementation/evidence surface:** release/release.json; docs/RELEASING.md; .github/workflows/ci.yml.

#### 1.2.1. Keep existing nine profiles as first completion scope

Standard, Schema, Packed, Container, Immutable, Delta, Lazy, Mapped and Blob remain partial; no whole-profile completion inferred.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 1.2.2. Resolve P0 safety and registry/schema foundation before dependent work

Prioritize checked resource accounting, type descriptor checks, scope identity, width growth and compatibility; independent tasks may proceed.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 1.2.3. Close existing nine profile gaps before claiming the next advanced profiles

Do not turn an earlier completion-only prompt into a feature expansion task; new profiles belong to subsequent program milestones.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 1.2.4. Require reviewed nine-profile passing evidence for public v0.1.0

Manifest conformance_report is null at audit; candidate packaging is not permission to release.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 1.2.5. Gate DB and runtime expansion behind proven core semantics

Database catalog, recovery, query execution and VM have separate ownership; no accidental execution of stored code.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.


## 2. Binary core and operation context

### 2.1. Binary primitives, bounds and metadata widths

**Implementation/evidence surface:** include/ddm/binary.hpp; src/binary.cpp; tests/binary.cpp.

#### 2.1.1. Read and write 1–8-byte little-endian metadata

Independent ID, TYPE, LEN, REF and OFFSET widths; cover 1, 3, 5, 8-byte values and truncation.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.1.2. Check cursor, byte extent and native-width overflow

Reject length greater than parent remainder, check addition and multiplication before allocating or indexing; keep cursor/output unchanged on primitive failure.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.1.3. Represent arbitrary-width logical magnitude and checked native narrowing

Magnitude cursor and integer bridges are present; metadata width remains version-limited.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.1.4. Add negotiated metadata widths beyond eight bytes

Do not change 1.0/1.1 wire silently; distinguish arbitrary magnitude from host size_t and reject unaddressable extents.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.1.5. Unify checked read/write, seek and subspan arithmetic

Use one audited implementation across memory, file, mmap, blob, delta and profile writers; check count+1 and ceil division.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 2.1.5.1. Checked add/subtract/multiply and ceiling division for host offsets

Cover OFFSET+LEN, COUNT*WIDTH, INDEX*STRIDE, HEADER+BODY, block count*size and count+1; verify no intermediate wrap.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 2.1.5.2. Checked magnitude-to-native narrowing

Reject unaddressable metadata before size_t conversion; no truncating casts.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 2.1.5.3. Unify memory and stream cursor contracts

On failure leave cursor and destination unchanged where promised; separately report partial external I/O.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 2.1.6. Implement bounded sub-cursors with absolute diagnostic origin

Child lengths cannot consume neighboring sections; document exact end rules and distinguish truncated and malformed input.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.1.7. Centralize width planning and capacity prediction

Calculate actual maximum ID, type, length, offset, reference, count and header sizes independently; iterate until layout stabilizes.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 2.1.7.1. Calculate independent metadata maxima

Track largest field ID, type ID, LEN, REF, OFFSET and count; header length has a separate current fixed limit.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 2.1.7.2. Plan recursive framing and size to a fixed point

Wider LEN changes nested extents and therefore parent offsets; rerun bounded plan until stable.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 2.1.7.3. Expose reject versus re-encode outcome

No mutation of original on plan failure; report changed widths and affected sections.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 2.1.8. Test metadata widening at each 255/256, 65535/65536 and larger boundary

An offset may widen independently of a value; never silently truncate or wrap; rollback if policy rejects growth.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 2.2. Universal bootstrap and feature negotiation

**Implementation/evidence surface:** ddm-spec/BOOTSTRAP-DRAFT.md; FORMAT-1.1.md; src/document.cpp; tests/document.cpp.

#### 2.2.1. Recognize 16-byte 1.0/1.1 bootstrap and magic 44 44 4D 00

Read fixed prefix first; verify version, profile, flags, root options and header extent before interpreting variable metadata.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.2.2. Decode independent width bytes and bounded header registry

Widths at offsets 8–12, root/options at 13, little-endian header extent at 14–15 for current draft.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.2.3. Preserve 1.1 optional envelopes in field-root rebuilds

Keep opaque bytes and order; reject unsupported required features.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.2.4. Support safe feature-envelope preservation in every eligible writer and conversion

Reject before publication if target cannot preserve a required semantic or unknown optional envelope.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.2.5. Design negotiated extended header size, profile/version identifiers and directory discovery

Specify bootstrap compatibility and exact framing before implementation; no unreviewed magic or flag assignments.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.2.6. Define required versus optional capabilities at every scope

Validate unknown descriptors even for zero entries, forbid silent fallback and distinguish skip from successful decode.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.2.7. Implement shared header builder and parser across profile dispatch

No duplicate private wire constants; section-local widths and version may differ from parent.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.2.8. Add independent version-skew, unknown-bit and header-limit vectors

Test invalid widths, truncated registry, duplicate envelope, unsupported required features and legacy producer/reader combinations.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 2.3. Operation context, resource management and errors

**Implementation/evidence surface:** include/ddm/document.hpp; src/document.cpp; src/stream_io.hpp.

#### 2.3.1. Charge reader metadata, indexes and buffers to cumulative allocation budget

Current reader/nested validation scope only; do not claim global operation coverage.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.3.2. Expose bounded reader limits and typed diagnostics

Header, entries, per-value bytes, nesting and container depth; include byte offset and field where available.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.3.3. Define one explicit operation context propagated through every child, provider and transform

Track aggregate allocation, retained memory, decoded bytes, element count, work, references, recursion, I/O and temporary storage independently.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 2.3.3.1. Account aggregate input, logical output and decoded node count

Charge each nested child to the same shared context; do not reset budget at section boundaries.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 2.3.3.2. Account allocated, materialized and retained bytes

Include vector capacity, offset and registry arrays, temp buffers, decompression, canonical buffers and cache entries; conservative estimates, not a process RSS claim.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

###### 2.3.3.2.1. Charge metadata/container allocations

Check vector capacity, indexes, registry and schema allocation before construction.

###### 2.3.3.2.2. Charge transform and canonical intermediates

Reserve decoded, decrypted and canonical buffer budget before work.

###### 2.3.3.2.3. Charge retained cache/view ownership

Release only when last retained owner is gone; no double count of same shared backing.

##### 2.3.3.3. Account arithmetic, canonicalization and reference work

Bound large-integer operations and duplicate detection before repeated passes; cycles use explicit traversal budget.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 2.3.3.4. Account decompression and temporary disk storage

Track stored/decoded/ratio ceilings and staging space; budget the whole pipeline not just one chunk.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 2.3.3.5. Integrate shared budget with writer, migration, optimizer and conversion

Pass context across phases and providers; report remaining budget deterministically.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 2.3.4. Add cancellation and deadline checkpoints without corrupting state

Long scans, hashing, decoding, conversion, publication and optimizer must stop predictably; return a distinct error.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.3.5. Translate allocation/IO/provider failure at public boundaries

Distinguish truncation, malformed, unsupported, range/overflow, resource exhausted, authentication, conflict, cancellation and IO errors.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.3.6. Guarantee deterministic diagnostic paths

Report profile/version, section, schema/field, logical index and absolute offset without exposing secret plaintext or keys.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 2.3.7. Test budget exhaustion across nested valid values and all transform stages

Use adversarial many-small-value cases, compressed bombs, huge declared counts, failing allocators and short I/O; ensure no unbounded work.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.


## 3. Logical type system

### 3.1. Logical types and exact numeric semantics

**Implementation/evidence surface:** include/ddm/integer.hpp; decimal.hpp; numeric.hpp; tests/integer.cpp; tests/decimal.cpp; tests/numeric.cpp.

#### 3.1.1. Keep exactly one INT and one UINT logical Type ID

Never introduce INT8/UINT8/INT64 wire types; physical byte width belongs to LEN, schema or encoding.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.1.2. Decode arbitrary-width INT two's complement and UINT magnitude

Little-endian; nonempty; zero canonical 00; INT 128 is 80 00 and -129 is 7F FF; UINT 2^64 uses nine bytes.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.1.3. Provide bounded arbitrary-precision integer arithmetic

Preserve exact values and detect range when narrowing; signed and unsigned comparison must be numeric, not lexicographic.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.1.4. Provide exact decimal arithmetic and typed numeric comparison

Keep FLOAT distinct; represent coefficient/exponent according to current grammar; no implicit lossy conversion.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.1.5. Validate UTF-8 byte lengths and embedded zero

No NUL termination, no implicit normalization; reject malformed Unicode scalar encodings.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.1.6. Preserve NULL, MISSING, empty values, zero and false

Presence and validity are independent; explicit null must not become absent or a default.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.1.7. Complete FLOAT precision and arithmetic policies

Specify supported IEEE layouts, NaN payloads, infinity, signed zero, subnormals, rounding and alternate encodings; version any canonical change.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 3.1.7.1. Expose FLOAT binary32/binary64 value API

Decode, encode and classify NaN, infinity, signed zero and subnormal values; retain single logical FLOAT ID.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 3.1.7.2. Implement arithmetic and checked precision conversion

Addition, subtraction, multiplication, division, rounding and error policy; distinguish exact vs approximate cross-type comparison.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 3.1.7.3. Define FLOAT equality, ordering and hashing

Specify NaN and signed-zero policy per API; independent vectors for noncanonical forms.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 3.1.7.4. Review alternate/arbitrary precision encodings

Version any alternative; never silently reinterpret binary32/64 payloads.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 3.1.8. Complete temporal and extended scalar contracts

Timestamp/duration units, epoch, timezone interpretation, precision and range must be explicit; do not confuse physical width with meaning.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.1.9. Define checked casts and operation-specific coercion

Negative INT to UINT rejects; exact decimal/float conversions require proof or explicit lossy policy; test across 1–N-byte boundaries.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.1.10. Complete type support matrix by context and wire version

For empty arrays and zero records validate descriptors independently; reject illegal DYNAMIC use until agreed.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 3.2. Composite types, canonicalization and semantic identity

**Implementation/evidence surface:** src/document.cpp; src/reencode.hpp; include/ddm/numeric.hpp; tests/document.cpp.

#### 3.2.1. Read and validate nested RECORD/LIST/TUPLE/MAP/SET and typed payloads

Use existing version grammar, registered fields and bounded recursion.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.2.2. Canonicalize built-in scalar and compound values with context

Canonical byte order and SHA-256 hashing are implemented for supported built-ins; keep semantic equality distinct from byte equality.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.2.3. Use namespaced scalar custom canonical identity

Namespace, stable type ID and type revision; independent vector across different local IDs.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.2.4. Specify stable canonical compound identity across registry contexts

Sort record fields by stable identity; maps and sets use declared equality and ordering; reference canonicalization must not depend on physical placement.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 3.2.4.1. Distinguish physical, canonical, typed logical and numeric equality

UINT(1) at widths 1 and 3 is same logical typed value; INT(1) and UINT(1) may be numerically equal without identical type identity.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 3.2.4.2. Resolve cross-document field identity via schema/registry context

Local field IDs 01/02 and 08/03 may map to same stable identities; equal names alone are insufficient.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 3.2.4.3. Define reference identity and canonical form

Do not hash a mutable byte offset as durable identity; reject unresolved external identity unless supported.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 3.2.5. Define duplicate policy and equality for all key-capable types

Handle numerics, strings, nullability, custom values and NaN under explicit versioned rules; reject unsupported key domains.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 3.2.5.1. Review TUPLE and RECORD as composite MAP keys

Define deterministic equality/ordering/hash, bounds and duplicate policy; no reference-bearing keys until identity is proven.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 3.2.5.2. Review LIST, MAP and custom composite keys

Specify order significance, nested identity and canonical framing; reject cycles or unsupported keys.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 3.2.5.3. Support composite SET uniqueness

Equivalent logical values in different physical forms must not be treated as distinct; test duplicate nested values.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 3.2.6. Support lazy borrowed composite traversal and streaming canonical hashes

Avoid allocating an owning copy for every node; bounded iterative traversal; match same canonical output as eager path.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.2.7. Implement recursive lossless width re-encoding for every supported context

Rewrite nested length/type/reference framing and default values; preserve opaque payloads or reject if their semantics cannot be proven.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 3.2.8. Add independent canonical fixtures for scalar, composite, custom and reference cases

Include reorderings, distinct identities, ambiguous values, invalid duplicate keys and different physical representations.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.


### 3.3. COLOR (candidate 0x0A) — format-aware fixed-size values

**Design status:** proposed; no implementation claimed. See [COLOR-DESIGN.md](docs/COLOR-DESIGN.md) and [open wire decisions](docs/WIRE-DECISIONS-OPEN.md). Owner direction: one logical COLOR type; format selector determines fixed payload width, preserving every sample byte including zeros; store format information once per homogeneous memory collection where possible. Owner clarification: reuse the existing per-value LEN slot at its full LENGTH_WIDTH, preserving physical field order and adding no format field or new physical layout. Resolve COLOR type then interpret that slot as format ID; derive actual extent. Existing structural lengths remain byte counts. Negotiate support before enabling the new semantic rule. Memory layouts are private, independent of wire profiles, bit-exact and transparent to ordinary generic access.

#### 3.3.1. Allocate one logical COLOR type and separate format namespace

Review WD-031; candidate 0x0A is not enabled in existing versions. Define feature/version negotiation and no duplicate logical RGB/RGBA/CMYK types.

##### 3.3.1.1. Review Type ID allocation in ddm-spec

Verify reserved range, custom type collisions and old reader behavior; publish reviewed decision before code.

##### 3.3.1.2. Define ColorFormatId registry and descriptor lifecycle

Stable format IDs separate from TYPE/FIELD IDs; version extension and immutable context resolution.

##### 3.3.1.3. Add COLOR capability dispatch for approved version

Unsupported version or required format fails before parsing; no silent alias to UINT.

#### 3.3.2. Define COLOR semantics within the existing wire layout and fixed-extent rules

Review WD-032. The owner clarified that the physical wire layout stays unchanged: use the full existing LENGTH_WIDTH slot as format selector when resolved type is COLOR. Other types and structural lengths retain their meanings. Existing version/required-feature negotiation is necessary for semantic compatibility. Read [COLOR-DESIGN.md](docs/COLOR-DESIGN.md).

##### 3.3.2.1. Reuse existing per-value LEN slot as COLOR Format ID without new field

Preserve ID|LEN|VALUE and TYPE|LEN|VALUE slot order and widths. No new FMT field, specialized wire layout or selector width. Review dynamic and fixed contexts separately; unsupported combinations reject.

##### 3.3.2.2. Preserve LENGTH_WIDTH and define unknown-format negotiation policy

Use full LENGTH_WIDTH in little-endian even when ID fits one byte. Checked format-ID fit; unknown format rejects unless an existing independent opaque envelope permits safe preservation. Old reader must reject before mis-skipping.

##### 3.3.2.3. Define fixed channel order, byte order and padding rules

RGB888 FF 00 0A exactly three bytes; black 00 00 00 exactly three; packed RGB565 00 F8 for red.

##### 3.3.2.4. Implement reader and writer with exact byte-boundary checks

Do not change 1.0/1.1 LEN meaning; check count*stride, child extent and all descriptor constraints.

##### 3.3.2.5. Resolve nested, dynamic, schema and existing fixed-layout contexts without adding per-value fields

Registered/dynamic field, LIST, MAP, SET, TUPLE, UNION, schema and packed contexts share type/format resolution. Existing DYNAMIC tag is inside its length-delimited payload: review bounded tag-first interpretation without adding fields, and preserve structural extents. Fixed layouts lacking per-value LEN need reviewed existing descriptor context, not a new slot.

##### 3.3.2.6. Centralize type-aware extent resolution for parsing and skipping

Resolve type before slot interpretation; keep stored selector and derived byte count separate. Apply to all skip, read, reencode, validation and writer paths.


##### 3.3.2.7. Test unchanged slot width and unsupported-reader rejection

Use LENGTH_WIDTH 1/2/3/5/8, same selector bytes padded little-endian, exact all-zero samples, COLOR preceding ordinary fields, unknown format and required-feature rejection.


#### 3.3.3. Define COLOR format and color-space semantics

Review WD-033; physical format, color space and alpha are distinct. Candidate IDs in design document remain proposals.

##### 3.3.3.1. Specify integer gray, RGB332/565/555, RGB/BGR and alpha-packed formats

Explicit bits/channel, byte/bit order, unused bit rules and range.

##### 3.3.3.2. Specify CMYK, HSV/HSL and high-precision formats

16-bit and float16/32 samples, hue scaling and sample ranges; unknown semantics not convertible.

##### 3.3.3.3. Define shared color-space/profile identity and alpha mode

sRGB vs linear/P3, device profiles, transfer functions, white point and premultiplied versus straight alpha.

##### 3.3.3.4. Define raw bytes, channel and packed unsigned accessor semantics

Document endian and display hex distinction; do not trim zero channels.

##### 3.3.3.5. Review custom formats, palette references and HDR extensions

Bounded fixed width descriptor, validation and extension policy.

#### 3.3.4. Implement packed homogeneous COLOR arrays and zero-copy access

Default memory target N*stride bytes plus one descriptor/owner, no per-value object. Fixed format permits direct indexing.

##### 3.3.4.1. Implement immutable ColorFormatDescriptor and borrowed ColorView

No per-element heap; safe lifetime and exact span.

##### 3.3.4.2. Implement owning fixed-format ColorArray and retained ColorArrayView

Packed RGB888 has stride 3, RGBA8888 stride 4; prove sizeof or explicit bytes; no per-value padding.

##### 3.3.4.3. Implement zero-copy/mapped and lazy fixed-format access

Validated contiguous untransformed data only; fallback bounded decode; distinguish RSS and mapped virtual memory.

##### 3.3.4.4. Implement SoA channel buffers and bulk iteration

Same payload bytes as interleaved; explicit conversion; no default duplicate buffers.

##### 3.3.4.5. Implement staged mutation, slicing and bounded growth

Checked offsets, lifetime and invalidation; old published snapshots remain readable.

#### 3.3.5. Implement adaptive mixed-format storage and exact palettes

Review WD-034; retain format/context and original ordering, choose measured memory/latency tradeoff.

##### 3.3.5.1. Implement local format/context dictionary and bit-packed tag plane

ceil(log2 K) bits per element, zero for homogeneous, exact padding and bounds.

##### 3.3.5.2. Implement RAM-only blocked packed arena with bounded O(1)-in-N lookup

Private RAM arena in original logical order; shared descriptor tags, block base every B=256 and 16-bit microcheckpoint every M=32 for bounded widths. At most 31 tag widths to sum; O(1) in N, no mandatory per-item offset. Tunable constants, actual latency benchmarked.

##### 3.3.5.3. Evaluate optional dense pools and rank-based indexing against packed arena

Reconstruct original order; validate pool counts; optional dense index only when justified.

##### 3.3.5.4. Implement homogeneous format runs and adaptive blocks

One descriptor per run/block; choose tag plane for alternating patterns.

##### 3.3.5.5. Implement exact palette/dictionary and constant/RLE encodings

Deduplicate typed identity including context; no implicit quantization; account for all metadata.

##### 3.3.5.6. Integrate memory/storage cost planner and bounded fallback

Compare raw, tag, palette, RLE, compression and access workload.

##### 3.3.5.7. Implement same-width mixed-format direct indexing

Shared stride, packed local descriptor tags only; RGB/BGR and RGBA/CMYK maintain distinct contexts; no per-element offset.


##### 3.3.5.8. Implement general mixed-width block and microblock checkpoint lookup

B=256/M=32 candidate; bound at most 31 width lookups, use checked wider checkpoint for custom widths, explicit fast-path/scalar equivalence.


##### 3.3.5.9. Implement arbitrary format cardinality and local dictionary selection

Support all formats and >256 distinct contexts using checked tag width or per-block dictionary; never truncate global IDs; count overhead.


##### 3.3.5.10. Evaluate weighted width rank, compact local offsets and vectorized prefix sums

Compare popcount/rank and bounded LUT alternatives; no unbounded lookup tables, no unsupported O(1) claim for arbitrary K; retain fallback.


##### 3.3.5.11. Implement bounded block-level mutation and compact arena lifecycle

Width changes rebuild affected block; preserve retained views and exact order. Distinguish amortized append, positional edits and lookup complexity.


##### 3.3.5.12. Verify all memory transforms preserve exact original bytes and descriptor identity

No quantization, normalization, hidden channel loss, approximate dedup or wire layout change. Verify full equality on palette hash collisions.


#### 3.3.6. Provide explicit loss-aware conversion and typed equality

Preserve original COLOR representation; conversion on demand, never automatic expansion.

##### 3.3.6.1. Implement safe integer channel extraction, packing and exact expansion

Verify round trip of supported packed values; no unsafe unaligned load.

##### 3.3.6.2. Implement explicit rounding and gamut/alpha policy

RGB888 to RGB565 may lose precision; alpha drop and premultiplication require explicit policy.

##### 3.3.6.3. Implement color-space transforms and optional ICC provider interface

CMYK requires known profile or explicit approximation; core remains usable without optional provider.

##### 3.3.6.4. Define and implement typed canonical equality/hash and comparison

Include format and stable color context; separate numeric bit pattern and perceptual comparison; review MAP/SET key rules.

##### 3.3.6.5. Expose typed constructors, conversion reports and optional application adapters

Raw bytes alone do not identify format; Qt/GPU adapters outside mandatory core.

#### 3.3.7. Validate COLOR independently and measure memory/performance

No completed claims until code, exact independent fixtures, compatibility evidence and benchmarks exist.

##### 3.3.7.1. Create independent exact wire fixtures for all approved formats

RGB black, RGB565 red, same bytes RGBA vs CMYK, null/missing, high precision and malformed formats.

##### 3.3.7.2. Verify existing and new reader/writer compatibility

Unknown required feature, unknown optional envelope, legacy 1.0/1.1 behavior; schema/registry/transform round trips.

##### 3.3.7.3. Test malformed packed, mixed, palette and nullable collections

Count/stride overflow, invalid tag/rank/checkpoint/padding/index and budget exhaustion.

##### 3.3.7.4. Test lifecycle, concurrent reads and mutation failures

Retained views, zero-copy/fallback, cancellation, allocation limits and rollback.

##### 3.3.7.5. Benchmark 1M/10M/100M colors under representative distributions

Raw payload vs total allocation/RSS; sequential/random/convert/mutate, AoS/SoA/tag/palette/runs/optional codec and scalar/SIMD.

##### 3.3.7.6. Record reviewed conformance and update supported capability matrix

Pin core/spec/corpus, document no assumptions about public v0.1.0 gate; feature remains open until evidence.


##### 3.3.7.7. Benchmark millions per format and arbitrary mixed format cardinality

23M example: 108 MB samples, 14.375 MB 5-bit tags, ~2.156 MB checkpoints; report actual memory including capacity, descriptors, scratch and p50/p95/p99 public access.


##### 3.3.7.8. Test ordinary API and wire serialization independent of memory mode

Compare exact format and raw bytes under AoS/SoA/packed mixed/pool/palette and mapping; same existing DDM framing; no private RAM metadata persisted.


#### 3.3.8. Transparent generic value access and RAM-only optimization

COLOR uses the ordinary DDM field, element, nested_field, record_field, traversal and write/mutation API; no mandatory getColor, caller format argument or memory layout choice. See COLOR-DESIGN.md section 4.6.

##### 3.3.8.1. Integrate COLOR descriptor and exact byte view with generic FieldValue/value access

Add typed convenience as_color only after generic type resolution; preserve existing missing/null/result and ownership contracts.

##### 3.3.8.2. Integrate common field lookup and indexed collection access

Reuse shared field ID/name indexing when available; O(1)-in-N target for array/handle lookup, expected hash lookup not worst-case constant; path depth and IO separate.

##### 3.3.8.3. Keep RAM metadata private and preserve selected existing wire profile

Writer reconstructs original format and samples using unchanged LEN slot convention; never persist local tags, arena checkpoints or RAM palette as accidental wire layout.

##### 3.3.8.4. Provide ownership-safe lazy views and no allocation per stored color

Borrow validated spans and hold shared backing at collection level; temporary view only on access; exact lifetime and copy-on-write contracts.

##### 3.3.8.5. Integrate transparent lossless memory planner and generic operations

Choose fixed stride, blocked arena, optional palette or pool without caller involvement; enforce retained and scratch budget and benchmark actual public access.

#### 3.3.9. Expand COLOR format registry and bit-exact semantic contracts

See COLOR-DESIGN.md §7.1–7.2; additional format families are candidates, not assigned IDs.

##### 3.3.9.1. Review gray-alpha, channel permutations and packed/high-precision formats

Explicit fixed extent, component order, padding/bit rules; HDR RGB9E5/R11G11B10 and Float64 candidates.

##### 3.3.9.2. Review print, perceptual, cylindrical, tristimulus and video formats

Define model/range/reference context; no subsampled image block as scalar COLOR.

##### 3.3.9.3. Define one immutable descriptor table and generated dispatch metadata

Stable ID/version, width, components, sample kind, byte/bit ordering, alpha and color context; no numeric collisions or reused IDs.

##### 3.3.9.4. Verify context representation through approved existing metadata

Reject unsupported custom/ICC/context combinations rather than adding physical fields or losing identity.

##### 3.3.9.5. Separate structural, descriptor-semantic and application validation

Accepted padding, signed zero, nonfinite/NaN bits, out-of-gamut and transparent hidden color are never silently normalized.

##### 3.3.9.6. Implement exact identity and explicit typed channel access contract

Raw bits, typed sample and normalized access distinct; exact equality not perceptual equality; conversion report and explicit loss policy.

#### 3.3.10. Implement private adaptive memory planner and optimized block access

See COLOR-DESIGN.md §7.3–7.4. Wire storage unaffected. Candidate modes require independent correctness and cost evidence.

##### 3.3.10.1. Implement homogeneous blocks and shared fixed-width descriptor fast paths

Zero per-value tags when one descriptor; same-width mixed tags preserve original formats.

##### 3.3.10.2. Implement dominant-descriptor exceptions and bounded rank access

Default descriptor, exception bitmap/dense tags; use only when exact and beneficial.

##### 3.3.10.3. Evaluate global/local tag dictionaries and width-class rank indexes

Count directory/mapping/descriptor overhead; retain exact semantic identity and support high K.

##### 3.3.10.4. Evaluate compact direct-offset and bounded prefix/LUT acceleration

Safe tail extraction, checked bit widths, bounded table sizes, optional SIMD and scalar equivalence.

##### 3.3.10.5. Implement memory accounting and deterministic planner policy

Include capacity, scratch, directory, tags, ownership, descriptor/profile and nullable planes; checked budgets and safe fallback.

##### 3.3.10.6. Implement exact palette/constant/run access policy and bounded cache

No approximate dedup; bounded random lookup or explicit complexity; no permanent duplicate arrays.

##### 3.3.10.7. Measure block/microblock and storage-mode crossover points

Benchmark latency/bytes under high cardinality, locally homogeneous, skewed and alternating input; no fixed universal performance claim.

#### 3.3.11. Integrate transparent loading, lifecycle and reproducible performance gates

See COLOR-DESIGN.md §7.5–7.6; unchanged generic DDM API and wire grammar.

##### 3.3.11.1. Implement streamed bounded block builder and zero-copy eligibility

No temporary heap object per color; preserve source lifetimes and account peak source/decoded memory.

##### 3.3.11.2. Integrate ordinary field/element API, visitor and serializer across all RAM modes

Return exact format/context/bytes and normal optional/error behavior; no mandatory special caller API.

##### 3.3.11.3. Implement bounded copy-on-write mutation and compaction

Same-width descriptor changes and width-changing block replacement; rollback and snapshot lifetime.

##### 3.3.11.4. Test exact selector/extent dispatch across parser, skip, writer and reencoder

LENGTH_WIDTH 1/2/3/5/8, selector different from byte count, exact zeros, legacy and unsupported negotiation.

##### 3.3.11.5. Fuzz exact identity, mixed format indexes, budget and ownership boundaries

Independent reference sequence; high K, custom widths, bit patterns, missing/null, hash collisions, cancellation and retained views.

##### 3.3.11.6. Record reproducible memory and latency benchmarks through public API

1M/10M/100M and millions per format; retained/peak/scratch/RSS, p50/p95/p99, load/save, edits, x86-64/AArch64 and scalar/SIMD where available.


### 3.4. UUID (candidate 0x0B) — fixed-width identity

Owner-approved logical type direction; exact allocation and wire activation remain pending. [UUID-DESIGN.md](docs/UUID-DESIGN.md), WD-037–039. Fixed 16 RFC octets, LEN=16, private packed RAM and ordinary API.

#### 3.4.1. Approve UUID logical identity and interoperable wire contract

WD-037: candidate 0x0B; exactly 16 bytes in RFC octet order; unchanged true LEN and existing version negotiation.

##### 3.4.1.1. Review candidate Type ID and feature/version activation

Confirm reserved code, no existing format/profile collision, legacy rejection before unsupported parse.

##### 3.4.1.2. Define exact 16-byte scalar and context dispatch

Ordinary LEN=16, dynamic outer length includes type prefix, fixed schema/packed stride, reject all other widths.

##### 3.4.1.3. Define RFC octet order and explicit GUID adapter

No UINT-style little-endian reversal; Microsoft mixed-endian conversion only explicit.

##### 3.4.1.4. Define variant/version, Nil/Max and unknown layout policy

Preserve every accepted byte; strict validation separate from storage; no Nil/null conflation.

#### 3.4.2. Implement generic UUID API and exact identity operations

Ordinary field/element API; fixed raw bytes and RFC semantics; no auto reference resolution.

##### 3.4.2.1. Implement UuidView and fixed owning UUID value

Bounded view/ownership, version/variant and nil/max inspection, generic access.

##### 3.4.2.2. Implement strict canonical text and explicit representation adapters

ASCII hex-dash parser/formatter, optional URN/GUID/bytes adapter; malformed rejection.

##### 3.4.2.3. Implement exact equality, lexicographic ordering and hashing

All 16 bytes plus type; map/set keys and canonical identity; no implicit coercion.

##### 3.4.2.4. Integrate UUID schema, registry identity, index and delta adapters

Explicit mapping, no auto uniqueness/auth or replacing local ID widths; version/nonnil constraints optional.

##### 3.4.2.5. Implement checked version-specific inspection

Timestamp extraction only for applicable variant/version; no privacy-sensitive automatic logging.

#### 3.4.3. Implement optional safe UUID generation

WD-038: core storage independent from providers. Generation explicit; review v4/v7 first.

##### 3.4.3.1. Implement v4 generation with secure entropy provider

No predictable fallback; correct variant/version bits; provider-disabled errors.

##### 3.4.3.2. Implement v7 generation with clock and monotonicity policy

Checked timestamp, counter/entropy, same-ms bursts, rollback and exhaustion; no global uniqueness claim.

##### 3.4.3.3. Review interoperable legacy and name-based generation

v3/v5 for compatibility, v1/v6 privacy, v2/v8 explicit scope; not security tokens.

##### 3.4.3.4. Test injectable clock/entropy, concurrent generation and failure

Deterministic test providers only, no implicit generation on read.

#### 3.4.4. Implement lossless packed UUID memory independent of wire

WD-039: default 16*N raw payload, no per-element version tags, pointer, padding or object.

##### 3.4.4.1. Implement fixed-stride UUID array and retained/mapped view

Checked stride, O(1) index, no additional per-element type/version metadata.

##### 3.4.4.2. Implement optional exact dictionary, constant and run modes

Full identity collision check, bounded lookup, compare metadata and scratch.

##### 3.4.4.3. Evaluate common-prefix and constant-bit block elision

Restore exact bytes; mixed variants supported; v4 122-bit candidate and v7 prefix only after verification.

##### 3.4.4.4. Implement bounded mutation and planner integration

Copy-on-write blocks, null/missing planes, measured cost and raw fallback; private RAM state never serialized.

#### 3.4.5. Verify UUID conformance and performance

Spec review and independent vectors required; no completed claim from documentation.

##### 3.4.5.1. Publish independent RFC sample and malformed wire fixtures

Lengths, widths, version/variant, nil/max, exact order, dynamic/nested/schema/packed and legacy compatibility.

##### 3.4.5.2. Test text/GUID, identity/hash and generic serialization integration

Exact byte preservation, duplicate keys, width migration, provider-independent read.

##### 3.4.5.3. Fuzz packed modes, views, budget and mutation

Exact oracle, high cardinality, collision, prefix/bit restoration, lifetime.

##### 3.4.5.4. Benchmark 1M/10M/100M mixed UUIDs through public API

Raw versus text/prefix/palette, peak and retained memory, load/save and random access.


### 3.5. GRADIENT (candidate 0x0C) — exact ordered color ramps

Owner-approved logical type direction; exact allocation/grammar pending. [GRADIENT-DESIGN.md](docs/GRADIENT-DESIGN.md), WD-040–043. Actual LEN, candidate existing typed tuple/list payload, exact COLOR and numeric stop identities, private RAM arenas.

#### 3.5.1. Approve one GRADIENT logical type and unchanged wire framing

WD-040: candidate 0x0C; real LEN bounds variable payload. Reuse typed tuple/list grammar, no new outer fields.

##### 3.5.1.1. Review candidate Type ID and feature/version negotiation

Check reserved basic type code, COLOR dependency, legacy reject, opaque bounded preservation.

##### 3.5.1.2. Review exact versioned eight-item GRADIENT tuple-body grammar

Revision, kind, spread, coordinate mode, interpolation tuple, geometry tuple, stops list and hints list.

##### 3.5.1.3. Define nested COLOR and numeric extent resolution

Only COLOR child LEN is format selector; all enclosing and other lengths actual. Preserve raw typed positions and bytes.

##### 3.5.1.4. Review existing dynamic, fixed/variable schema, packed and offset contexts

No extra per-value fields or new physical profile; fixed extent only when provable.

##### 3.5.1.5. Integrate writer, reader, skip, validation and recursive width migration

Bound exact payload and reencode all width-dependent lengths/selectors; no speculative v1.1 behavior.

#### 3.5.2. Define gradient geometry, modes and exact ordered stops

WD-041: separate geometry from ramp, explicit coordinate/spread and stable stop order.

##### 3.5.2.1. Define RAMP, LINEAR, RADIAL and CONIC candidate geometry

Exact counts and types, coordinate/angle convention, context, finite radius and degeneracies.

##### 3.5.2.2. Define PAD, REPEAT and REFLECT domain semantics

First/last stop range, negative parameters, wrap, reflection and zero-span policy.

##### 3.5.2.3. Define exact position and hard-edge semantics

Finite INT/UINT/DECIMAL/FLOAT, exact numeric comparison, ordered duplicates, right-continuous boundary.

##### 3.5.2.4. Define explicit interpolation and midpoint hints

Space, alpha, hue, curve, ordered one-per-positive-segment hints; unsupported evaluation fails.

##### 3.5.2.5. Review further geometry/curve revisions without inventing logical types

Elliptical/affine, mesh/procedural out of baseline, explicit context and no auto execution.

#### 3.5.3. Provide explicit gradient evaluation and generic value API

WD-042: derived output only; no automatic conversion or rendering, no mandatory special retrieval.

##### 3.5.3.1. Implement GradientView and generic stop/ramp/geometry access

Ordinary field/element, typed convenience, retained backing and error contracts.

##### 3.5.3.2. Implement ordered interval lookup and analytical ramp sampling

O(log S) segment search, exact endpoint and duplicate handling; sequential and proven uniform fast paths.

##### 3.5.3.3. Implement color-space, hue and alpha interpolation via COLOR engine

Explicit output format/context and rounding/gamut/alpha policy; original stops unchanged.

##### 3.5.3.4. Implement spatial sampling with explicit transform/context

Linear projection, reviewed radial root choice, conic seam; unsupported/degenerate behavior explicit.

##### 3.5.3.5. Define typed equality/hash and canonical identity boundary

Ordered raw identity vs logical/perceptual comparison, key support gated; no approximate dedup.

##### 3.5.3.6. Provide optional Qt/CSS/GPU adapters and diagnostics

No mandatory GUI dependencies, no silent unsupported conversion; report precision/context limitations.

#### 3.5.4. Implement compact gradient and shared ramp memory engine

WD-043: flat packed stop and hint arenas, general numeric positions and COLOR engine, RAM only.

##### 3.5.4.1. Implement fixed-stop-count direct indexing and variable stop range directory

CSR-like checked offsets or derived stride, O(1)-in-N/S indexed stop access, preserve presence.

##### 3.5.4.2. Integrate shared COLOR arena across mixed gradient stops

Original format/context/all bytes; all format cardinalities; no per-stop heap.

##### 3.5.4.3. Integrate exact typed packed position and geometry arenas

Preserve numeric raw encoding/precision; no Float64/DECIMAL demotion.

##### 3.5.4.4. Implement exact ramp, full-gradient and position-pattern interning

Verify full equality on collisions; shared immutable entries, no visual equality.

##### 3.5.4.5. Implement compact mode/descriptor dictionaries and adaptive planner

Shared geometry/context, local exceptions, capacity and scratch budget, deterministic raw fallback.

##### 3.5.4.6. Implement bounded lazy/mapped access and derived sample cache

Explicit approximate cache only, no authoritative resampling or persisted cache; eviction budget.

##### 3.5.4.7. Implement block-level mutation and snapshot-safe copy-on-write

Edits to shared ramp isolate other gradients; exact logical order, rollback, no full collection copy where avoidable.

#### 3.5.5. Verify independent gradient wire and evaluation conformance

Distinct structural and rendering/evaluation evidence; no performance claims until measured.

##### 3.5.5.1. Publish independent positive and malformed wire vectors

All initial kinds, mixed COLOR selectors, numeric precision, widths, counts, malformed nesting and legacy activation.

##### 3.5.5.2. Test evaluation endpoints, hard stops, spread, hints and geometry

Analytical independent samples, alpha/hue/space, degenerate and unsupported cases, explicit tolerances.

##### 3.5.5.3. Fuzz exact packed arenas, ranges, palettes, hints and lifetime

Independent raw identity oracle, budget, mixed cardinality, concurrent views and mutations.

##### 3.5.5.4. Test generic API, reencoder, canonicalization and save/reopen

Exact source values across all memory modes, no private RAM metadata on wire.

##### 3.5.5.5. Benchmark 1M/10M gradients and millions of mixed stops

Fixed/variable counts, repeated/random ramps, peak/retained memory, p50/p95/p99 indexed and sample access, load/save and edits.


## 4. Registries, schemas and object identity

### 4.1. Field and type registries

**Implementation/evidence surface:** include/ddm/document.hpp; writer.hpp; src/document.cpp; src/writer.cpp; src/list_registry.hpp.

#### 4.1.1. Persist document-local field ID, name and type declarations

Unique within scope; validate UTF-8 names; field bodies use ID|LEN|VALUE without repeated TYPE.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.1.2. Enumerate, atomically declare and rename fields

Renames preserve numeric identity and existing payloads.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.1.3. Carry required registry for list-root nested records

Nested-only definitions are legal where supported by versioned grammar.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.1.4. Persist namespaced scalar and compound custom type definitions

Protect built-in allocations; local ID is not global identity.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.1.5. Implement hierarchical file/section/schema/nested registry lookup

Define deterministic precedence, shadowing, collision and import rules; never infer registry from neighboring data.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 4.1.5.1. Persist document and section scope linkage

Resolve parent identity and lifetime explicitly; prevent unknown scope fallback.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 4.1.5.2. Persist schema and nested-record scope linkage

Scope resolution follows declared context; repeated numeric field IDs may represent different fields.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 4.1.5.3. Implement explicit overrides and inheritance cycle rejection

Define precedence, local declarations, shadowing and collision checks; test ambiguous imports.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

###### 4.1.5.3.1. Validate override precedence

Explicit local override only when allowed; reject incompatible type.

###### 4.1.5.3.2. Detect inheritance cycles

Bound graph walk; report scope and offending edge.

##### 4.1.5.4. Expose context-sensitive registry lookup API

Return stable identity and resolved type, not guessed type.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 4.1.6. Persist registry identity and revision plus aliases and retired IDs

Prevent identity reuse from silently changing old records; support explicit mapping and stable names.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 4.1.6.1. Persist stable field and type identities across local ID assignments

Namespace, stable ID, revision, name and base representation are distinct from local allocation.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 4.1.6.2. Persist retired identities and reject reuse

Retired field/type IDs cannot acquire new meaning; support remove-unused only when safe.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 4.1.6.3. Define alias and rename migration

Aliases map to existing stable identity; validate duplicate names and cycles.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 4.1.7. Expose validated registry enumeration and editing for all registry kinds

Distinguish unknown optional definitions from required ones; preserve opaque data during mutation.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 4.1.7.1. Add controlled scope creation, retirement and removal APIs
Evaluate create_scope, retire_field and remove_unused_field. Check live references, record local or independent test evidence and keep the parent open until all siblings are verified.

###### 4.1.7.1.1. Remove unused local field declarations
Verify complete source and candidate documents, preserving live IDs, body bytes and supported registry metadata.

##### 4.1.7.2. Add type/schema declaration and registry merge APIs
Check identities and remap collisions explicitly. Commit declarations and values atomically. Record test evidence and keep the parent open until all siblings are complete.

###### 4.1.7.2.1. Declare local types and fields atomically
Verify registry identity and revision, type uniqueness and complete StandardDDM 1.1 field roots before and after additions.

###### 4.1.7.2.2. Merge local scalar type registries
Check explicit ID mappings and scalar identities and verify selected field imports atomically.

##### 4.1.7.3. Preserve opaque optional metadata and validate required declarations
Reject a rewrite that cannot preserve unknown semantics.
**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

#### 4.1.8. Add registry-level negative and versioned compatibility fixtures

Conflicting definitions, duplicate IDs, unknown required types, zero-use declarations, stale revisions and invalid alias cycles.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 4.2. Schema catalog and constraints

**Implementation/evidence surface:** include/ddm/schema.hpp; src/schema.cpp; src/schema_catalog.cpp; tests/document.cpp.

#### 4.2.1. Separate logical schema revision and physical layout identity

File catalog persists independent IDs/revisions for zero-record descriptors.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.2.2. Enforce required, nullable, type, length, item-count and exact numeric constraints in selected records

Check raw and resolved values distinctly.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.2.3. Migrate compatible records and compound framing by field ID

Preserve absence, explicit NULL and empty values; migrate defaults across metadata widths.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.2.4. Persist full constraint and width-policy metadata

Required/optional, nullable, defaults, allowed types, ranges, lengths, item counts, nested schema refs, encoding and capacity policy.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 4.2.4.1. Persist logical constraints and default values

Nested schema, element constraints, uniqueness, string code-point length and default compatibility; define byte vs logical length.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 4.2.4.2. Persist width and encoding policies

Separate physical layout policy from logical field type; record policy version.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 4.2.4.3. Support deterministic bounded cross-field constraints

No arbitrary executable/runtime constraints in Core; define supported rule syntax and failure path.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 4.2.4.4. Version and validate migration metadata

Reject unknown required constraint rather than silently relaxing validation.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 4.2.5. Support stable field identity across schema and registry evolution

Define add/remove/rename, retirement, widening, default changes and incompatible type changes without silently rewriting historical semantics.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.2.6. Support multiple physical layouts per logical schema in one document

Reader selects by layout ID/revision; validate references and mixed record batches.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.2.7. Implement transactional schema migration with dry-run report

Plan mapping, widths, references, defaults, loss/unsupported cases; validate new output and preserve source on failure.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 4.2.7.1. Plan source/target schema and identity mapping
Report added/removed/renamed fields, defaults, required constraints and raw-vs-resolved semantics. Name and alias mapping remains open.

###### 4.2.7.1.1. Compare stable field IDs and physical shapes
[DDM-05 evidence](docs/SCHEMA-MIGRATION.md) covers the standalone catalog path in tests/schema_migration.cpp.

##### 4.2.7.2. Plan logical and physical conversions independently
Decode old nested context then encode new context for RECORD/LIST/MAP/SET/DECIMAL/REFERENCE; never copy context-dependent raw bytes blindly. Registry and container identity remapping remains open.

###### 4.2.7.2.1. Reframe supported built-in values and defaults
[DDM-05 evidence](docs/SCHEMA-MIGRATION.md) covers the standalone catalog path in tests/schema_migration.cpp.

##### 4.2.7.3. Report rewrite scope, cost and data-loss risk

Dry-run must not modify file; lossless is default; unsupported conversions fail.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 4.2.7.4. Stage, verify and publish migration

Revalidate constraints, stable identity and semantic equality; preserve old document on failure.

[DDM-05](docs/SCHEMA-MIGRATION.md) verifies the reopened descriptor, raw and resolved records and caller rules before create-only publication through DDM-04. See src/schema_migration.cpp and tests/schema_migration.cpp.


#### 4.2.8. Add independent migration and catalog vectors for incompatible and compatible revisions
Test absent vs default vs explicit NULL, unknown constraints, nested registry remap and zero-row descriptors. Nested registry remapping remains open.

##### 4.2.8.1. Check literal schema revisions and catalog entries
[DDM-05 evidence](docs/SCHEMA-MIGRATION.md) covers the standalone catalog path in tests/schema_migration.cpp.

### 4.3. Objects, references and portable identity

**Implementation/evidence surface:** src/document.cpp; src/profile_writer.cpp; include/ddm/document.hpp.

#### 4.3.1. Resolve immediate-container section-root references

Use REF_WIDTH ID, not native pointer or physical offset; validate without recursively chasing cycles.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.3.2. Stage parent-scoped children and validate finished container

Allow valid child references only in enclosing context.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.3.3. Define stable object identity separate from location

Scope plus stable object ID/revision or generation; reserve retirement and collision rules before wire allocation.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.3.4. Implement document, section, page/slot and nested object resolution

Reference resolution must survive relocation, width upgrade and conversion; distinguish local and external identities.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 4.3.4.1. Define and resolve SECTION_ROOT/OBJECT targets

Stable namespace and object generation; immediate container references remain compatible.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 4.3.4.2. Define FIELD/RECORD/COLLECTION_ITEM target paths

Resolve through registry/schema and stable identity where possible; reject stale indexes.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 4.3.4.3. Define cross-container reference framing

Container identity, object identity, required version and optional digest; explicit resolver policy.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 4.3.4.4. Define external resource targets and trust boundaries

No automatic filesystem/network resolution; validate length and content identity if caller opts in.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 4.3.5. Define dangling, invalid, duplicate and cyclic references independently
Validation checks identity without traversal; traversal uses visited set and explicit budget. General object identity remains open.

##### 4.3.5.1. Validate section-root edges and traverse cycles under limits
[DDM-06 evidence](docs/CONTAINER-EXTRACTION.md) covers src/document.cpp, src/extraction.cpp and tests/extraction.cpp.

#### 4.3.6. Support reference graph enumeration, remapping and relocation tables

Reject deletes of live required targets unless explicit consistent rewrite; no hidden offset-based fallback.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 4.3.6.1. Create relocation plan with old/new extents and identity
Record affected references, widths and authenticated metadata updates before writes. Authenticated relocation remains open.

###### 4.3.6.1.1. Plan unchanged-ID section extents for subset exports
[DDM-06 evidence](docs/CONTAINER-EXTRACTION.md) covers src/document.cpp, src/extraction.cpp and tests/extraction.cpp.

##### 4.3.6.2. Implement collision-safe container merging
Remap section and object ID conflicts and all affected references. Reject opaque data that cannot safely be remapped. General object remapping remains open.

###### 4.3.6.2.1. Merge immediate section IDs and rewrite incoming StandardDDM field references
[DDM-07 evidence](docs/CONTAINER-MERGE.md) covers src/merge.cpp, src/reencode.hpp, src/writer.cpp and tests/merge.cpp.

##### 4.3.6.3. Implement dependency-aware extraction
Carry required registries, schemas and referenced objects; reject unresolved dependencies. Inherited and external dependencies remain open.

###### 4.3.6.3.1. Extract immediate section dependencies with local declarations
[DDM-06 evidence](docs/CONTAINER-EXTRACTION.md) covers src/document.cpp, src/extraction.cpp and tests/extraction.cpp.

##### 4.3.6.4. Handle authenticated relocation
Verify authenticated placement changes and require fresh encryption when authenticated metadata changes. Reject unsupported rewrites.

###### 4.3.6.4.1. Relocate verified 1.1 envelopes with unchanged identity in extraction and disjoint merge
[DDM-08 evidence](docs/AUTHENTICATED-RELOCATION.md) covers src/extraction.cpp, src/merge.cpp and tests/relocation.cpp.


#### 4.3.7. Define explicit external resource resolver contract

No implicit network/file access from untrusted data; caller opt-in, allowlist, bounded resolution and identity verification.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 4.3.8. Test movement, reference cycles, dangling targets, generation reuse and cross-container conversion

Use independent byte vectors and mutation fault tests.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.


## 5. Shared encodings and storage

### 5.1. Reusable encodings and descriptors

**Implementation/evidence surface:** src/profile_writer.cpp; src/compression.cpp; ddm-spec/FORMAT-1.1.md.

#### 5.1.1. Support existing fixed, inline, adaptive and offset-indexed layouts

Reuse declared shared type, width and bounded count.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 5.1.2. Support existing RLE, dictionary and machine-width UINT bit packing

Retain existing codec IDs, exact decoding and invalid-index checks.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 5.1.3. Define shared encoding registry and capability descriptors

Each encoding declares admissible types, count, framing, parameters, canonical restrictions and transform order.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [DDM-51 registry checks](docs/ENCODING-REGISTRY.md).

#### 5.1.4. Implement width tables and prefix checkpoints

Per-value widths must be bounded and their sum exact; random access cannot require unbounded scanning.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [DDM-50 width table checks](docs/WIDTH-TABLES.md).

#### 5.1.5. Implement signed and arbitrary-precision bit packing

Specify signed mapping, bit order, zero width, padding and non-native widths; checked reconstruction for values beyond 64 bits.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 5.1.5.1. Implement explicit unsigned arbitrary-width bitpack writer and reader

Handle 1/3/5/9/17/33-byte magnitudes and 129-bit elements with byte/limb operations, not native shifts.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-30 unsigned binary checks](docs/UINT-BIT-PACKING.md).

###### 5.1.5.1.1. Implement arbitrary-width extraction

Byte or limb bit cursor reads 129-bit values with checked bit offsets.

###### 5.1.5.1.2. Implement arbitrary-width emission

Compute output bits/bytes with checked multiplication and padding.

###### 5.1.5.1.3. Test non-native widths independently

Use 9-, 17- and 33-byte magnitude examples and exact expected bytes.

##### 5.1.5.2. Specify and implement signed packing transform

Evaluate two's complement fixed bits, ZigZag and FOR for [-129,-1,0,1,128]; agree on signed bit grammar first.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 5.1.5.3. Implement optional presence/validity for packed values

[0,NULL,0,1] must not become four numbers; define filler and valid bit checks.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-31 optional UINT checks](docs/OPTIONAL-UINT-BITS.md).

##### 5.1.5.4. Test zero-width, padding, final partial byte and overflow

Compare arbitrary-width scalar oracle and independent exact bytes.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-30 unsigned binary checks](docs/UINT-BIT-PACKING.md).


#### 5.1.6. Implement frame-of-reference and delta encodings

Exact base + residual arithmetic, overflow safety, restart blocks and signed/unsigned policy.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 5.1.6.1. Implement FOR base and residual encoding

Example base 1000000, residuals 0,1,5,9; both may exceed native width.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-32 integer frame checks](docs/INTEGER-FRAMES.md).

##### 5.1.6.2. Implement signed first-order delta with restart points

[100,102,105,109] -> base 100, deltas 2,3,4; support negative differences without loss.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-33 delta checks](docs/INTEGER-DELTAS.md).

##### 5.1.6.3. Implement delta-of-delta encoding

Base 100, first delta 2, second differences 1,1; version parameters and validate reconstruction.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-34 checks](docs/SECOND-DELTAS.md).

##### 5.1.6.4. Implement random lookup checkpoints and bound reconstruction work

Compare each index against sequential logical oracle.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-33 bounded replay checks](docs/INTEGER-DELTAS.md).


#### 5.1.7. Support dictionary, RLE, bitpack, delta and compression composition

Explicit ordered pipeline, compatibility matrix, bounded intermediate output and deterministic decoding; unknown required stage rejects.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 5.1.7.1. Define reusable encoding descriptor and supported-operation matrix

ID, version, parameters, element count, stored/logical length, required context; encode/decode/validate/estimate/get/iterate.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-37 checks](docs/ENCODING-DESCRIPTORS.md).

##### 5.1.7.2. Specify and implement ZigZag and VARINT where applicable

Numeric/metadata transformation not a profile; version rules, bounds and canonicality.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-35 checks](docs/VARINT.md).

##### 5.1.7.3. Specify and implement prefix and front coding where applicable

Restart points, prefix length and dictionary/context validation.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-36 checks](docs/PREFIX-CODING.md).

##### 5.1.7.4. Specify SMALL_INLINE, sparse and tiled encoding descriptors

Separate physical layout from logical meaning; share algorithms across profiles where justified.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-38 checks](docs/PHYSICAL-LAYOUTS.md).

##### 5.1.7.5. Implement ordered composition

Example UINT -> FOR -> bitpack -> Zstd -> AES-GCM; inverse authenticates before decompression and exact reconstruction.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-39 checks](docs/ORDERED-PIPELINE.md).

##### 5.1.7.6. Compose native dictionary and RLE stages

Validate dictionary references and run totals under explicit limits. Verify exact reconstruction through the ordered pipeline with independent positive and negative controls. See [DDM-40 checks](docs/REPETITION-STAGES.md).

#### 5.1.8. Implement fixed capacity, overflow references, chunked and small-value optimization as reusable policies

Define markers, actual length, zero fill and relocation; validate target extent and prevent overlap.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [DDM-41 checks](docs/CAPACITY-POLICIES.md).

#### 5.1.9. Benchmark all encodings on representative distributions
Count all metadata, index and transform costs; verify logical equality and random access against sequential oracle. **Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
##### 5.1.9.1. Measure ordered pipelines across distributions
Include every revision 1 start and wrapper combination, retained metadata and full-block lookup costs. See [DDM-42 evidence](docs/PIPELINE-BENCHMARK.md).
##### 5.1.9.2. Measure capacity table placement and relocation
Compare fixed, whole and chunked policies including unused space, native records and checked accesses. See [DDM-43 evidence](docs/CAPACITY-BENCHMARK.md).
##### 5.1.9.3. Measure prefix and front coding across restart intervals
Account for suffixes, native metadata, scratch and replay costs. See [DDM-44 evidence](docs/PREFIX-BENCHMARK.md).
##### 5.1.9.4. Measure VARINT and ZigZag access costs
Compare encoded lengths and offset storage against bounded scan work. See [DDM-45 evidence](docs/VARINT-BENCHMARK.md).
##### 5.1.9.5. Measure first and second differences across restart intervals
Verify packed streams and account for checkpoint costs and bounded replay. See [DDM-46 evidence](docs/DELTA-BENCHMARK.md).
##### 5.1.9.6. Measure direct and masked packing and integer frames
Verify masks, bases and packed bytes and count retained controls. See [DDM-47 evidence](docs/BITS-BENCHMARK.md).
##### 5.1.9.7. Measure serialized Standard and Packed sequence layouts
Verify whole files and count value, index and framing bytes. See [DDM-48 evidence](docs/SEQUENCE-BENCHMARK.md).
##### 5.1.9.8. Measure inline, sparse and tiled access
Check every range and retained metadata cost. See [physical and combined evidence](docs/PHYSICAL-BENCHMARK.md).
### 5.2. Storage abstraction and mutation planning
**Implementation/evidence surface:** include/ddm/storage.hpp; src/storage.cpp; src/stream_io.hpp; src/reencode.hpp. See [storage audit](docs/STORAGE-RECOVERY.md).
#### 5.2.1. Share checked stream transfers in parser, Blob and staged delta paths
Handle partial I/O and validate output before publish in observed paths.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
#### 5.2.2. Unify memory, file, mmap, stream and bounded section Source/Sink interfaces
Expose length/seek capabilities and ownership; no assumption that all streams are seekable.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
##### 5.2.2.1. Implement common memory and bounded section source contracts
Fast paths retain spans and lifetime; subsource extent is absolute/bounded.
**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-52 memory source evidence](docs/MEMORY-SOURCE.md).
##### 5.2.2.2. Implement file and mapped random-access sources
Checked read_at, length and platform fallback; no mandatory whole-file allocation.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-53 file source evidence](docs/FILE-SOURCE.md).

##### 5.2.2.3. Implement seekable and nonseekable stream source and sink

Expose capabilities, exact transfer and short I/O; avoid needless virtual dispatch/heap allocation.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-54 stream evidence](docs/STREAM-ADAPTERS.md).

##### 5.2.2.4. Integrate reader/writer, lazy, blob, delta and transforms incrementally

Keep public behavior and benchmark fast paths before/after migration.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-55 integration and measurements](docs/STORAGE-INTEGRATION.md).


#### 5.2.3. Implement plan-stage-validate-publish mutation transaction

Preflight logical constraints, metadata widths and budget; stage replacement, validate, commit atomically, or leave source intact.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [DDM-56 field transaction evidence](docs/FIELD-TRANSACTION.md).

#### 5.2.4. Implement explicit growth policies REJECT/WIDEN/RELOCATE/OVERFLOW

Names are design labels until spec defines values; select per schema/layout and record why a policy was applied.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [growth policy evidence](docs/SEGMENT-PUBLICATION.md).

##### 5.2.4.1. Define STRICT/REJECT and VALUE_GROW policy

Strict rejects without changing prior bytes; dynamic values may grow with exact updated framing.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-57 growth checks](docs/FIELD-GROWTH.md).

##### 5.2.4.2. Define BLOCK_GROW and SCHEMA_GROW policy

Widen only affected block or create new physical layout revision; old records remain readable.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-58 capacity growth](docs/SCHEMA-GROWTH.md).

##### 5.2.4.3. Define OVERFLOW_REF and RELOCATE policy

Validate marker, stable reference and extent; no native pointer.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-59 relocation checks](docs/SCHEMA-RELOCATION.md).

##### 5.2.4.4. Define NEW_SEGMENT and transactional publication policy

Versioned segment and registry context; preserve unaffected bytes and reference semantics.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-60 segment publication](docs/SEGMENT-PUBLICATION.md).


#### 5.2.5. Add stable allocation/relocation and free-space management interfaces

Detect overlaps, stale handles, fragmentation and generation reuse; preserve logical identity.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [overflow storage evidence](docs/OVERFLOW-COMPACTION.md).

##### 5.2.5.1. Implement common overflow allocation/read/replace

Bounded extents and stable IDs; reject stale handles.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-61 overflow storage](docs/OVERFLOW-STORE.md).

##### 5.2.5.2. Implement relocation/release and reference validation

Do not release live targets; enforce generation and owner context.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-62 overflow lifetime](docs/OVERFLOW-LIFETIME.md).

##### 5.2.5.3. Implement compaction and fragmentation reporting

Used, allocated, free, fragmented bytes and relocation cost; protect active readers.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete. See [DDM-63 overflow compaction](docs/OVERFLOW-COMPACTION.md).


#### 5.2.6. Implement bounded nonseekable reading and writing where layout permits

Spool only within caller limit; support incremental hashing, compression and exact byte counts.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [DDM-64 forward Blob transfers](docs/FORWARD-BLOB.md).

#### 5.2.7. Ensure atomicity under concurrent readers and writers

Use immutable published snapshots or documented lock/transaction boundaries; prevent stale writer lost updates.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [DDM-65 conditional field transactions](docs/CONDITIONAL-FIELDS.md).

#### 5.2.8. Test disk full, interrupted IO, permission failure and concurrent mutation

No partially published target; verify old readers and cleanup.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [DDM-66 recovery tests](docs/STORAGE-RECOVERY.md).


## 6. StandardDDM

### 6.1. StandardDDM (0x01) — field roots

**Implementation/evidence surface:** src/document.cpp; src/writer.cpp; tests/document.cpp; tests/inspect.py. See [field-root review](docs/VERIFIED-FIELD-PATHS.md).

#### 6.1.1. Read registered field root in wire 1.0/1.1

Field count followed by ID|LEN|VALUE; registry resolves static type; reject duplicate or unknown required field IDs.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 6.1.2. Write field roots and exact 61-byte golden example

Preserve original bytes for compatible grammar; field 2 age=20 is UINT with length 1.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 6.1.3. Read/write dynamic and opaque fields for supported 1.1 framing

Only actual runtime discriminator when needed; respect required/optional feature rules.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 6.1.4. Replace nested registered RECORD members atomically

Preserve siblings, type tags, original widths and optional envelopes.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 6.1.5. Perform explicit metadata-width conversion with nested re-encoding

Preserve field identities and known nested framing.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 6.1.6. Automate width growth when values or metadata exceed current width

Predict all dependent fields/offsets; support reject, rewrite or relocate explicitly.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 6.1.6.1. Plan LEN width transition from 255 to 256 bytes

Header and all body/nested framing must be re-encoded under new context, not just header marker.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 6.1.6.2. Plan independent ID/TYPE/REF/OFFSET growth

Verify scope-specific max and dependent references; preserve local identity.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 6.1.6.3. Validate nested RECORD/LIST/MAP/SET/TUPLE/UNION/DECIMAL/REFERENCE migration

Use old context for decode and new context for encode; preserve unknown optional bytes or reject.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

###### 6.1.6.3.1. Re-encode composite lengths and counts

RECORD/LIST/MAP/SET/TUPLE/UNION use target width context; compare logical output.

###### 6.1.6.3.2. Re-encode DECIMAL metadata and REFERENCE IDs

Respect exact coefficient/exponent and reference identity, not raw byte copy.

###### 6.1.6.3.3. Reject unknown context-dependent framing

Opaque optional bytes may be preserved only if safe; no silent reinterpretation.

##### 6.1.6.4. Add atomic auto-width mutation and failure tests

Source survives rejected width, budget, transform and IO errors.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 6.1.7. Add insert/delete/replace for nested lists, maps, sets, tuples and mixed paths

Check schema, type, uniqueness, bounds and expected value guards; no mutation via raw unchecked spans.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 6.1.7.1. Implement list append and insert

Bound ordinal/count and enforce homogeneous type; reject incompatible item or require explicit heterogeneity conversion.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 6.1.7.2. Implement list replace, erase, move and clear

Preserve order, nullability, offsets and adaptive blocks; no stale positional reference semantics.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 6.1.7.3. Implement map insert/replace/erase and set membership mutation

Use canonical key/element equality, enforce uniqueness and constraints.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 6.1.7.4. Implement tuple replacement and nested path resolution

Resolve field IDs, stable path and names unambiguously; reject invalid index or ambiguity.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 6.1.8. Add streaming field reader and writer with nested cursor
Skip untouched payload, support nonseekable sources where framing permits, no full-file materialization for large fields.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [verified paths](docs/VERIFIED-FIELD-PATHS.md).
##### 6.1.8.1. Define begin document/registry/field and finish lifecycle
Declare count and byte length before emission or plan compatible staging; incomplete state is not publishable. **Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.
##### 6.1.8.2. Implement chunked field payload write and bounded read
Avoid whole-file materialization; exact declared LEN, nested framing and skip behavior. Account for retained MAP keys and SET members. See [DDM-67 reader evidence](docs/VERIFIED-FIELD-PATHS.md).
###### 6.1.8.2.1. Stream direct StandardDDM scalar fields with known lengths
[DDM-09 evidence](docs/SCALAR-STREAMS.md) covers src/document.cpp, src/writer.cpp, src/storage.cpp and tests/scalar_stream.cpp.
###### 6.1.8.2.2. Stream scalar leaves through nested StandardDDM field paths
[DDM-11 evidence](docs/NESTED-SCALAR-STREAMS.md) covers src/document.cpp and tests/nested_stream.cpp.
###### 6.1.8.2.3. Validate every supported nested field in bounded chunks
[DDM-12 evidence](docs/NESTED-FIELD-IMPORT.md) covers src/document.cpp and tests/nested_stream.cpp.
###### 6.1.8.2.4. Stream nested trees from known-length leaves with explicit widths
[DDM-13 evidence](docs/STREAMED-TREES.md) covers src/writer.cpp and tests/nested_stream.cpp.
###### 6.1.8.2.5. Validate bounded MAP and SET identities across complete field roots
[DDM-15 evidence](docs/MAP-SET-VALIDATION.md) covers src/document.cpp, src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.2.6. Project MAP keys, values and SET members by stored position
[DDM-16 evidence](docs/MAP-SET-PATHS.md) covers src/document.cpp, include/ddm/document.hpp and tests/nested_stream.cpp.
###### 6.1.8.2.7. Stream MAP pairs and SET members with typed duplicate checks
[DDM-17 evidence](docs/STREAMED-COLLECTIONS.md) covers src/writer.cpp, src/storage.cpp, src/scalar_stream.hpp and tests/nested_stream.cpp.
###### 6.1.8.2.8. Stream FLOAT, DECIMAL, TIMESTAMP and DURATION without conversion
[DDM-18 evidence](docs/NUMERIC-STREAMS.md) covers src/scalar_stream.hpp, src/document.cpp, src/writer.cpp, src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.2.9. Preserve opaque leaves and resolve dynamic scalar fields in streams
[DDM-19 evidence](docs/OPAQUE-STREAMS.md) covers src/scalar_stream.hpp, src/document.cpp, src/writer.cpp, src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.2.10. Stream registered values using document-local identities and base framing
[DDM-20 evidence](docs/REGISTERED-STREAMS.md) covers src/document.cpp, include/ddm/document.hpp, src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.2.11. Stream newly constructed registered scalar and composite values
[DDM-21 evidence](docs/REGISTERED-TREES.md) covers src/writer.cpp, src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.2.12. Stream field trees with ordered optional envelopes and local type declarations
[DDM-22 evidence](docs/ORDERED-TREE-FEATURES.md) covers src/writer.cpp, src/storage.cpp and tests/nested_stream.cpp.
##### 6.1.8.3. Support seekable backpatch, two-pass or bounded staging
Nonseekable writer must not invent a trailer; verify output and clean temporary data. Verify typed collection uniqueness before publication. See [DDM-67 staging evidence](docs/VERIFIED-FIELD-PATHS.md).
###### 6.1.8.3.1. Verify staged scalar roots before create-only publication
[DDM-09 evidence](docs/SCALAR-STREAMS.md) covers src/document.cpp, src/writer.cpp, src/storage.cpp and tests/scalar_stream.cpp.
###### 6.1.8.3.2. Stage EOF-delimited scalar sources for forward output and verified publication
[DDM-10 evidence](docs/EOF-SCALAR-SOURCES.md) covers src/storage.cpp, src/writer.cpp and tests/scalar_stream.cpp.
###### 6.1.8.3.3. Import one encoded nested field root after verified staging
[DDM-12 evidence](docs/NESTED-FIELD-IMPORT.md) covers src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.3.4. Verify and publish newly constructed nested trees
[DDM-13 evidence](docs/STREAMED-TREES.md) covers src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.3.5. Stage nested trees with independent EOF-delimited leaves
[DDM-14 evidence](docs/EOF-TREES.md) covers src/storage.cpp, src/writer.cpp and tests/nested_stream.cpp.
###### 6.1.8.3.6. Verify MAP and SET before create-only import
[DDM-15 evidence](docs/MAP-SET-VALIDATION.md) covers src/document.cpp, src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.3.7. Stage and verify MAP and SET trees from measured and EOF inputs
[DDM-17 evidence](docs/STREAMED-COLLECTIONS.md) covers src/writer.cpp, src/storage.cpp, src/scalar_stream.hpp and tests/nested_stream.cpp.
###### 6.1.8.3.8. Verify numeric trees from measured and EOF sources before publication
[DDM-18 evidence](docs/NUMERIC-STREAMS.md) covers src/scalar_stream.hpp, src/document.cpp, src/writer.cpp, src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.3.9. Publish and import verified dynamic and opaque field roots
[DDM-19 evidence](docs/OPAQUE-STREAMS.md) covers src/scalar_stream.hpp, src/document.cpp, src/writer.cpp, src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.3.10. Verify and import field roots with required type registries
[DDM-20 evidence](docs/REGISTERED-STREAMS.md) covers src/document.cpp, include/ddm/document.hpp, src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.3.11. Verify and publish registered trees from measured and EOF sources
[DDM-21 evidence](docs/REGISTERED-TREES.md) covers src/writer.cpp, src/storage.cpp and tests/nested_stream.cpp.
###### 6.1.8.3.12. Preserve ordered field metadata through EOF staging and verified publication
[DDM-22 evidence](docs/ORDERED-TREE-FEATURES.md) covers src/writer.cpp, src/storage.cpp and tests/nested_stream.cpp.
#### 6.1.9. Add optional field indexes and deterministic lookup behavior
Index validation against authoritative framing; fallback policy must not conceal corruption.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
### 6.2. StandardDDM — lists, mixed roots and nested layouts
**Implementation/evidence surface:** src/profile_writer.cpp; src/document.cpp; tests/document.cpp.
#### 6.2.1. Read heterogeneous mode 0, homogeneous inline 1 and fixed 2
TYPE per heterogeneous item only; homogeneous shared TYPE; LEN omitted only for known stride.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
#### 6.2.2. Read/write adaptive mode 3 and offset/validity mode 4
Positive block stride; count+1 monotone offsets; NULL differs from empty value.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
#### 6.2.3. Read/write shared-schema mode 5 and mixed root
Mixed root contains bounded field section 0 and list section 1.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
#### 6.2.4. Add independent positive and malformed writer fixtures for each mode separately
Mode 0/1/2/3/4/5, empty and single-item, null/empty, non-native widths and nested registries.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
#### 6.2.5. Improve variable list ordinal lookup and streaming cursor
One-pass iteration; optional offsets/checkpoints for random access; measure access cost.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
#### 6.2.6. Support nested composites and dynamic unions under consistent type rules
Validate actual type from context; lengths recoverable; never inject TYPE into static field bodies.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [DDM-68 list projection](docs/LIST-SCALAR-PATHS.md).
#### 6.2.7. Enable mutation and conversion across list modes while preserving semantics
Reject representation-incompatible NULL, missing or opaque features before write.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists. See [DDM-69 conversion and 6.2 review](docs/LIST-LAYOUT-EDITS.md).
##### 6.2.7.1. Preserve ordered feature envelopes through list edits and compatible width growth
[DDM-23 evidence](docs/ORDERED-LIST-EDITS.md) covers src/profile_writer.cpp and tests/document.cpp.
##### 6.2.7.2. Bound batch metadata and charge item shifts before list edits
[DDM-23 evidence](docs/ORDERED-LIST-EDITS.md) covers src/profile_writer.cpp and tests/document.cpp.
##### 6.2.7.3. Separate list expansion and wire output limits during editing and repacking
[DDM-24 evidence](docs/SEQUENCE-BUDGETS.md) covers src/document.cpp, src/profile_writer.cpp and tests/document.cpp.
##### 6.2.7.4. Bound comparison work and dictionary storage for compressed list output
[DDM-24 evidence](docs/SEQUENCE-BUDGETS.md) covers src/document.cpp, src/profile_writer.cpp and tests/document.cpp.
##### 6.2.7.5. Convert homogeneous UINT lists to bounded PackedDDM mode 8 output
[DDM-25 evidence](docs/BIT-PACKED-SEQUENCES.md) covers src/profile_writer.cpp, src/packed_bits.hpp, tests/document.cpp and tests/inspect.py.

## 7. SchemaDDM

### 7.1. SchemaDDM (0x02) — physical records
**Implementation/evidence surface:** src/profile_writer.cpp; src/schema.cpp; src/schema_catalog.cpp; tests/document.cpp.
#### 7.1.1. Read/write fixed and inline mode 5
Descriptor stores schema ID, revision, field types and widths once; fixed record stride derived with checked sums.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 7.1.2. Read/write presence/validity mode 6 and defaults mode 7
Absent does not consume a value; present NULL distinct; resolved defaults do not mutate raw state.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 7.1.3. Read/write fixed prefix and offset tail mode 8
Check monotone bounded offsets, exact variable extent and fixed prefix size.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
#### 7.1.4. Read/write bounded capacity/overflow mode 9
Validate slot marker, capacity and overflow target before access.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
#### 7.1.5. Read/write hybrid presence/capacity mode 12
Separate presence, validity, capacity and overflow; independent fixture documented.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 7.1.6. Complete independently verified exact writer vectors for every physical layout
Each mode needs positive, negative, zero-record, boundary widths and malformed descriptor cases.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 7.1.7. Implement record-level insert/update/delete and overflow relocation

Preserve schema and stable IDs, old reader snapshots and neighboring extents.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 7.1.7.1. Implement record append/insert and delete

Select logical schema and physical layout, enforce constraints and retain stable identity.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 7.1.7.2. Implement fixed/variable field replacement

Check capacity, widths, offsets and nullable/presence bits before modification.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 7.1.7.3. Implement overflow target relocation and compaction
Resolve stable reference, preserve unrelated records and verify after publish.
**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

#### 7.1.8. Implement automatic transactional width growth and block-local migration
Do not widen unrelated fields/records without policy; publish only after full validation.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
##### 7.1.8.1. Fit a selected mode 9 capacity and publish one independent block
[DDM-70 evidence](docs/SCHEMA-BLOCK-FIT.md) covers automatic sizing, sibling offsets, bounded rejection and fresh snapshot publication.
##### 7.1.8.2. Fit a selected hybrid field while preserving physical presence, validity and defaults
[DDM-71 evidence](docs/HYBRID-BLOCK-FIT.md) covers mode 12 dynamic payloads, sibling offsets and validated snapshot publication.
##### 7.1.8.3. Fit multiple selected capacities in one verified block rewrite
[DDM-72 evidence](docs/BATCH-BLOCK-FIT.md) covers per-field ceilings, shared conversion and atomic rejection in modes 9 and 12.
##### 7.1.8.4. Discover and fit overflow under a gross block slot budget
[DDM-73 evidence](docs/OVERFLOW-DISCOVERY.md) covers automatic selection, aggregate growth and atomic failure in modes 9 and 12.
##### 7.1.8.5. Preview per-field overflow growth and projected block size
[DDM-81 evidence](docs/SCHEMA-GROWTH-PREVIEW.md) covers validated extents, shared growth limits and output size comparisons.
#### 7.1.9. Implement mixed layout IDs/revisions and queryable layout catalog
Reuse 4.2; test records of same logical schema under different physical layouts.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
##### 7.1.9.1. Resolve the highest physical catalog revision with a bounded directory scan
[DDM-74 evidence](docs/LATEST-SCHEMA-LAYOUT.md) covers numeric ordering, identity validation and rejection of invalid candidates.
##### 7.1.9.2. Enumerate and validate all physical layouts for one logical schema revision
[DDM-75 evidence](docs/SCHEMA-INVENTORY.md) covers bounded enumeration, numeric ordering and verification of historical entries.
##### 7.1.9.3. Resolve all verified physical catalog matches for a SchemaDDM block
[DDM-76 evidence](docs/SCHEMA-REVERSE-LOOKUP.md) covers full descriptor comparison, ambiguous matches and invalid rows.
##### 7.1.9.4. Read an ordered batch of separately stored blocks with exact physical keys
[DDM-77 evidence](docs/SCHEMA-BATCH.md) covers mixed modes, cumulative row lookup, validated bindings and retained readers.
##### 7.1.9.5. Plan bounded physical record ranges across verified batch files
[DDM-78 evidence](docs/SCHEMA-BATCH-RANGES.md) covers absolute frame boundaries, empty blocks and aggregate limits.
##### 7.1.9.6. Read bounded retained record pages across verified batch files
[DDM-79 evidence](docs/SCHEMA-BATCH-PAGES.md) covers exact transfers, independent view lifetimes and late failure cleanup.
##### 7.1.9.7. Stream stored field extents across verified batch files
[DDM-80 evidence](docs/SCHEMA-BATCH-VISITS.md) covers descriptor order, sequential reads and early termination.
## 8. PackedDDM
### 8.1. PackedDDM (0x03) — sequences and optimizer
**Implementation/evidence surface:** src/profile_writer.cpp; src/transform.cpp; tools/ddm-inspect.cpp; tests/document.cpp.
#### 8.1.1. Read/write fixed, variable, adaptive and fixed record arrays
Shared type and stride/length; checked count times width; block counts sum exactly.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
#### 8.1.2. Read/write RLE, dictionary and UINT bit packing for supported widths
Validate run totals, dictionary indices, bit extent and padding according to format.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
#### 8.1.3. Produce exact independent fixed-sequence writer fixture
Current audit confirms that narrow case, not complete writer conformance.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
#### 8.1.4. Repack bounded sequences in one pass and expose UINT layout choice
Avoid repeated ordinal scans; current optimization limited to supported machine-width UINT choices.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
##### 8.1.4.1. Visit RLE, bit-packed and dictionary lists with bounded temporary storage
[DDM-26 evidence](docs/PACKED-VISITS.md) covers src/document.cpp, tools/ddm-inspect.cpp, tests/document.cpp and tests/inspect.py.

#### 8.1.5. Implement arbitrary-precision signed and unsigned encoding and width planning
Reuse 5.1; a single outlier may widen its block, not entire collection.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 8.1.6. Implement per-block width tables, frame-of-reference, delta and composable encodings

Choose restart points and descriptors; support final partial block and width boundaries.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 8.1.7. Implement block-local mutation, append, split and merge

Preserve adjacent block bytes and element order when possible; validate new directory before publish.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 8.1.7.1. Implement block append/insert/erase and replace

Locate affected block via checked prefix/index; maintain collection count.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 8.1.7.2. Implement split/merge/widen/repack block

Preserve logical order and NULL; avoid rewriting unrelated blocks where possible.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 8.1.7.3. Implement per-block encoding changes with stable logical type

Local descriptor changes only; validate resulting directory and retained source.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 8.1.8. Implement workload-aware cost planner with memory/latency constraints

Compare fixed, inline, offsets, adaptive, dictionary, RLE, bitpack and valid compositions including metadata overhead.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 8.1.8.1. Support explicit fixed/inline/offset/bitpack layout request

Writer choice is not synonymous with optimizer choice; reject unsupported requested layout.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 8.1.8.2. Measure encoded bytes and all metadata overhead
Compare actual emitted byte count to estimate for each candidate.
**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 8.1.8.3. Measure random/sequential decode, encode and mutation cost
Rank valid candidates by selected workload and peak memory, report tradeoffs.
**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.
##### 8.1.8.4. Plan PackedDDM UINT costs without allocating encoded output
[DDM-27 evidence](docs/PACKED-UINT-PLANNING.md) covers exact sizes, budgets and CLI previews for modes 1, 2, 7 and 8.
##### 8.1.8.5. Plan UINT layouts from a reader without collecting logical values
[DDM-28 evidence](docs/READER-UINT-PLANNING.md) covers reader validation, bounded planning state and preview allocations.
##### 8.1.8.6. Encode planned UINT layouts from a reader without collecting logical values
[DDM-29 evidence](docs/READER-UINT-ENCODING.md) covers two-pass encoding, output budgets and atomic publication.
#### 8.1.9. Add vectorized paths with scalar equivalence and portable fallback

Do not use unaligned casts or assume host endian; benchmark 3/5-byte widths and tail cases.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.


## 9. ContainerDDM

### 9.1. ContainerDDM (0x14) — directories and composition

**Implementation/evidence surface:** src/profile_writer.cpp; src/document.cpp; src/section_transform.hpp; tests/document.cpp.

#### 9.1.1. Read/write ordered bounded directory with child-local headers

Section IDs unique; extents nonempty, contiguous and bounded under current grammar; child profile matches entry.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 9.1.2. Expose stored known, transformed and opaque section spans

Unknown optional bytes can be inspected and preserved; unknown required rejects.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 9.1.3. Insert, replace, remove and reorder stored sections by ID

Preserve opaque payloads and validate parent-scoped children.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 9.1.4. Support optional AES-256-GCM authenticated sections

Use reviewed framing and authenticated metadata; provider absence explicit; independent vectors exist.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 9.1.5. Implement stable object registry, cross-container references and relocation

Do not treat physical directory offset as durable identity; repair/remap only explicitly.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 9.1.6. Implement automatic directory width growth and section-local mutation

Preflight directory and transformed extents; preserve unaffected sections byte-for-byte where valid.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 9.1.7. Support streaming container construction, section extraction and replacement

Bound staging for offsets and nonseekable sources; no implicit decryption or recompression of opaque data.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 9.1.8. Test required mixed-profile Standard/Schema/Packed file across versions

Include local widths/registries, references, encrypted and opaque optional sections, invalid overlap and wrong child profile.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.


## 10. Storage/access profiles

### 10.1. ImmutableDDM (0x0C) — content-addressed snapshots

**Implementation/evidence surface:** include/ddm/blocks.hpp; revisions.hpp; src/block_manifest.cpp; src/revisions.cpp; tests/revisions.cpp.

#### 10.1.1. Store and reuse fixed-size SHA-256-addressed blocks

Verify identity rather than trusting path or filename.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.1.2. Persist block manifest and verify Merkle root

Validate block sizes, ordering and whole reconstructed snapshot before publication.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.1.3. Stream capture and restore one block at a time

Restore to fresh path; refuse unsafe overwrite; old content remains readable.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.1.4. Implement durable snapshot catalog, naming, parent roots and retention

Define atomic root publication, generation and metadata schema; catalog updates cannot orphan live roots.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.1.4.1. Persist snapshot ID, optional name, parent, root manifest and Merkle root

Names can change; immutable content identity cannot.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.1.4.2. Implement create/open/list/find/rename snapshot operations

Use bounded catalog and atomic durable mutation.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.1.4.3. Implement compare/verify/restore/delete/retain/release operations

Deleting snapshot name/root is separate from physical block deletion; enforce reader pins.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.1.4.4. Validate version graph and retention metadata

Reject dangling roots, cycles and missing manifests.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 10.1.5. Implement copy-on-write updates and content-defined chunking policy

Reuse unchanged blocks, verify identity after dedup; define chunking parameters and version.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.1.6. Implement safe reachability-based garbage collection

Mark retained roots and active readers; protect concurrent publication; dry-run and crash-safe sweep; never delete reachable block.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.1.6.1. Mark roots, active readers and pending publication manifests

Only unreferenced blocks are candidates; snapshot A [1,2,3], B [1,4,3] retain blocks 1 and 3.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

###### 10.1.6.1.1. Mark published retained roots

Enumerate catalog roots and verify manifests.

###### 10.1.6.1.2. Mark active readers and pending publications

Pin roots under synchronization; recheck before sweep.

##### 10.1.6.2. Plan and report dry-run garbage collection

List candidate identities and total bytes; enforce ownership and path containment.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.1.6.3. Implement crash-safe quarantine or two-phase sweep

Recheck reachability before deleting; crash cannot invalidate retained snapshots.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.1.6.4. Test GC with concurrent readers/publication and symlink traversal attempts

Never delete reachable or outside-store blocks.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 10.1.7. Support signatures, manifest verification policy and independent catalogs

Separate content integrity from authenticity; test missing block, tampered manifest and retained historical root.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 10.2. DeltaDDM (0x0D) — physical and semantic revisions

**Implementation/evidence surface:** include/ddm/revisions.hpp; semantic_delta.hpp; src/revisions.cpp; src/semantic_delta.cpp.

#### 10.2.1. Persist and apply bounded byte edits with digest guards

Verify base and target; reject invalid digests and malformed edit extents.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.2.2. Compact verified delta chains and generate distant equal-width edits

Enforce chain order and base identity; publish final validated snapshot.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.2.3. Stream file delta generation/application

Existing prefix/suffix interval streaming path hashes inputs and validates staged output.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.2.4. Support guarded root-field SET, REMOVE, ADD and SUBTRACT

Reject unrecognized guards; preserve exact typed numeric semantics.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.2.5. Define persistent semantic patch grammar and operation IDs

Version paths, preconditions, target schema/type and expected digests; no allocation without spec decision.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.2.5.1. Define semantic patch header and base/optional target identity

Version, schema/context, operation count, target digest and exact extent.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.2.5.2. Define operation envelope, typed path and expected condition grammar

Operation kind, target path, guard, value metadata and payload; infer TYPE only when safe.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.2.5.3. Persist and validate patch reader/writer

Reject unknown required operation/guard, malformed paths and incompatible schema; exact independent byte fixtures.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 10.2.6. Implement nested record/list/map/set paths and collection operations

Define insert, delete, move, replace, increment, merge and conflict behavior; guard missing/null distinctly.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.2.6.1. Implement root/nested field and collection item path

Use stable identity where available; distinguish missing, NULL and wrong kind.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.2.6.2. Implement map key, object, section and schema-record paths

Context-aware lookup; reject ambiguous string path and stale reference.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.2.6.3. Implement INSERT/REPLACE/MOVE/COPY/APPEND/MERGE/CLEAR operations

Each defines allowed types, arguments, result, order, uniqueness and failure behavior.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.2.6.4. Implement EXPECTED_TYPE/EXPECTED_VERSION/EXPECTED_HASH guards

Retain ANY/MISSING/EQUAL semantics; unknown guards reject.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.2.6.5. Implement exact nested numeric ADD/SUBTRACT with growth

UINT(255)+1 must become UINT(256) using allowed width policy, not overflow.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 10.2.7. Implement persistent chain catalogs, checkpoints and bounded replay

Detect cycles, duplicate generation and broken lineage; measure chain depth and replay cost.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.2.7.1. Persist chain ID, base, delta sequence and intermediate target identities

Validate chain order, parent linkage and cycle limits.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.2.7.2. Implement list/validate/append/open-version operations

Verify each digest and bounded replay; retain original until validated.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.2.7.3. Implement compact and recommend snapshot operations

Measure replay cost and stage new snapshot without losing retained lineage.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 10.2.8. Add transactional conflict detection and independent semantic vectors

All operations either commit as valid target or leave original; test wrong base, stale guard and partial failure.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.2.8.1. Implement atomic multi-operation batch and explicit ordering

If any operation fails, no partially modified document visible.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.2.8.2. Implement advanced streaming multi-range diff

Bound block comparison, resynchronization and edit coalescing; choose cost-based patch, preserve simple fallback.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.2.8.3. Verify conflict and rollback against independent vectors

Stale digest, guard, malformed path, nested width overflow and injected IO failure.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


### 10.3. LazyDDM (0x0E) — bounded access policy

**Implementation/evidence surface:** include/ddm/lazy.hpp; src/lazy.cpp; tests/lazy.cpp.

#### 10.3.1. Use bounded shared cache with LRU/CLOCK and prefetch

Independent adapter exercises sequential prefetch, hits and retained-byte cap.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.3.2. Exercise concurrent reader access in existing tests

Preserve ownership across cache eviction and shared handles.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.3.3. Unify lazy source and section caching with per-operation budgets

Key by immutable identity, section, generation, codec and key context; no stale or cross-key data leakage.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.3.3.1. Add lazy section and reference resolution

Require explicit context/resolver and no eager nested tree materialization.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.3.3.2. Add lazy nested record, record sequence, collection and blob views

Only touched bounded extents are decoded.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.3.3.3. Cache registry/schema metadata, section descriptors and resolved values

Account retained bytes, generation and key context; cached views remain valid through eviction.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.3.3.4. Cache decompressed chunks safely

Authentication before cache insert; failed decode never becomes valid cached data.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 10.3.4. Implement general streaming iterators and random access checkpoints

Read only needed bytes and disclose when full decode is necessary; no hidden O(n²) scans.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.3.4.1. Implement field/sequence/record iterators

O(N) sequential traversal where possible; no repeated scans from beginning.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.3.4.2. Implement map/section/chunk iterators

Borrowed/owned lifetime and deferred error behavior explicit.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.3.4.3. Implement optional checkpoints for variable-width random access

Budget index construction; compare against sequential oracle.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 10.3.5. Implement cancellation, negative cache and invalidation policy

Bound speculative reads and concurrent work; errors must not be cached as valid values.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.3.6. Measure cold/warm cache, eviction, memory and prefetch benefit

Compare buffered/mapped/lazy paths; test racing readers, eviction and malformed cached input.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 10.4. MappedDDM (0x0F) — retained views and writable snapshots

**Implementation/evidence surface:** include/ddm/view.hpp; mapped_edit.hpp; src/mapped_edit.cpp; tests/view.cpp.

#### 10.4.1. Expose retained byte and fixed scalar views over mapped/buffered backing

Views outlive reader when backing handle retained; independent adapter checks lifetime.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.4.2. Support private writable snapshots with bounded resize and fresh-path publication

Validate before commit; prior readers retain original snapshot.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.4.3. Define zero-copy eligibility per layout and transform

Require validated stable uncompressed/unencrypted extent; alignment and host endian cannot be assumed.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.4.4. Implement safe page/window mapping and bounded fallback

Large or unaddressable files use windows or buffered source; handle map failures and platform differences.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.4.5. Implement transactional edit lifecycle, concurrency and durability contracts

No public mutable pointer into published storage; stale version conflict and abort behavior explicit.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.4.5.1. Define CREATE_ONLY, REPLACE_IF_UNCHANGED and EXPLICIT_REPLACE policies

Preserve existing fresh-path default; no silent overwrite.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.4.5.2. Implement optimistic conflict detection

Use stable file identity, expected revision/size or digest; timestamp alone insufficient.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.4.5.3. Validate private edit, resize and commit state lifecycle

Mutable borrowed spans invalidated on resize/move/destruction; retained immutable views distinct.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.4.5.4. Implement arbitrary-width typed views

Decode INT, UINT, DECIMAL and FLOAT through checked APIs; no raw native pointer reinterpretation.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 10.4.6. Test map failure, external truncation policy, retained views and large offsets

Verify supported POSIX/Windows/macOS behavior; no dangling spans or unsafe unaligned dereference.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 10.5. BlobDDM (0x10) — streaming, chunks and ranges

**Implementation/evidence surface:** include/ddm/blob_stream.hpp; src/blob_stream.cpp; tests/blob_stream.cpp.

#### 10.5.1. Read/write raw, Zstd, LZ4 and zlib-wrapped DEFLATE chunks

Enforce stored, decoded and expansion caps; distinguish unsupported provider.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.5.2. Stream logical ranges with per-chunk integrity

Validate bounds, CRC and cross-chunk range; do not read unrelated payloads unnecessarily.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.5.3. Read/write mode 13 authenticated chunks using AES-256-GCM

Authenticate identity, placement and framing before decoding; support seekable/nonseekable writer.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.5.4. Implement partial range mutation and append/truncate

Plan affected chunks only, rebuild indexes and validate staged output; preserve old snapshot.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.5.4.1. Implement append/replace/remove chunk

Check directory, ranges and chunk identity; reuse unchanged chunks only if legal.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.5.4.2. Implement replace/insert/erase logical range

A 4 KiB edit in 10 GiB blob must not require 10 GiB allocation; bounded staging and offset plan.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

###### 10.5.4.2.1. Map logical range to affected chunks

Check offset+length, first/last chunk and replacement size.

###### 10.5.4.2.2. Stage affected chunks and directory

Recompute extents; reuse verified unaffected bytes only when permitted.

###### 10.5.4.2.3. Validate and publish range mutation

Check reconstructed logical bytes and source retention on failure.

##### 10.5.4.3. Implement truncate and validate reconstructed range

Keep logical/stored lengths exact; atomic publication and old reader preservation.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 10.5.5. Define encrypted chunk reuse, nonce uniqueness and key rotation

Never reuse nonce/key pair for changed plaintext; authenticate directory and context; reject tampering.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.5.5.1. Define chunk identity, AAD and reuse eligibility

Placement, logical/stored length, codec and framing may affect authentication.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.5.5.2. Implement mutation with fresh nonce and authentication tag

Verify before decoding; changed AAD requires re-authentication under approved framing.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.5.5.3. Implement caller-owned key rotation policy

No plaintext keys in metadata or logs; provider-disabled behavior explicit.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 10.5.6. Implement alternative fixed/adaptive/content-defined chunking and sparse ranges

Version parameters and index; verify no gaps/overlaps unless explicit sparse semantics.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 10.5.6.1. Implement variable and content-defined chunk descriptors

Bound min/max size and chunking work; negotiate version.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.5.6.2. Implement sparse regions and deduplicated chunks

Define default bytes, identity, extent coverage and verified reuse.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.5.6.3. Implement external blob resolver contract

Caller opt-in, expected length and hash; no automatic URI/path access.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 10.5.7. Implement bounded parallel processing and incremental range indexing

Respect total memory, work and I/O budgets; avoid unbounded queues. See [bounded scheduling](docs/BLOB-SCALE.md).

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 10.5.8. Measure multi-gigabyte streaming, random range latency and fault recovery

Test nonseekable short reads, corrupt middle chunk, cancellation and provider-disabled behavior.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.


##### 10.5.8.1. Exercise generated or sparse-file logical blobs above 4 GiB

Check offsets, lengths, range extraction and no whole-object allocation. See [Linux evidence](docs/BLOB-SCALE.md).

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.5.8.2. Exercise large authenticated and compressed streams

Seekable/nonseekable, provider on/off, short read and wrong tag in middle chunk. See [Linux evidence](docs/BLOB-SCALE.md).

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 10.5.8.3. Record peak working memory and throughput

Bounded memory proof by configured budgets and measured process memory separately. See [Linux evidence](docs/BLOB-SCALE.md).

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


## 11. Advanced physical profiles

### 11.1. RowPageDDM (0x04) — slotted pages

**Implementation/evidence surface:** ddm-spec/SOURCE.md section 18; future core module.

#### 11.1.1. Specify versioned page header and slot grammar

Page ID/type/version/generation, size, slot count, free space, flags, checksum and optional LSN; explicit offsets and width scope.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 11.1.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 11.1.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 11.1.2. Implement page reader and slot lookup

Check header, slot directory, record extents, overlap, free-space bounds and generation; validate empty/deleted slots.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.1.3. Implement page writer with configurable page size

Support 4–64 KiB examples and larger allowed sizes; do not assume power-of-two or native width without spec.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.1.4. Implement insert/update/delete and overflow pages

Stable page/slot/generation reference survives relocation; reject stale slot and dangling overflow chain.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.1.5. Implement compaction, fragmentation and free-space accounting

Move records without changing logical identity; maintain checksums and page-generation policy.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.1.6. Expose page-level mutation plan and recovery metadata hook

Core handles bounded page serialization; database owns WAL, transaction ordering and buffer manager.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.1.7. Add independent exact page vectors, malformed overlap and crash-injection tests

Compare slot access before/after compaction and overflow; benchmark random lookup and fill ratio.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 11.2. ColumnarDDM (0x05) — columns and row groups

**Implementation/evidence surface:** ddm-spec/SOURCE.md section 19; future core module.

#### 11.2.1. Specify column header, row-group and directory grammar

Schema reference, row count, column count, field ID, encoding, width, offset, length; TYPE only if schema cannot infer it.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 11.2.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 11.2.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 11.2.2. Implement directory reader with explicit offset origin

Validate unique fields, row count consistency, bounded nonoverlapping spans and known required encodings.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.3. Implement fixed UINT/INT and FLOAT column readers/writers

Width shared per group, checked row*width; support 3-byte UINT and independent arbitrary-width policy.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.4. Implement variable STRING/BYTES offsets

Count+1 monotone offsets starting zero; last equals data length; UTF-8 byte counts and empty values preserved.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.5. Implement independent presence and validity bitmaps

Low-bit-first candidate must be versioned; NULL slot filler is not a value; missing distinct from null.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.6. Implement schema-derived versus self-describing column descriptors

Omit redundant TYPE in schema-scoped layouts; independent types only when necessary.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.7. Implement adaptive row groups and per-column encoding/compression

Group-local widths, codec and statistics; outlier affects one block; bound transforms.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.8. Implement nested LIST/RECORD and optional columns

Parent-child offsets, cardinality, presence and validity propagation; validate nested extents and null parents.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.9. Implement projection, column pruning and row-range scans

Do not decode unrelated columns; preserve row order and logical identity.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.10. Implement min/max, null count, dictionary statistics and zone maps

Define ordering and unknown-stat semantics; validate stats or treat as hints; never false-negative filter.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.11. Implement predicate pushdown, batch/vector scans and late materialization

Compare every predicate result to logical row scan; scalar fallback; no database query planner in core.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.12. Implement block-local update delta, replacement and compaction

Update growing string without whole-file rewrite when policy permits; maintain snapshot semantics.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.13. Add 64-byte local example and full-file independent positive/negative vectors

The illustrative example excludes universal header; verify id 1,256,65536; Ali/Ece/Çağ; age 20,NULL,21; reject malformed offsets and bitmaps.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.2.14. Benchmark projection, selective predicate, nested reads and row-group adaptation

Report full stored bytes, peak memory, cold/warm scan latency and mutation amplification.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 11.3. KeyValueDDM (0x06) — typed key/value stores

**Implementation/evidence surface:** ddm-spec/SOURCE.md section 20; future core module.

#### 11.3.1. Specify key/value record grammar and admissible canonical key types

Define equality, duplicate policy, ordering, hash identity and namespace; no raw pointer or host-dependent ordering.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 11.3.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 11.3.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 11.3.2. Implement bounded sequential and indexed lookup

Verify stored key on hash collision; distinguish missing key from NULL value.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.3.3. Implement writer with deterministic index and variable value framing

Store lengths only where needed; test empty and large keys/values.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.3.4. Implement insert/update/delete/tombstone and atomic replacement

Specify generation, overwrite policy and stable references; preserve unknown optional metadata.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.3.5. Implement ordered range scan and hash index integration

Ordering is logical and versioned; index can be rebuilt from authoritative data.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.3.6. Add independent fixtures and distribution benchmarks

Test collisions, duplicate keys, invalid offsets, empty keys where allowed, and lookup/scan costs.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 11.4. IndexDDM (0x07) — index structures

**Implementation/evidence surface:** ddm-spec/SOURCE.md section 21; future core module.

#### 11.4.1. Specify index descriptor, key comparator and target identity

Index type/version, source generation, unique/multi-key policy and bounds; index does not replace source truth.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 11.4.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 11.4.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 11.4.2. Implement bounded B-tree/B+tree page reader and search

Validate node levels, child extents, sorted keys, fanout, cycles and leaf links.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.4.3. Implement hash index and collision handling

Specify hash algorithm/version and bucket extent; compare full logical keys.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.4.4. Implement index construction and incremental update

Build sorted keys, split/merge nodes, maintain duplicates and target references atomically.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.4.5. Implement range scans and validation against source

Detect stale indexes, missing entries and invalid targets; rebuild safely.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.4.6. Add independent structure vectors and benchmark lookup/range/update

Include corruption, empty root, full node and generation mismatches.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 11.5. SortedRunDDM (0x08) — immutable sorted runs

**Implementation/evidence surface:** ddm-spec/SOURCE.md section 22; future core module.

#### 11.5.1. Specify sorted-run header, block index, key order and sequence metadata

Declare comparator version, min/max, restart points, tombstone and source generation.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 11.5.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 11.5.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 11.5.2. Implement bounded block and point lookup

Check sorted order, index and extent; Bloom filter is optional hint, not correctness authority.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.5.3. Implement run writer and sparse index generation

Prefix compression/restart metadata only if versioned; preserve logical key/value identity.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.5.4. Implement range iterator and multi-run merge primitives

Define equal-key ordering, sequence and tombstone resolution; bound merge memory.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.5.5. Implement compaction plan and immutable publication

Do not delete old runs while readers or catalog retain them; database owns transaction policy.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.5.6. Add independent sorted/corrupt run vectors and write-amplification benchmarks

Compare merge output to reference ordered map.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 11.6. JournalDDM (0x09) — append records and recovery framing

**Implementation/evidence surface:** ddm-spec/SOURCE.md section 23; future core module.

#### 11.6.1. Specify record framing, sequence, transaction identity and checksum

Include length, kind, payload and version; define committed prefix and torn tail.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 11.6.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 11.6.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 11.6.2. Implement streaming append/read with bounded records

Check sequence and exact extent; handle truncated tail only under explicit recovery mode.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.6.3. Implement checkpoint and replay cursor APIs

Preserve unknown optional records and reject unknown required operations; idempotence contract explicit.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.6.4. Implement durability hooks and segment rotation

Define flush, file/directory sync and publication; no claim of DB ACID from framing alone.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.6.5. Implement repair/truncate as explicit operation

Never silently discard corruption in normal validation; preserve prior journal on failed repair.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.6.6. Add fault-injected torn-write, checksum, replay and sequence tests

Measure append throughput and recovery duration.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 11.7. EventDDM (0x0A) — ordered events

**Implementation/evidence surface:** ddm-spec/SOURCE.md section 24; future core module.

#### 11.7.1. Specify event identity, timestamp/sequence and schema payload

Define producer scope, order, optional metadata and versioning.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 11.7.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 11.7.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 11.7.2. Implement bounded append and sequential reader

Maintain complete event framing, typed payload and cursor/checkpoint position.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.7.3. Implement index by sequence and time

Specify ties, clock domain and out-of-order policy; validate index against stored events.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.7.4. Implement filtering, subscription cursor and retention hooks

No implicit network or event execution; explicit bounded batch and acknowledgement semantics.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.7.5. Implement immutable segments and replay/dedup contracts

Use stable event ID; preserve order and distinguish duplicated delivery from distinct event.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.7.6. Add exact fixtures and append/replay benchmarks

Corrupt event, missing schema, duplicate identity, out-of-order timestamps and segment boundaries.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 11.8. GraphDDM (0x0B) — vertices and edges

**Implementation/evidence surface:** ddm-spec/SOURCE.md section 25; future core module.

#### 11.8.1. Specify graph descriptors and stable node/edge identity

Directed/undirected policy, labels/types, property schemas, adjacency framing and duplicate/self-loop rules.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 11.8.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 11.8.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 11.8.2. Implement vertex and edge readers and writers

Validate endpoints and properties, permit graph cycles without recursive decoder loops.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.8.3. Implement adjacency indexes and neighbor iteration

Bound degree and traversal budget; validate offset tables and edge counts.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.8.4. Implement node/edge mutation with referential integrity

Define cascade/restrict behavior explicitly; preserve identities during relocation.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.8.5. Implement compact CSR-style and dynamic adjacency layouts

Negotiate layout and preserve logical graph through conversion.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.8.6. Add independent fixtures for cycles, dangling edges and sparse IDs

Benchmark neighbor lookup, traversal and mutation; graph query engine is outside core.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 11.9. SparseDDM (0x11) — sparse collections

**Implementation/evidence surface:** ddm-spec/SOURCE.md section 31; future core module.

#### 11.9.1. Specify sparse coordinate/index and default semantics

Distinguish implicit default, absent, explicit NULL and explicitly stored zero; dimensions and count checked.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 11.9.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 11.9.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 11.9.2. Implement coordinate and compressed sparse layouts

Choose versioned COO/CSR/CSC or equivalent descriptors; validate sortedness, duplicates and terminal offsets.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.9.3. Implement point and range reads with logical shape

Reject out-of-bounds coordinates; do not materialize full dense shape automatically.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.9.4. Implement sparse writer and update/merge

Define duplicates, default elision and stable order; allow bounded densification only explicitly.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.9.5. Implement encoding and index adaptation

Select index widths and delta encoding locally with checked arithmetic.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.9.6. Add independent empty, huge shape, duplicate and malformed vectors

Compare sparse/dense logical oracle under budget and measure density break-even.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 11.10. TimeSeriesDDM (0x12) — time-indexed samples

**Implementation/evidence surface:** ddm-spec/SOURCE.md section 32; future core module.

#### 11.10.1. Specify timestamp base, unit, series identity and sample schema

Define timezone semantics, precision, duplicate/out-of-order policy and null/missing.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 11.10.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 11.10.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 11.10.2. Implement time-block reader and writer

Exact delta or delta-of-delta reconstruction; validate monotonicity when promised and check overflow.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.10.3. Implement time-range lookup and per-block statistics

Min/max time and value, count and nulls; stats must not omit matching data.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.10.4. Implement append, late arrival and compaction policies

Use bounded segments/deltas; preserve timestamp precision and deterministic ordering.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.10.5. Implement compression and downsampling interfaces

Downsampling is explicitly lossy and must not be silently chosen by lossless converter.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.10.6. Add independent timestamp boundary, negative delta and corrupt block vectors

Measure append, range scans, compression and memory.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 11.11. TensorDDM (0x13) — multidimensional data

**Implementation/evidence surface:** ddm-spec/SOURCE.md section 33; future core module.

#### 11.11.1. Specify rank, shape, element type, order, stride and storage descriptors

Check dimensions, shape product, stride arithmetic and index origin; distinguish logical tensor type from physical element width.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 11.11.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 11.11.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 11.11.2. Implement dense contiguous and strided reader/writer

Define row/column-major order, bounds and noncontiguous views; no unsafe host pointer serialization.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.11.3. Implement tiled and chunked tensors

Directory with tile coordinates, edge tile size and per-tile encoding; validate overlap and full coverage rules.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.11.4. Implement sparse tensor integration and nullable semantics

Use SparseDDM contracts; preserve implicit values and explicit nulls.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.11.5. Implement bounded slicing, reshape and block update

Reshape only when element count and order preserved; copy when zero-copy is unsafe.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 11.11.6. Add independent rank-zero/empty, overflow, non-native width and malformed shape vectors

Compare scalar index oracle and benchmark contiguous/tiled access.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.


## 12. Security and publication

### 12.1. Compression, encryption, integrity and trust

**Implementation/evidence surface:** include/ddm/compression.hpp; transform.hpp; src/compression.cpp; src/transform.cpp; tests/transform.cpp.

#### 12.1.1. Support optional Zstd, LZ4, DEFLATE and OpenSSL AES-256-GCM

Provider-disabled builds stay usable for untransformed data; distinguish unavailable provider.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 12.1.2. Check blob CRC, snapshot SHA-256 and authenticated section/chunk framing

CRC is accidental corruption detection, digest is not signature; auth precedes plaintext consumption.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 12.1.3. Define codec, encryption, hash and signature registry descriptors

Version algorithm/parameters, order, required capabilities and expected decoded length; never invent IDs in core.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 12.1.3.1. Separate wire algorithm identifiers from provider identifiers

Version algorithm and parameters; provider availability must not alter wire meaning.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 12.1.3.2. Expose common availability/validate/encode/decode/authenticate interface

Each algorithm declares supported operations and required capabilities.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 12.1.3.3. Define descriptor and authenticated metadata scope

Key ID, nonce, tag, algorithm/version and AAD descriptor; no secret key material.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 12.1.4. Implement generic bounded transform pipeline for eligible layouts

Enforce stored/decoded/ratio/aggregate budget at each step; validate final logical payload.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 12.1.5. Define key ownership, AAD, nonce and key-rotation contracts

Caller controls key resolution; no plaintext keys in file/log; authenticate type, identity and placement metadata.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 12.1.6. Implement generic integrity and Merkle verification for sections and blocks

Specify hashed scope and domain separation, verify before trusting data; support partial proofs.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 12.1.6.1. Implement reusable block and section checksum descriptors

Distinguish checksum from cryptographic hash; exact covered bytes and error behavior.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 12.1.6.2. Implement reusable block and section hashes

Domain separation and version; verify before trusting indexes or manifests.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 12.1.6.3. Implement partial Merkle proofs and root verification

Check proof length, ordering and root identity; bounded traversal.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 12.1.7. Implement digital signature envelope and explicit trust policy

Signature verification is not authorization; distinguish unknown signer, bad signature and unsupported algorithm.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 12.1.7.1. Select vetted signature provider and review format allocation

Do not implement custom cryptography.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 12.1.7.2. Define physical versus canonical logical signature coverage

Header, required metadata, registry, directory and payload coverage explicit.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 12.1.7.3. Implement verify/sign with caller trust policy

Reject unknown or unsupported signer/algorithm as appropriate; do not equate signature with authorization.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 12.1.8. Test corrupted tags, wrong keys, swapped chunks, compression bombs and provider matrix

No unauthenticated plaintext, secret leakage or fallback to insecure modes.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 12.2. Safe publication and recovery

**Implementation/evidence surface:** src/storage.cpp; src/revisions.cpp; docs/RELEASING.md; tests/revisions.cpp. See [DDM-04 evidence](docs/PUBLICATION.md).

#### 12.2.1. Sync POSIX parent directory after durable publication

Distinguish post-publication sync failure from no publication.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 12.2.2. Exercise staged-write fault preserving prior file and cleaning temporary output

Current test is narrow, not universal crash proof.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 12.2.3. Specify platform durability and atomic replacement guarantees

File/directory sync, rename/link semantics, permissions and existing destination policy per platform.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 12.2.4. Implement injected failure at every commit phase

Before and after stage, write, flush, validate, rename and parent sync; report whether new file visible. See [DDM-04 evidence](docs/PUBLICATION.md).

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 12.2.4.1. Inject disk-full, short read/write, allocation and mapping failure

Verify old/new file state and cleanup at each stage.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 12.2.4.2. Inject interrupted flush, rename and directory sync

Distinguish post-publication durability error from rollback.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 12.2.4.3. Inject temporary path collision and existing-target conflict

No insecure overwrite or stale publication.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 12.2.5. Implement safe temporary file ownership and path handling

Avoid symlink races, path traversal, insecure permissions and accidental overwrite. See [DDM-04 evidence](docs/PUBLICATION.md).

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 12.2.6. Test multi-process writers, concurrent readers, disk full and power-loss simulation

Verify old/new complete file invariant; no torn logical state. See [DDM-04 evidence](docs/PUBLICATION.md).

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.


## 13. Tools and API

### 13.1. Analyzer and validator

**Implementation/evidence surface:** tools/ddm-inspect.cpp; include/ddm/document.hpp; tests/inspect.py.

#### 13.1.1. Provide JSON analysis and bounded full document validation

Existing CLI can inspect fields, elements and records; maintain stable exit behavior.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.1.2. Separate structural, semantic, reference, integrity and full validation modes

Document what was and was not checked; report incomplete traversal or unsupported feature as such.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.1.3. Expose reusable library analysis/validation reports

Machine-readable schema/version, severity, path, absolute offset, limit and capability metadata.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.1.4. Account for every occupied byte

Header, registry, directory, payload, bitmap, offsets, padding, index, overflow, transform, checksum; no double-counting nested stored extents.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.1.5. Report distributions and access costs per profile/layout

Widths, null/missing counts, cardinality, runs, compressibility, random lookup complexity and storage amplification.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 13.1.5.1. Report logical type, width, null/missing and registry distributions

Count fields, objects, collections, references, schemas, sections and metadata reuse.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 13.1.5.2. Report schema layouts, packed blocks and overflow

Fixed/variable fields, constraint coverage, dictionary/bit widths, outliers and storage fragmentation.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 13.1.5.3. Report snapshot/delta/cache/blob metrics

Shared/unique/reachable blocks, patch depth/edit bytes, hit/miss/eviction/prefetch, chunks and authentication coverage.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 13.1.5.4. Expose human-readable, JSON and CSV where appropriate

Version output schema and bound report size; no secret payload disclosure.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 13.1.6. Implement validation limits and safe partial diagnostics

Collect bounded independent errors where safe; stop at untrusted boundaries; never continue using corrupt offsets.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.1.7. Add exact report fixtures and schema-version compatibility tests

Compare byte accounting sum to stored length and distinguish logical/decoded size.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 13.2. Adaptive optimizer and lossless converter

**Implementation/evidence surface:** include/ddm/writer.hpp; src/profile_writer.cpp; tools/ddm-inspect.cpp.

#### 13.2.1. Provide bounded sequence repacking and existing UINT optimization

Current scope only; preserve supported logical values and report unsupported envelopes.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.2.2. Define semantic conversion contract

Preserve logical type, exact integer/decimal precision, raw absence, NULL, empty, meaningful order, stable identities, references, schema revisions and opaque extensions.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.2.3. Build compatibility matrix of supported source/target profiles and layouts

Only choose actually implemented and validated targets; reject unsupported or lossy transformations before output.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.2.4. Implement a dry-run conversion/optimization plan

Report candidate encoding, full byte estimate, access/write cost, memory and reason for rejection; no file writes in dry run.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.2.5. Implement profile-independent logical cursor and streaming conversion

Avoid full materialization when possible; bound staging and resolve registry/schema contexts.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.2.6. Implement workload-aware optimizer with Pareto objectives

Size, sequential/random latency, update amplification, memory and provider cost; user can pin profile or encoding.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 13.2.6.1. Expose optimization objectives

Minimum size, read speed, write speed, low memory, low latency, random access, sequential scan and balanced.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 13.2.6.2. Estimate metadata, payload, CPU, IO and mutation amplification

Report assumptions and measured evidence separately; no unsupported target candidates.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 13.2.6.3. Evaluate valid candidate Pareto frontier and honor explicit layout pin

Deterministic tie-break; allow dry run and explain why rejected.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 13.2.7. Verify semantic equivalence before atomic publication

Compare logical values and identities; preserve opaque extensions or reject; explicit lossy mode separate and documented.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.2.8. Add independent cross-profile conversion and optimizer oracle tests

Compare Standard/Schema/Packed/Container plus future profiles; include null/missing, nested values, refs and oversized metadata.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 13.3. CLI and public C++ API

**Implementation/evidence surface:** tools/ddm-inspect.cpp; include/ddm; docs/GETTING-STARTED.md.

#### 13.3.1. Expose installable DDM::Core and ddm-inspect CLI

CMake package and Make build; current API supports read/write subset and inspection.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.3.2. Complete public API for registries, schemas, values, references, storage and tools

Prefer reusable library functionality to CLI-only implementation; document ownership, errors, thread safety and complexity.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.3.3. Provide stable commands for inspect/analyze/validate/convert/optimize

Specify input/output paths, provider options, limits, dry-run, JSON reports and exit code contracts.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 13.3.4. Provide commands for registry/schema, section, key, record and range inspection
Use same public reader logic; distinguish missing from error and expose exact logical types.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
##### 13.3.4.1. Inspect SchemaDDM descriptors, stored row extents and growth as JSON
[DDM-82 evidence](docs/SCHEMA-INSPECTION.md) covers tools/ddm-inspect.cpp and tests/inspect.py.
##### 13.3.4.2. List, match and inspect verified schema catalog entries from the CLI
[DDM-84 evidence](docs/SCHEMA-CATALOG-CLI.md) covers tools/ddm-inspect.cpp and tests/inspect.py.
##### 13.3.4.3. Inspect ContainerDDM section directories and dependencies from the CLI
[DDM-85 evidence](docs/SECTION-INSPECTION.md) covers tools/ddm-inspect.cpp and tests/inspect.py.
##### 13.3.4.4. Inspect document-local field and custom type registries from the CLI
[DDM-86 evidence](docs/REGISTRY-INSPECTION.md) covers tools/ddm-inspect.cpp and tests/inspect.py.
##### 13.3.4.5. Inspect MAP keys and select pairs by position or typed identity from the CLI
[DDM-87 evidence](docs/MAP-INSPECTION.md) covers tools/ddm-inspect.cpp and tests/inspect.py.
##### 13.3.4.6. Inspect verified SchemaDDM record ranges across files from the CLI
[DDM-88 evidence](docs/SCHEMA-BATCH-CLI.md) covers tools/ddm-inspect.cpp, tests/inspect.py and the 13.3.4 command audit.
#### 13.3.5. Provide safe snapshot/delta/blob and migration operations
Require explicit output/overwrite and keys; validate before publishing; no implicit network or execution.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.
##### 13.3.5.1. Preview and publish verified SchemaDDM catalog migrations from the CLI
[DDM-83 evidence](docs/SCHEMA-MIGRATION-CLI.md) covers tools/ddm-inspect.cpp and tests/inspect.py.
##### 13.3.5.2. Publish verified BlobDDM byte and chunk edits from the CLI
[DDM-89 evidence](docs/BLOB-SPLICE-CLI.md) covers tools/ddm-inspect.cpp and tests/inspect.py.
#### 13.3.6. Define ABI/API evolution and language-binding boundary
Avoid host-specific wire assumptions; consider stable C ABI or binding adapters as separate reviewed work.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

## 14. Testing, performance and release
### 14.1. Verification: local tests, properties, fuzzing and fault injection
**Implementation/evidence surface:** tests; CMakeLists.txt; Makefile.
#### 14.1.1. Maintain existing binary, document, transform, integer, decimal, view, lazy, blob, revisions and CLI test infrastructure
Do not remove or weaken tests to make CI pass.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.1.2. Maintain parser fuzz target, sanitizers and installed consumer test
Existing infrastructure does not establish exhaustive safety.
**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.1.3. Build positive/negative tests per requirement and layout

Exact bytes plus logical values, zero/one/max, truncation at every structural boundary, corrupt lengths/offsets/types/flags.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.1.4. Add property tests for checked arithmetic, canonicalization, re-encoding and conversion

Deterministic seeds; compare mathematical/reference oracles; generated inputs obey budgets.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.1.5. Add dedicated fuzz targets for registry, schema, each profile, transform and mutation

Seed from independent fixtures; add regression corpus for every discovered bug.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.1.6. Add concurrency and ThreadSanitizer coverage

Cache, retained views, source/sink, mapping, publication and cancellation; deterministic synchronization.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.1.7. Add fault injection for storage, provider, allocation and stream IO

Test rollback, cleanup and no partial state publication under every relevant failure.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.1.8. Record coverage and gaps by requirement ID

Passing tests are necessary but do not prove independent interoperability.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 14.2. Independent conformance and compatibility

**Implementation/evidence surface:** ddm-conformance; .github/workflows/ci.yml; docs/IMPLEMENTATION-STATUS.md.

#### 14.2.1. Pin and execute independent corpus with provider configurations

Audit reports 126 executable scenarios per configuration; pin 7af0324d13546417cd1f9dce33b9e61286b3ecb75cbaa721a3eb154e920e5d37; not a complete profile result.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.2.2. Use independent CLI and installed C++ adapter

Exact fixtures and selected behavior checks exist; do not call same-core round trip independent.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.2.3. Provide positive and negative vectors for each supported mode and type

Hand-derived or independently produced bytes, expected values/errors/offsets, provenance and reviewed grammar.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 14.2.3.1. Add positive exact byte vectors for every reader layout

Independent provenance, expected logical values and metadata.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 14.2.3.2. Add malformed/truncated vectors for every structural boundary

Expected error category and offset; explicit provider-disabled outcomes.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 14.2.3.3. Add writer exact-byte fixtures independently of writer code

Same-core round trip remains separate evidence.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 14.2.4. Provide independent writer byte comparisons and cross-reader interoperability

Separate implementation writer from reader; report versions and provider capabilities.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.2.5. Test wire 1.0/1.1 version skew and unknown features

Legacy reader behavior, required feature rejection, opaque optional preservation and conversion.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.2.6. Publish per-profile read/write/validation evidence with explicit NOT_TESTED cells

No averaging of partial layouts; failures and blocked decisions remain open.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.2.7. Require reviewed report for each of nine v0.1.0 profiles

Include exact core/spec/corpus revisions, compiler/architecture/flags, results, compatibility scope and reviewer.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 14.3. Benchmarks and performance

**Implementation/evidence surface:** benchmarks/bench.cpp; benchmarks/README.md.

#### 14.3.1. Provide runnable benchmark executable

Existing harness is not evidence that any layout is faster.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.3.2. Measure stored bytes including all metadata, throughput and latency

Report dataset, count, width distribution, CPU, memory, OS, compiler, flags, repetitions and percentile method.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.3.3. Benchmark fixed/variable/width table/bitpack/FOR/RLE/dictionary/adaptive encodings

Use identical logical values and account for indexes and transforms.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.3.4. Benchmark Standard/Schema/Packed and future row/column profiles

Sequential scan, random lookup, projection, update, conversion and cold/warm cache.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.3.5. Benchmark full-copy vs block snapshots, byte vs semantic delta and buffered/lazy/mapped reads

Measure peak memory, I/O, amplification and fault recovery.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.3.6. Add regression baselines and reproducible workload generator

Do not claim numerical improvements without measured comparable results; investigate regressions.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 14.4. Build, distribution and release

**Implementation/evidence surface:** CMakeLists.txt; Makefile; release/release.json; scripts/release.py; .github/workflows.

#### 14.4.1. Maintain C++20 CMake/Make, installed package consumer and optional providers

Keep minimal build viable without OpenSSL/Zstd/LZ4/DEFLATE/mmap.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.4.2. Maintain Linux GCC/Clang, Windows MSVC, macOS, sanitizer, provider and conformance CI definitions

Current CI includes eight matrix jobs; do not equate workflow configuration with a newly observed pass.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.4.3. Maintain manifest-driven source candidate staging

Version v0.1.0; release notes and source packaging through existing workflow.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.4.4. Add AArch64, broader provider combinations and ThreadSanitizer coverage

Record actual run results, not configuration only.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.4.5. Add reproducible source ZIP/TAR.GZ checksums and install verification on supported platforms

Preserve license headers and distribution policy; no untracked artifacts.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.4.6. Run release.py check, readiness and gate on final candidate

Do not bypass gate, invent conformance report or publish without authorization.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 14.4.6.1. Run existing Make and CMake tests before and after change

make all test test-inspect; configure/build; ctest --output-on-failure; record real output.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 14.4.6.2. Run enabled/disabled provider matrices and installed consumer

Do not disable failing job or remove test to obtain a green run.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.

##### 14.4.6.3. Run manifest check, readiness and gate

python3 scripts/release.py check; readiness; gate; null report remains blocked.

**Verification:** record implementation and relevant independent or local test evidence for this subtask; keep its parent open until all siblings are complete.


#### 14.4.7. Review tested commit, spec/corpus pin, ancestry and release-only tree differences

Release notes must distinguish supported, partial, unsupported and untested behavior.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 14.4.8. Publish v0.1.0 only after authorized release and reviewed evidence

Source candidate is not public release; keep manifest null until genuine report.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.


## 15. Function and database integration

### 15.1. Function metadata, DDM-IR and runtime boundary

**Implementation/evidence surface:** ddm-spec/SOURCE.md sections 37–38; separate future runtime.

#### 15.1.1. Specify function and dependency registry metadata

Stable namespace, function ID/version, language/ABI, signature, capabilities and dependency identity; no implicit loading.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 15.1.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 15.1.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 15.1.2. Specify FUNCTION_REF and closure value framing

Bound captured values, references and dependencies; serialize data not native pointers.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 15.1.2.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 15.1.2.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 15.1.3. Implement inert metadata reader/writer and inspection

Opening or validating any DDM file must never execute code, resolve network resources or load native libraries.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

#### 15.1.4. Define universal/multi-language implementation selection contract

Versioned implementation alternatives, runtime capabilities, deterministic resolver and explicit consent; do not bundle an execution engine into core.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 15.1.4.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 15.1.4.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 15.1.5. Specify separate DDM-IR/runtime trust and sandbox integration

Execution limits, instruction validation, permissions and dependency verification belong to runtime repository.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 15.1.5.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 15.1.5.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 15.1.6. Add negative metadata and unknown required capability vectors

Test untrusted code payload is inert and resolver is never invoked by ordinary reader.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

### 15.2. Database integration boundary and long-term program

**Implementation/evidence surface:** ddm-spec/SOURCE.md sections 43–59; ddm-spec/ROADMAP-PROGRAM.md.

#### 15.2.1. Define stable storage interfaces for row, column, KV, LSM, graph, time-series and hybrid engines

Core provides bytes, descriptors, cursors, IDs and safe mutations; DB owns transactions and query semantics.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 15.2.1.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 15.2.1.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 15.2.2. Define database catalog interchange and schema evolution interface

Table/index/storage identities and versioned schemas use core registry contracts; no core-specific SQL policy.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 15.2.2.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 15.2.2.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 15.2.3. Define page/record manager and buffer pool integration

Bounded page reads, stable slots, dirty-page hooks and explicit lifecycle; DB owns eviction and transaction coordination.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 15.2.3.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 15.2.3.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 15.2.4. Define WAL/checkpoint/MVCC integration contract

Journal framing and snapshot IDs are reusable; isolation, locking, recovery, transaction visibility are DB responsibilities.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 15.2.4.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 15.2.4.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 15.2.5. Define index and scan interfaces for planner/executor

Expose ordering, statistics and capabilities; planner, binder, DDM query language and execution belong to separate DB layer.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 15.2.5.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 15.2.5.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 15.2.6. Define single-file and multi-file catalog/maintenance integration

Container and snapshot layouts can compose files; DB handles vacuum, backup, recovery and distributed concerns.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.

##### 15.2.6.1. Grammar or interface review

Record the exact field sequence, ID and width namespaces, applicability, unknown feature behavior, versioning and compatibility in the owning specification; interface-only contracts identify the external owner. Do not allocate numeric codes locally.

##### 15.2.6.2. Acceptance evidence

For a wire contract, provide reviewed valid and malformed fixtures with exact byte/offset expectations; for a cross-layer API, provide a bounded mock integration with explicit failure semantics. A proposal alone is not done.

#### 15.2.7. Require separate DB crash, concurrency, query correctness and runtime evidence

Do not mark core release blocked by speculative future DB features unless a current required core contract depends on them.

**Acceptance:** observable implementation or documented contract in the surface above, with bounded behavior and relevant positive/negative evidence. For wire changes, include versioned grammar and independent vectors; for planning-only items, record the reviewed decision without pretending code exists.


## Appendix A — Original master architecture brief (historical, not frozen wire grammar)

The following is the complete public [ddm-spec/SOURCE.md](https://github.com/YoungLionOrganization/ddm-spec/blob/main/SOURCE.md) retrieved for this architecture consolidation (blob `904b0db5e6d2c84c13c162af4f9bc812a426e004adab043eb39f15b83fdf9b19`). It retains the full byte examples, 20-profile design, database/runtime vision, engineering phases and manifesto for offline agent context. Its headings use the original source numbering, independent of the requirement IDs above. Earlier proposals are subordinate to the versioned grammar and current release gate described above. The source repository remains the authority for its subsequent changes.

---

# DDM — Dynamic Data Model
## Universal Binary Data Format, Storage Architecture, Runtime and Database Engine
### Master Architecture, Specification and Engineering Prompt

# 1. Project purpose and vision

Design and develop DDM (Dynamic Data Model), a high-performance, extensible, dynamic binary data standard independent of programming language, operating system, and processor architecture. Build a database technology on that standard.

DDM is intended to serve purposes beyond providing a binary alternative to JSON. It should serve as a universal data technology that defines the logical meaning of data, its types, physical widths, relationships, references, schemas, and metadata. It should also define functions where needed and storage architectures for different uses.

The goal is to bring the following capabilities under a common standard.

- General-purpose binary serialization.
- Dynamic and arbitrary-precision data types.
- Schema-based data storage.
- High-density binary data storage.
- Row-oriented data organization.
- Column-oriented data organization.
- Key-value storage.
- Graph and object relationships.
- Storage of large binary files.
- Persistent indexing.
- Time series.
- Multidimensional numerical data.
- Immutable data and snapshot systems.
- Incremental changes.
- Lazy loading and memory mapping.
- Portability of functions and data behavior.
- A standalone database engine with transaction support.
- Multiple physical data architectures in one file.

DDM must support different physical layouts for different purposes. All layouts must follow the same logical data model, type system, binary standard, and extensibility rules.

The project's priorities are low overhead, performance, security, portability, and support for dynamic data.

Use proven techniques from existing technologies where appropriate. Preserve DDM's architectural rules and avoid copying the design of an existing serialization format wholesale.

---

# 2. Project scope

The project should comprise the following independent components.

1. DDM Specification
2. DDM Core
3. DDM Binary Reader
4. DDM Binary Writer
5. DDM Type System
6. DDM Registry System
7. DDM Schema System
8. DDM Reference System
9. DDM Encoding System
10. DDM Profile System
11. DDM Storage Layer
12. DDM Function System
13. DDM Runtime and DDM-IR
14. DDM Analyzer
15. DDM Optimizer
16. DDM Converter
17. DDM Validator
18. DDM CLI
19. DDM Database Engine
20. DDM Query Language

The project must stand on its own. It must be possible to use it without any particular existing application or application-specific data modeling library.

The DDM standard must remain independent of any programming language's object model.

The reference implementation may use C++20 or a later standard if appropriate. The specification must define structures independently of the data structures particular to C++, Python, Rust, or any other language.

---

# 3. Architectural invariants

These rules define DDM. They must hold throughout development, including when optimizing for performance or simplifying implementation.

## 3.1. Logical type and physical width are independent

DDM MUST exclude separate logical data types such as the following.

```text
INT8
INT16
INT32
INT64
INT128

UINT8
UINT16
UINT32
UINT64
UINT128
```

DDM must define exactly two logical integer types.

```text
INT
UINT
```

Assign one Type ID to INT and one Type ID to UINT.

The Type ID must be independent of the number of bytes an integer occupies.

Example

```text
UINT, LENGTH = 1
UINT, LENGTH = 2
UINT, LENGTH = 3
UINT, LENGTH = 5
UINT, LENGTH = 17
UINT, LENGTH = 1000
```

All of these values share the same UINT type.

The same rule applies to INT.

Determine physical byte length from the VALUE's LENGTH field or from shared schema, block, column, array, or section metadata.

Supported widths must include 3, 5, 6, 7, 9, 11, 13, and other valid byte counts in addition to 1, 2, 4, and 8.

## 3.2. Dynamic growth

One of DDM's primary goals is to remove the representational limits of fixed-width integer systems.

Consider this value.

```text
UINT
LENGTH = 1
VALUE = 255
```

Adding 1 to this value must never yield 0.

The correct result is

```text
UINT
LENGTH = 2
VALUE = 256
```

Physical width must be able to grow while the type retains its identity.

Recording LENGTH alone cannot prevent arithmetic overflow.

DDM Core and the Runtime must meet these requirements.

- Use checked arithmetic.
- Check native integer operations for overflow.
- Switch to an arbitrary-precision representation when necessary.
- Prevent silent truncation.
- Prevent silent wraparound.
- Avoid signed overflow.
- Reject invalid native type conversions.

Implementations may store small integers in native processor types for performance. This implementation detail must preserve the binary standard's logical type system.

## 3.3. Avoid redundant metadata

Whenever the type of a VALUE has already been determined, DDM must omit repeated TYPE information.

In particular, the StandardDDM header must contain a Field Registry.

Example

```text
Field ID 01:
    Name = name
    Type = STRING

Field ID 02:
    Name = age
    Type = UINT

Field ID 03:
    Name = scope
    Type = LIST
```

Store these fields in the body in this form.

```text
ID | LENGTH | VALUE
```

The following structure is invalid for standard fields whose type is already known.

```text
ID | TYPE | LENGTH | VALUE
```

The ID already identifies the TYPE definition in the header.

Store TYPE only when the logical data type cannot be determined unambiguously from other metadata.

Example

```text
Heterogeneous list:

TYPE | LENGTH | VALUE
TYPE | LENGTH | VALUE
TYPE | LENGTH | VALUE
```

A homogeneous list uses a common type.

```text
COMMON_TYPE

LENGTH | VALUE
LENGTH | VALUE
LENGTH | VALUE
```

A homogeneous fixed-width list also shares the element length.

```text
COMMON_TYPE
COMMON_LENGTH

VALUE
VALUE
VALUE
```

DDM's metadata optimization follows this principle.

**When a higher level reliably defines a piece of information, lower levels must omit redundant copies.**

Apply this principle to TYPE, LENGTH, FIELD_ID, SCHEMA_ID, ENCODING_ID, and other metadata fields.

## 3.4. LENGTH must always be determinable

The decoder must be able to determine the exact physical boundaries of every VALUE.

LENGTH may appear immediately before the VALUE, or the decoder may derive it from any of the following.

- Schema field width.
- Common element width.
- Column descriptor.
- Offset table.
- Slot descriptor.
- Block descriptor.
- Chunk descriptor.
- Fixed record layout.
- Bit-width descriptor.
- Encoding metadata.

Each VALUE may omit an explicit LENGTH, provided its length remains unambiguous.

## 3.5. Avoid per-VALUE LENLEN

The general binary format must exclude this arrangement.

```text
ID | LENLEN | LEN | VALUE
```

The header or the relevant section descriptor must specify in advance how many bytes encode LEN itself.

Example

```text
ID_WIDTH = 1
LENGTH_WIDTH = 2
```

The standard field layout then becomes

```text
ID:     1 byte
LENGTH: 2 bytes
VALUE:  LENGTH bytes
```

Repeating metadata such as LENLEN for every VALUE is prohibited.

A specific optimized encoding may use self-terminating variable-length metadata if it defines that encoding separately and explicitly. The general DDM format must remain free of any mandatory per-value LENLEN field.

---

# 4. Conceptual layers of DDM

Divide the DDM architecture into these independent layers.

```text
DDM Specification
        |
        v
DDM Logical Data Model
        |
        v
DDM Type / Schema / Registry System
        |
        v
DDM Encoding System
        |
        v
DDM Physical Profiles
        |
        v
DDM Storage and Access Layer
        |
        +----------------------+
        |                      |
        v                      v
DDM Runtime               DDM Database
```

Each concept has a distinct responsibility.

| Concept | Responsibility |
|---|---|
| Type | Logical meaning of the data |
| Width | Physical width of the data in bytes |
| Encoding | Physical representation of a VALUE |
| Profile | Physical organization of the data |
| Codec | Transformation applied to binary data |
| Schema | Logical and physical field rules |
| Storage semantics | Mutation, immutability, versioning |
| Access policy | Eager, lazy, mapped, or streaming access |
| Runtime | Functions and executable behavior |
| Database engine | Queries, persistent storage, and transactions |

Example

```text
TYPE            = UINT
PROFILE         = COLUMNAR
ENCODING        = FRAME_OF_REFERENCE
WIDTH_POLICY    = BLOCK_ADAPTIVE
COMPRESSION     = ZSTD
ACCESS_POLICY   = LAZY
STORAGE_MODE    = IMMUTABLE
```

This combination retains the same logical data type.

Some combinations may be invalid. Define the permitted combinations in a compatibility matrix.

---

# 5. Universal DDM Type System

Develop a shared Type Registry for standard and custom DDM data types.

A Type ID must identify the meaning of a data type independently of its physical size.

## 5.1. Type ID groups

Preserve the following classification.

```text
0x0*  Basic types
0x1*  Dynamic / composite types
0x2*  Additional dynamic types, if required
Remaining IDs: Custom and extension types
```

Keep the basic type groups separate.

Confirm the precise numeric ID assignments when drafting the specification.

Consider the following initial assignments.

| Type ID | Name | Description |
|---|---|---|
| 0x00 | NULL | Absence of a value |
| 0x01 | BOOL | Boolean |
| 0x02 | INT | Signed arbitrary-precision integer |
| 0x03 | UINT | Unsigned arbitrary-precision integer |
| 0x04 | FLOAT | Floating-point |
| 0x05 | STRING | Encoded character sequence |
| 0x06 | BYTES | Raw binary |
| 0x07 | DECIMAL | Exact decimal number |
| 0x08 | TIMESTAMP | Temporal instant |
| 0x09 | DURATION | Temporal duration |
| 0x0A–0x0F | RESERVED | Future basic types |
| 0x10 | RECORD | Object keyed by Field ID |
| 0x11 | LIST | Ordered collection |
| 0x12 | MAP | Key-value collection |
| 0x13 | SET | Collection of unique elements |
| 0x14 | TUPLE | Positional composite data |
| 0x15 | REFERENCE | Object reference |
| 0x16 | FUNCTION_REF | Function reference |
| 0x17 | FUNCTION | Function definition |
| 0x18 | TENSOR | Multidimensional data |
| 0x19 | UNION | One of several alternative types |
| 0x1A | EXTENSION | Extensible data definition |

These assignments are an initial proposal.

Document the following for each new type.

- Logical meaning.
- Valid VALUE encodings.
- Minimum and maximum valid lengths.
- Nullability.
- Canonical representation.
- Equality semantics.
- Ordering semantics.
- Hash semantics.
- Whether it contains references or nested data.
- Compatibility with each profile.

## 5.2. INT encoding

Evaluate two's complement binary encoding for INT and define the chosen encoding precisely in the reference specification.

Little-endian is the proposed initial byte order.

```text
Value       LENGTH       Binary

0           1            00
127         1            7F
128         2            80 00
255         2            FF 00
-1          1            FF
-128        1            80
-129        2            7F FF
-256        2            00 FF
```

Dynamic and canonical encodings must remove redundant sign-extension bytes.

A fixed-width encoding must sign-extend the value to the physical width specified by the schema.

Signed integer comparison must account for numeric order. Ordinary byte sequence comparison is insufficient.

## 5.3. UINT encoding

Store UINT as an unsigned binary integer.

Examples

```text
0       -> 00
255     -> FF
256     -> 00 01
65536   -> 00 00 01
```

The value 18,446,744,073,709,551,616 has this encoding.

```text
00 00 00 00 00 00 00 00 01
```

Its LENGTH is 9 bytes.

Canonical encoding must remove redundant high-order zero bytes.

Define the canonical representation of zero explicitly. The initial proposal is a single `00` byte.

Converting a negative INT to UINT must never happen silently.

## 5.4. FLOAT encoding

Keep a single logical FLOAT Type ID across physical widths.

Use metadata to express the width, as in these examples.

```text
TYPE = FLOAT
ENCODING = IEEE754
BYTE_LENGTH = 4
```

Another width uses the same type.

```text
TYPE = FLOAT
ENCODING = IEEE754
BYTE_LENGTH = 8
```

The length of a FLOAT alone may be insufficient to determine all floating-point semantics.

Define each of the following explicitly.

- Exponent and mantissa layout.
- IEEE 754 conformance.
- NaN.
- Infinity.
- Signed zero.
- Subnormal values.
- Precision.
- Rounding policy.
- Canonical NaN policy.
- Alternative high-precision floating-point encodings.

Dynamic FLOAT widths do not guarantee an automatic, lossless increase in precision at every operation. Define an arithmetic precision policy separately.

## 5.5. DECIMAL encoding

Use DECIMAL particularly in systems that require exact decimal arithmetic.

One possible logical representation is

```text
VALUE = COEFFICIENT × 10^EXPONENT
```

Example

```text
12.345
COEFFICIENT = 12345
EXPONENT = -3
```

Both the coefficient and the exponent must support arbitrary-precision INT.

Specify the following.

- Scale.
- Precision.
- Canonical trailing-zero policy.
- Exact equality.
- Representation-preserving equality.
- Rounding mode.
- Overflow and resource limits.

DECIMAL and FLOAT are distinct logical types.

## 5.6. STRING encoding

Evaluate UTF-8 as the default text encoding for STRING and establish the default in the specification.

LENGTH must count encoded bytes, independently of the number of Unicode characters.

Examples

```text
Ali       = 3 bytes
YoungLion = 9 bytes
Çağ       = 5 bytes
🦁        = 4 bytes
```

A STRING may contain a `00` byte. General DDM storage must support strings independently of null termination.

Reject invalid UTF-8 explicitly or apply a separate validation policy defined in the specification.

Unicode normalization must never silently alter data.

Define STRING equality and collation rules separately at the database layer.

## 5.7. NULL, MISSING, and EMPTY

The following states must remain distinct.

```text
NULL
MISSING
EMPTY_STRING
EMPTY_LIST
EMPTY_MAP
ZERO
FALSE
```

Example

```text
NULL               -> TYPE NULL, LEN 0
Empty STRING       -> TYPE STRING, LEN 0
UINT zero          -> TYPE UINT, LEN 1, VALUE 00
```

Distinguish an absent schema field from a present field whose value is NULL.

Use a presence bitmap and a validity bitmap together when necessary.

---

# 6. Universal DDM File Header

Every DDM file must begin with a common bootstrap header so that a reader can recognize the format without prior knowledge of the file.

The header must provide the following information.

```text
Magic
Specification version
Profile ID
Profile version
Feature flags
Root mode
Byte order
ID width
TYPE width
LENGTH width
REFERENCE width
OFFSET width
Header length
Section directory information
Registry descriptors
Required feature information
Optional extensions
```

Require only the metadata a given file needs. Small files should support a minimal header, and more complex files should support an extensible header.

## 6.1. Bootstrap header

The decoder must know the necessary widths before reading variable-width metadata.

Certain fields in the initial header must therefore have fixed, predefined layouts.

An initial draft layout follows.

```text
Offset  Size  Field

0       4     Magic
4       1     Major version
5       1     Minor version
6       1     Profile ID
7       1     Base flags
8       1     ID_WIDTH
9       1     TYPE_WIDTH
10      1     LENGTH_WIDTH
11      1     REF_WIDTH
12      1     OFFSET_WIDTH
13      1     Root / options
14      2     Header length
```

The initial header occupies 16 bytes in total.

Example

```text
44 44 4D 00
01 00
01
00
01 01 02 01 02
00
10 00
```

This bootstrap layout is a draft. Consider the following when preparing the final specification.

- Support for extended Profile IDs.
- Profile version.
- Support for large headers.
- Header checksum.
- A distinction between required and optional features.
- Registry offsets.
- Section directory offset.
- Metadata namespaces.
- Header extension framing.

Headers may exceed 16 bytes. Keep header overhead to the amount needed.

## 6.2. Metadata widths

The following widths must be independent of one another.

```text
ID_WIDTH
TYPE_WIDTH
LENGTH_WIDTH
REF_WIDTH
OFFSET_WIDTH
```

Define additional width categories as needed.

```text
COUNT_WIDTH
SCHEMA_ID_WIDTH
PROFILE_ID_WIDTH
FUNCTION_ID_WIDTH
PAGE_ID_WIDTH
TRANSACTION_ID_WIDTH
SEQUENCE_WIDTH
```

Give a metadata category a separate width only when needed. Categories may share a width where appropriate and safe.

Metadata widths may be 1, 2, 3, 4, 5, 6, 8, or any other valid number of bytes.

Example

```text
ID_WIDTH = 1
TYPE_WIDTH = 1
LENGTH_WIDTH = 3
REF_WIDTH = 5
OFFSET_WIDTH = 6
```

TYPE_WIDTH describes the width of the type identifier. The VALUE has its own width.

LENGTH_WIDTH and the actual LENGTH are likewise independent.

## 6.3. Section-specific metadata

In ContainerDDM and segment-based DDM files, each section must be able to specify its own metadata widths.

Example

```text
Global Header
    Default ID_WIDTH = 2
    Default LENGTH_WIDTH = 4

Section 01
    Profile = STANDARD
    ID_WIDTH = 1
    LENGTH_WIDTH = 2

Section 02
    Profile = COLUMNAR
    ID_WIDTH = 2
    LENGTH_WIDTH = 3

Section 03
    Profile = BLOB
    OFFSET_WIDTH = 8
    LENGTH_WIDTH = 6
```

Section overrides must preserve the validity and unambiguous meaning of the global header.

Define metadata inheritance rules explicitly.

---

# 7. Registry System

Create a registry system to avoid storing the same DDM metadata repeatedly.

Consider the following registry categories.

```text
Field Registry
Type Registry
Schema Registry
Object Registry
Reference Registry
Function Registry
Dependency Registry
Encoding Registry
Profile Registry
Codec Registry
Resource Registry
```

Small, simple files need only a subset of the registries.

Include only the registries in use.

## 7.1. Field Registry

The Field Registry associates a field ID with its name and type.

Example

```text
ID  NAME        TYPE

01  name        STRING
02  age         UINT
03  scope       LIST
04  permissions LIST
05  account     RECORD
```

The Field Registry must also support the following optional metadata.

```text
Nullable
Optional
Default value
Logical constraints
Child schema reference
Container mode
Common element type
Allowed types
Preferred encoding
Field aliases
Version metadata
```

Individual fields may omit metadata that does not apply to them.

When the Field Registry maps a field ID to a known type, omit TYPE from the body.

Define a registry scoping mechanism that supports the following.

- A file-wide field registry.
- Section-local registry.
- Schema-local registry.
- Nested record context.
- Registry inheritance and overrides.

For example, ID 01 can identify different fields in two record schemas. The decoder must resolve the ID from its context.

Check for registry collisions, invalid IDs, and duplicate field definitions.

## 7.2. Type Registry

Custom types must have their own logical definitions.

Example

```text
Custom type: Color

Fields:
    red   UINT
    green UINT
    blue  UINT
    alpha UINT
```

The physical widths in this example are

```text
red:   1 byte
green: 1 byte
blue:  1 byte
alpha: 1 byte
```

Each component of Color uses the same standard UINT type.

A custom type must support definitions for the following.

- Stable type identity.
- Type namespace.
- Type version.
- Base representation.
- Schema.
- Constraints.
- Validation.
- Canonical representation.
- Serialization behavior.
- Optional function references.
- Optional dependency metadata.

The header must support the physical widths of custom type IDs.

Prevent collisions between global built-in IDs and file-local custom IDs.

## 7.3. Schema Registry

The Schema Registry defines reusable record and collection structures.

A schema may contain the following information.

```text
SCHEMA_ID
SCHEMA_VERSION
FIELD_COUNT

For each field:
    FIELD_ID
    LOGICAL_TYPE or FIELD_REGISTRY_REF
    REQUIRED / OPTIONAL
    NULLABLE
    DEFAULT_VALUE
    ENCODING
    WIDTH
    WIDTH_POLICY
    CONSTRAINTS
```

The schema may omit TYPE when the Field Registry already determines it unambiguously.

Support separate schemas for the logical data and its physical layout.

## 7.4. Object and Reference Registry

The reference system must work without native memory pointers.

References may be resolved using any of the following.

- Object ID.
- Section ID + Object ID.
- Page ID + Slot ID.
- Content hash.
- Relative offset.
- External resource identity.

A physical offset and a logical Object ID serve distinct purposes.

Logical references must remain valid when objects move.

Handle dangling references, invalid references, duplicate object IDs, and cyclic references as distinct cases.

---

# 8. StandardDDM root modes

StandardDDM must support roots beyond key-value records.

Support all three root modes described below.

## 8.1. Field root

The root consists entirely of fields.

```text
ROOT_MODE = FIELD

BODY:
    FIELD_COUNT

    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
```

Read TYPE from the header.

## 8.2. List root

The root may itself be a list.

```text
ROOT_MODE = LIST

BODY:
    LIST_DESCRIPTOR
    LIST_PAYLOAD
```

A list may be heterogeneous or homogeneous.

Heterogeneous list:

```text
TYPE | LENGTH | VALUE
TYPE | LENGTH | VALUE
TYPE | LENGTH | VALUE
```

Homogeneous variable-width list:

```text
COMMON_TYPE
COUNT

LENGTH | VALUE
LENGTH | VALUE
LENGTH | VALUE
```

Homogeneous fixed-width list:

```text
COMMON_TYPE
COMMON_WIDTH
COUNT

VALUE
VALUE
VALUE
```

Elements must omit any TYPE and LENGTH already supplied by the shared descriptor.

## 8.3. Mixed root

The root must be able to contain both fields and list content.

```text
ROOT_MODE = MIXED

FIELD_SECTION
LIST_SECTION
```

Each section must provide its own count, length, and required descriptor information.

Consider a separate ordered mixed layout when the relative order of fields and list items is meaningful.

An ordered mixed layout must define exactly how to distinguish a field from a list item.

The decoder must be able to parse input unambiguously.

## 8.4. Nested containers

DDM must support nested structures such as the following.

```text
RECORD
    LIST
        UINT
        STRING
        LIST
            BOOL
            MAP
            TUPLE
        RECORD
            REFERENCE
```

Each nested container must define its boundaries and supply the required type context.

A field in a RECORD may obtain its TYPE from the registry.

An element in a LIST may obtain its TYPE from a common element descriptor or from per-item metadata in a heterogeneous list.

Within a MAP, keys and values may each independently be homogeneous or heterogeneous in type.

A TUPLE may omit repeated TYPE information when the schema determines the type at each position.

---

# 9. Complete StandardDDM binary example

Consider the following binary example as a baseline test vector.

Logical data

```text
name  = "Ali"
age   = 20
scope = "read"
```

Registry:

```text
01 = name,  STRING
02 = age,   UINT
03 = scope, STRING
```

This example uses the following settings.

```text
ID_WIDTH = 1
TYPE_WIDTH = 1
LENGTH_WIDTH = 2
REF_WIDTH = 1
OFFSET_WIDTH = 2
BYTE_ORDER = LITTLE_ENDIAN
```

Minimal registry entry layout

```text
FIELD_ID | TYPE_ID | NAME_LENGTH | NAME_BYTES
```

Registry binary:

```text
03 00

01 05 04 00 6E 61 6D 65
02 03 03 00 61 67 65
03 05 05 00 73 63 6F 70 65
```

The registry occupies 26 bytes including the entry count.

Including the example's 16-byte bootstrap header, the header size is

```text
16 + 26 = 42 bytes
```

Header length:

```text
2A 00
```

Body:

```text
03 00

01 03 00 41 6C 69
02 01 00 14
03 04 00 72 65 61 64
```

All fields omit TYPE in the body.

The body occupies 19 bytes.

The complete minimal example file occupies

```text
42 + 19 = 61 bytes
```

Complete example

```text
44 44 4D 00 01 00 01 00
01 01 02 01 02 00 2A 00

03 00

01 05 04 00 6E 61 6D 65
02 03 03 00 61 67 65
03 05 05 00 73 63 6F 70 65

03 00

01 03 00 41 6C 69
02 01 00 14
03 04 00 72 65 61 64
```

This example applies to the selected minimal header and registry grammar.

Regenerate the test vectors if the final specification changes the header framing.

---

# 10. List encodings in detail

The logical LIST type must have a single Type ID.

The following physical list layouts must all use that same LIST Type ID.

```text
HETEROGENEOUS
HOMOGENEOUS_VARIABLE
HOMOGENEOUS_FIXED
HOMOGENEOUS_OFFSET
HOMOGENEOUS_BLOCK_ADAPTIVE
SCHEMA_RECORD_SEQUENCE
```

These modes are LIST layout or encoding metadata.

## 10.1. Heterogeneous list

Logical data

```text
[UINT(255), STRING("Ali"), INT(-129)]
```

Item payload:

```text
03 01 00 FF
05 03 00 41 6C 69
02 02 00 7F FF
```

TYPE is necessary because each item may have a different type.

The container descriptor must supply the item count and indicate heterogeneous mode.

## 10.2. Homogeneous variable-width list

Logical data

```text
[255, 256, 65536]
```

Descriptor:

```text
ELEMENT_TYPE = UINT
MODE = HOMOGENEOUS_VARIABLE
COUNT = 3
```

Payload:

```text
01 00 FF
02 00 00 01
03 00 00 00 01
```

Elements omit TYPE because they share the same type.

## 10.3. Homogeneous fixed-width list

Descriptor:

```text
ELEMENT_TYPE = UINT
ELEMENT_WIDTH = 3
COUNT = 3
```

Payload:

```text
FF 00 00
00 01 00
00 00 01
```

Each item omits both TYPE and LENGTH.

## 10.4. Homogeneous offset list

Logical data

```text
["Ali", "YoungLion", "Çağ"]
```

Descriptor:

```text
ELEMENT_TYPE = STRING
COUNT = 3
OFFSET_WIDTH = 2
```

Offset table:

```text
00 00
03 00
0C 00
11 00
```

Payload:

```text
41 6C 69
59 6F 75 6E 67 4C 69 6F 6E
C3 87 61 C4 9F
```

Compute the LENGTH of an element as follows.

```text
OFFSET[i + 1] - OFFSET[i]
```

The offset table must contain N+1 entries.

Two equal consecutive offsets can represent an empty STRING.

NULL requires a separate validity bitmap.

## 10.5. MAP and TUPLE optimizations

A MAP descriptor must be able to specify the following properties independently.

```text
KEY_TYPE_MODE
COMMON_KEY_TYPE
KEY_WIDTH_POLICY

VALUE_TYPE_MODE
COMMON_VALUE_TYPE
VALUE_WIDTH_POLICY
```

For example, if all keys are STRING and all values are UINT, TYPE can be omitted from individual entries.

The type at each TUPLE position can be predetermined.

```text
Position 0: STRING
Position 1: UINT, WIDTH = 3
Position 2: BOOL
```

In this case, individual elements omit TYPE.

The specification must define equality, hashing, and uniqueness rules for SET.

---

# 11. DDM Schema System

The schema system must define data types and physical storage rules independently.

Example schema

```yaml
schema_id: 1
version: 1

fields:
  - id: 1
    name: user_id
    type: UINT
    encoding: FIXED_WIDTH
    byte_length: 3
    width_policy: GROW

  - id: 2
    name: age
    type: UINT
    encoding: FIXED_WIDTH
    byte_length: 1

  - id: 3
    name: name
    type: STRING
    encoding: INLINE_LENGTH
    length_width: 2

  - id: 4
    name: balance
    type: INT
    encoding: VARIABLE_WIDTH
```

The schema system must support the following features.

- Required fields.
- Optional fields.
- Nullable fields.
- Default values.
- Logical type constraints.
- Minimum and maximum values.
- Minimum and maximum encoded lengths.
- Fixed-width policy.
- Variable-width policy.
- Dynamic growth policy.
- Custom constraints.
- Nested schemas.
- Union types.
- Schema inheritance when needed.
- Field aliases.
- Field addition.
- Field removal.
- Field renaming.
- Schema migration.
- Schema versioning.
- Backward compatibility.
- Forward compatibility.
- Physical layout migration.

Preserve field IDs across schema migrations wherever possible.

Immediately reusing a deleted field's ID for a different logical field is hazardous. Define ID reuse rules explicitly.

## 11.1. Logical schema and physical schema

Example

```text
Logical:
    id = UINT
    name = STRING

Physical Layout Version 1:
    id WIDTH = 2
    name INLINE_LENGTH

Physical Layout Version 2:
    id WIDTH = 3
    name OFFSET_TABLE
```

The physical layout may evolve while the logical schema stays the same.

A physical optimization must therefore be possible without incrementing the logical schema version.

## 11.2. Width overflow policy

Support the following policies.

```text
STRICT
VALUE_GROW
BLOCK_GROW
SCHEMA_GROW
OVERFLOW_REF
RELOCATE
NEW_SEGMENT
```

When a value exceeds the current width, both decoder and writer must prevent silent truncation.

For example, writing 16,777,216 to a 3-byte UINT field requires 4 bytes.

The policy determines which action to take.

- Reject the operation with an explicit error.
- Create a new physical schema.
- Create a new block.
- Relocate the record.
- Use overflow storage.
- Convert the field to a variable-width encoding.

Older records must remain readable using their own layout metadata.

---

# 12. Variable-length data storage

Develop reusable encoding methods for STRING, BYTES, dynamic INT and UINT, nested RECORD, LIST, and other variable-length values.

## 12.1. Inline Length

```text
LENGTH | VALUE
```

Omit TYPE when the context already determines it.

This layout is simple.

Without an offset index, random access may require scanning preceding records.

## 12.2. Offset Table

```text
OFFSET[0]
OFFSET[1]
...
OFFSET[N]

VALUE_PAYLOAD
```

The length of a VALUE is the difference between its two bounding offsets.

Offsets must be nondecreasing and stay within the payload boundaries.

## 12.3. Width Table

```text
WIDTH[0]
WIDTH[1]
...
WIDTH[N-1]

VALUE_PAYLOAD
```

Store the lengths separately from the payload.

A prefix sum, checkpoint, or auxiliary offset index can support random access.

## 12.4. Fixed Capacity

```text
ACTUAL_LENGTH
RESERVED_CAPACITY_BYTES
```

Example

```text
Capacity = 8
Actual length = 3
Value = Ali
```

Binary:

```text
03 00 | 41 6C 69 00 00 00 00 00
```

Distinguish padding from actual data.

## 12.5. Dictionary Encoding

Store each distinct repeated value only once in the dictionary.

```text
00 -> admin
01 -> user
02 -> moderator
```

Payload:

```text
00 01 01 02 01 00 01 01
```

The context can determine the TYPE and LENGTH of a dictionary entry.

The dictionary index width is independent of the data's Type ID.

## 12.6. Overflow Reference

Values that exceed a given capacity may reside in a separate overflow block.

The inline descriptor must explicitly distinguish an inline VALUE from a reference to an external block.

```text
MODE_INLINE
MODE_OVERFLOW_REF
```

Overflow storage is especially important for RowPageDDM, KeyValueDDM, and DDM DB.

## 12.7. Chunked Value

A large VALUE can use the following structure.

```text
TOTAL_LOGICAL_LENGTH
CHUNK_COUNT
CHUNK_DIRECTORY
CHUNK_PAYLOADS
```

Each chunk must allow independent access and, when required, independent compression.

## 12.8. Small Value Optimization

Small values may fit directly in a descriptor, avoiding a separate allocation or external block.

Specify the inline capacity and the actual LENGTH explicitly.

---

# 13. DDM Encoding Registry

Encoding IDs and Type IDs must remain distinct.

Evaluate the following methods and develop a reusable encoding library.

| Encoding | Purpose |
|---|---|
| RAW | Basic binary representation |
| FIXED_WIDTH | Fixed element width |
| VARIABLE_WIDTH | Dynamic element width |
| INLINE_LENGTH | LENGTH immediately before the VALUE |
| OFFSET_TABLE | Table of offsets |
| WIDTH_TABLE | Table of lengths |
| DICTIONARY | Repeated values |
| RLE | Run-length encoding |
| DELTA | Differences between values |
| DELTA_OF_DELTA | Differences between successive differences |
| BITPACK | Bit-level encoding |
| BITMAP | Presence and validity |
| SPARSE | Sparse data |
| PREFIX | Shared prefix |
| FRONT_CODING | Optimization for sorted strings |
| ZIGZAG | Signed integer transformation |
| VARINT | Variable-length numeric encoding |
| BLOCK_ADAPTIVE | Block-specific width |
| FIXED_CAPACITY | Slot with room for growth |
| OVERFLOW_REF | External value reference |
| CHUNKED | Chunk-based storage |
| SMALL_INLINE | Inline small value |
| TILED | Tile-based storage |
| FRAME_OF_REFERENCE | Common numeric base |
| CANONICAL | Deterministic representation |

These methods include encodings, layout strategies, metadata techniques, and transformations.

Classify each method appropriately in the final registry.

Encodings may be combined.

Example

```text
UINT
    -> FRAME_OF_REFERENCE
    -> BITPACK
    -> COMPRESSION
```

Another possible combination uses STRING.

```text
STRING
    -> DICTIONARY
    -> RLE
    -> COMPRESSION
```

The decoding order must be precise and verifiable.

Global Encoding IDs and profile-local encoding IDs must be free of collisions.

---

# 14. DDM Physical Profiles

Design DDM to make at least these twenty architectures available to users.

Architectures may share binary decoders.

Some may be physical layouts, others composite storage profiles, storage semantics, or access policies.

Define the intended use and binary behavior of each.

| Profile | Proposed ID |
|---|---|
| StandardDDM | 0x01 |
| SchemaDDM | 0x02 |
| PackedDDM | 0x03 |
| RowPageDDM | 0x04 |
| ColumnarDDM | 0x05 |
| KeyValueDDM | 0x06 |
| IndexDDM | 0x07 |
| SortedRunDDM | 0x08 |
| JournalDDM | 0x09 |
| EventDDM | 0x0A |
| GraphDDM | 0x0B |
| ImmutableDDM | 0x0C |
| DeltaDDM | 0x0D |
| LazyDDM | 0x0E |
| MappedDDM | 0x0F |
| BlobDDM | 0x10 |
| SparseDDM | 0x11 |
| TimeSeriesDDM | 0x12 |
| TensorDDM | 0x13 |
| ContainerDDM | 0x14 |

These Profile ID assignments are provisional.

Profile IDs and Type IDs occupy distinct namespaces.

Prepare the following for each profile.

- Specification.
- Binary grammar.
- Header and descriptor.
- Hexadecimal example.
- Read algorithm.
- Write algorithm.
- Mutation algorithm.
- Overflow behavior.
- Validation rules.
- Random access characteristics.
- Memory consumption.
- Compatibility.
- Benchmark.
- Advantages and disadvantages.
- Real-world use cases.

---

# 15. StandardDDM

StandardDDM is the general-purpose DDM architecture designed for maximum flexibility.

Its basic binary field layout follows.

```text
HEADER:
    Field Registry
    Type Registry, if needed
    Root descriptor

BODY:
    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
```

Omit TYPE from the body if the Field Registry determines it.

For a dynamic or union field, store a runtime type discriminator only if necessary.

Example

```text
Field 01 = name, STRING

01 03 00 41 6C 69
```

```text
Field 02 = age, UINT

02 01 00 14
```

The width of a VALUE in StandardDDM may vary by record.

When a new field definition is needed, update the registry or create a registry extension segment.

StandardDDM must support the following.

- Heterogeneous records.
- Nested records.
- Homogeneous lists.
- Heterogeneous lists.
- Maps.
- Sets.
- Tuples.
- Custom types.
- References.
- Optional schema validation.
- Unknown optional field preservation.
- Field lookup.
- Streaming decode.
- Optional index.

StandardDDM can support mutations without guaranteeing an in-place update for every operation.

Options include rewriting the file, appending a segment, or relocating data.

---

# 16. SchemaDDM

SchemaDDM stores recurring data structures using a shared schema.

Example

```text
Schema 01:
    Field 01: UINT, WIDTH = 3
    Field 02: UINT, WIDTH = 1
    Field 03: STRING, INLINE_LENGTH
```

Record:

```text
00 01 00 | 14 | 03 00 | 41 6C 69
```

The record decodes to

```text
Field 01 = 256
Field 02 = 20
Field 03 = Ali
```

Individual records omit the Field ID and TYPE.

Fixed fields also omit LENGTH because the schema supplies it.

Variable fields may use INLINE_LENGTH, OFFSET_TABLE, FIXED_CAPACITY, or OVERFLOW_REF.

SchemaDDM must support different record layouts.

- Fixed-width record.
- Variable-width record.
- Fixed prefix + variable tail.
- Offset-indexed record.
- Nullable record.
- Sparse optional record.
- Hybrid dynamic fields.
- Versioned record.

In particular, evaluate a layout with a fixed prefix and a variable tail.

Example

```text
RECORD HEADER
FIXED FIELDS
VARIABLE FIELD DIRECTORY
VARIABLE DATA
```

Readers can access fixed fields directly by offset.

Readers can locate variable fields through the directory.

---

# 17. PackedDDM

PackedDDM aims to maximize binary density and minimize repeated metadata.

## 17.1. Fixed-width sequence

```text
ELEMENT_TYPE = UINT
ELEMENT_WIDTH = 3
COUNT = 4
```

Payload:

```text
0A 00 00
14 00 00
00 01 00
00 00 01
```

The shared descriptor supplies TYPE and LENGTH for every element.

Random access:

```text
offset = payload_start + index * element_width
```

## 17.2. Variable-width sequence

```text
ELEMENT_TYPE = UINT
COUNT = 4
```

Payload:

```text
01 00 0A
01 00 14
02 00 00 01
03 00 00 00 01
```

## 17.3. Block-adaptive sequence

Divide a collection into multiple blocks.

```text
BLOCK 0:
    TYPE = UINT
    WIDTH = 1
    COUNT = 1000

BLOCK 1:
    TYPE = UINT
    WIDTH = 2
    COUNT = 1000

BLOCK 2:
    TYPE = UINT
    WIDTH = 3
    COUNT = 1000
```

If collection-wide metadata supplies TYPE, omit it from the individual blocks.

One large VALUE must never force the entire collection to adopt a wider representation.

## 17.4. FixedRecordArray

Records with the same fixed-width schema must be storable as one contiguous binary array.

```text
RECORD_WIDTH = 12
RECORD_COUNT = N

RECORD_0
RECORD_1
RECORD_2
...
```

Schema offsets give access to the fields within a record.

Investigate PackedDDM optimizations for SIMD, cache locality, sequential scanning, and memory mapping.

Develop safe decoding algorithms for non-native widths such as 3 or 5 bytes.

---

# 18. RowPageDDM

Optimize RowPageDDM for disk-based record management and the OLTP storage engine of DDM DB.

Use slotted pages.

```text
PAGE START
+---------------------------+
| Page Header               |
+---------------------------+
| Slot Directory            |
| Slot 0: Offset, Length    |
| Slot 1: Offset, Length    |
+---------------------------+
| Free Space                |
+---------------------------+
| Record Payloads           |
+---------------------------+
PAGE END
```

Page size must be configurable.

Example page sizes

```text
4 KiB
8 KiB
16 KiB
32 KiB
64 KiB
```

Support sizes beyond these examples.

A page header may contain the following information.

```text
PAGE_ID
PAGE_TYPE
PAGE_VERSION
PAGE_GENERATION
SLOT_COUNT
FREE_SPACE_START
FREE_SPACE_END
PAGE_LSN
CHECKSUM
FLAGS
```

Slot directory:

```text
RECORD_OFFSET
RECORD_LENGTH
SLOT_GENERATION
SLOT_FLAGS
```

Record:

```text
SCHEMA_REFERENCE
RECORD_METADATA
FIELD_PAYLOAD
```

Simplified 32-byte page example

```text
0000: 01 01 02 00 10 00 16 00
0008: 16 00 05 00 1B 00 05 00
0010: 00 00 00 00 00 00
0016: 01 00 01 00 14
001B: 01 01 01 00 19
```

The first 8 bytes form the header. The next 8 bytes form the slot directory.

Slot identity must survive record relocation.

When a STRING or UINT grows, follow these steps.

1. Check the current slot capacity.
2. Check the free space on the page.
3. Relocate the record if necessary.
4. Update the slot offset.
5. Use an overflow page if needed.
6. Preserve referential integrity.
7. Update transaction and recovery metadata.

Develop mechanisms for page compaction, fragmentation management, free-space maps, and vacuuming.

---

# 19. ColumnarDDM

ColumnarDDM must organize physical storage by column.

Example data

```text
id       name      age
1        Ali       20
256      Ece       NULL
65536    Çağ       21
```

Logical schema

```text
id:   UINT
name: STRING
age:  UINT, nullable
```

Physical column descriptors:

```text
id:
    TYPE = UINT
    ENCODING = FIXED_WIDTH
    WIDTH = 3

name:
    TYPE = STRING
    ENCODING = OFFSET_TABLE

age:
    TYPE = UINT
    ENCODING = FIXED_WITH_VALIDITY
    WIDTH = 1
```

If the schema determines TYPE, the column directory may omit it.

A self-describing column section may include an independent TYPE definition. Determine whether one is needed from the context in which the section must be read.

## 19.1. Columnar layout

```text
COLUMNAR HEADER

SCHEMA_REFERENCE
COLUMN_COUNT
ROW_COUNT

COLUMN_DIRECTORY
    FIELD_ID
    ENCODING
    WIDTH
    OFFSET
    LENGTH

COLUMN_BLOCKS
```

A column descriptor may include TYPE or TYPE_REFERENCE when needed.

## 19.2. UINT column

```text
TYPE = UINT
WIDTH = 3
COUNT = 3

01 00 00
00 01 00
00 00 01
```

The payload occupies 9 bytes.

Individual values omit TYPE and WIDTH.

## 19.3. STRING column

```text
VALUES:
    Ali
    Ece
    Çağ
```

Offset table:

```text
00 00 03 00 06 00 0B 00
```

Data:

```text
41 6C 69
45 63 65
C3 87 61 C4 9F
```

The offset table occupies 8 bytes and the STRING data occupies 11 bytes.

The total is 19 bytes.

## 19.4. Nullable UINT column

```text
VALUES:
    20
    NULL
    21
```

Validity bitmap:

```text
00000101
```

Hexadecimal:

```text
05
```

Data:

```text
14 00 15
```

Complete payload

```text
05 14 00 15
```

The `00` in the NULL slot must never be interpreted as a VALUE.

## 19.5. Complete ColumnarDDM binary example

Each column descriptor in this example includes a TYPE field so that it can be read independently.

Local encoding codes

```text
01 = FIXED_WIDTH
02 = OFFSET_TABLE
03 = FIXED_WITH_VALIDITY
```

Column header:

```text
01
03 00
03 00
```

Column directory:

```text
01 03 01 03 00 20 00 09 00
02 05 02 00 00 29 00 13 00
03 03 03 01 00 3C 00 04 00
```

Each directory entry has this layout.

```text
FIELD_ID | TYPE | ENCODING | WIDTH | OFFSET | LENGTH
```

Payload:

```text
0000: 01 03 00 03 00 01 03 01 03 00 20 00 09 00 02 05
0010: 02 00 00 29 00 13 00 03 03 03 01 00 3C 00 04 00
0020: 01 00 00 00 01 00 00 00 01 00 00 03 00 06 00 0B
0030: 00 41 6C 69 45 63 65 C3 87 61 C4 9F 05 14 00 15
```

The total is 64 bytes.

This size excludes the global header and registries.

An optimized, schema-dependent version of this example may omit the TYPE fields from the column directory as well.

## 19.6. Row groups

It must be possible to store one million records across multiple column blocks.

```text
ROW_GROUP 0
    id WIDTH = 1

ROW_GROUP 1
    id WIDTH = 2

ROW_GROUP 2
    id WIDTH = 3

ROW_GROUP 3
    id WIDTH = 4
```

The logical column type remains UINT across all groups.

Each row group may carry its own encoding and compression metadata.

ColumnarDDM must support the following features.

- Column projection.
- Predicate pushdown.
- Zone maps.
- Block-level minimum and maximum.
- Null counts.
- Dictionary statistics.
- Vectorized scanning.
- Late materialization.
- Column pruning.
- Adaptive integer width.
- Variable-width STRING.
- Nested columns.
- List columns.
- Optional field bitmap.
- Block compression.
- Immutable column blocks.
- Update delta blocks.
- Compaction.

For nested LIST and RECORD columns, define the parent-child relationships for offsets, presence, and validity.

Updating a variable-width STRING must be possible without rewriting the entire file. Evaluate block-level replacement or delta storage.

---

# 20. KeyValueDDM

KeyValueDDM must optimize direct access to a VALUE by key.

A key can have types other than STRING.

Valid key types may include:

```text
STRING
INT
UINT
BYTES
TUPLE
Supported custom canonical types
```

Example of a heterogeneous key-value entry:

```text
KEY_TYPE | KEY_LENGTH | KEY
VALUE_TYPE | VALUE_LENGTH | VALUE
```

Binary:

```text
05 01 00 61 | 03 01 00 FF
05 01 00 62 | 03 02 00 00 01
```

Omit TYPE when a shared descriptor determines the key and VALUE types.

KeyValueDDM may include the following components:

```text
HASH_DIRECTORY
BUCKETS
KEY_VALUE_BLOCKS
OVERFLOW_STORAGE
FREE_SPACE_MANAGER
```

Resolving a hash collision requires checking logical key equality as well as comparing hashes.

When a value grows, the implementation may relocate it or use an append-only update.

Develop a persistent hash table with dynamic resizing, bucket splitting, and collision management.

---

# 21. IndexDDM

IndexDDM must represent persistent index data structures.

Evaluate the following index types and integrate them into a common Index Profile infrastructure:

```text
BTree
BPlusTree
Hash
Inverted
Bitmap
Composite
Prefix
Spatial
Vector
NestedPath
Unique
```

Example of a B+ tree leaf:

```text
KEY_TYPE = UINT
KEY_WIDTH = 3
ENTRY_COUNT = 3

01 00 00 | 01
00 01 00 | 04
00 00 01 | 06
```

Each entry has this layout:

```text
KEY | RECORD_REFERENCE
```

The metadata specifies the common key type and width, so individual keys carry no TYPE or LENGTH prefix.

Variable-width keys may use an offset table or length-prefixed entries.

IndexDDM must support:

- Internal nodes.
- Leaf nodes.
- Node splitting.
- Node merging.
- Root replacement.
- Range scans.
- Duplicate keys.
- Unique keys.
- Composite keys.
- Prefix compression.
- Posting lists.
- Stable record references.
- Index checksums.
- Index versioning.
- Transaction visibility.
- Recovery.

Do not sort integers by directly comparing their little-endian byte sequences lexicographically.

The comparator must understand the logical data type.

Different physical widths for the same UINT value must compare as logically equal.

Example:

```text
01
01 00
01 00 00
```

All three encodings represent the UINT value 1.

---

# 22. SortedRunDDM

SortedRunDDM is an immutable sorted segment format for LSM trees and log-structured storage engines.

Architecture:

```text
Mutable MemTable
        |
        v
Immutable MemTable
        |
        v
SortedRunDDM Segment
        |
        v
Compaction
```

Each segment may contain:

```text
RUN_HEADER
DATA_BLOCKS
SPARSE_INDEX
BLOOM_FILTER
BLOCK_STATISTICS
FOOTER
```

Example entry:

```text
KEY_LENGTH | KEY | SEQUENCE | OPERATION
VALUE_TYPE | VALUE_LENGTH | VALUE
```

The key type may come from a shared descriptor.

Support both PUT and DELETE operations.

A delete may use a tombstone.

Define version ordering explicitly.

Compaction must:

- Merge older versions.
- Preserve versions required by active snapshots.
- Avoid discarding tombstones prematurely.
- Be crash-safe.
- Update the manifest atomically.

Prepare benchmarks for read amplification, write amplification, and space amplification.

---

# 23. JournalDDM

Use JournalDDM for DDM DB's crash recovery and durability infrastructure.

Use append-only, framed journal records.

Example:

```text
LSN | TX_ID | OPERATION | LENGTH | PAYLOAD | CHECKSUM
```

Operation types:

```text
BEGIN
INSERT
UPDATE
DELETE
COMMIT
ABORT
CHECKPOINT
PAGE_UPDATE
COMPENSATION
```

Simplified binary fragment:

```text
64 00 00 | 07 | 01 | 00 00
65 00 00 | 07 | 02 | 05 00 | 2A 03 01 00 14
66 00 00 | 07 | 03 | 00 00
```

The implementation must precisely define:

- Record framing.
- Journal version.
- Transaction identity.
- Target record or page identity.
- Undo and redo information.
- Checksums.
- Truncated record detection.
- Segment sequence.
- Flush ordering.

JournalDDM alone provides no transaction guarantees.

Design the recovery algorithm in conjunction with the transaction manager, the durable commit policy, and the operating system's flush behavior.

---

# 24. EventDDM

EventDDM stores the application's logical events.

Keep JournalDDM and EventDDM separate.

JournalDDM serves physical or logical database recovery.

EventDDM records domain event history.

Example:

```text
InitialValue = 100
ValueAdded   = 20
ValueRemoved = 5
```

Binary event fragment:

```text
EVENT_ID | OBJECT_REF | TYPE | LENGTH | VALUE

01 01 03 01 00 64
02 01 03 01 00 14
03 01 03 01 00 05
```

Omit TYPE when the event schema specifies the event payload type in advance.

EventDDM must be able to support:

- Event ordering.
- Event ID.
- Aggregate identity.
- Timestamp.
- Event schema version.
- Snapshot.
- Replay.
- Idempotency metadata.
- Retention policy.

Replay must avoid arbitrary external side effects.

---

# 25. GraphDDM

GraphDDM must represent data as an object graph.

Objects must be able to reference each other, and GraphDDM must support cyclic graphs.

```text
OBJECT 01 -> OBJECT 02
OBJECT 02 -> OBJECT 01

OBJECT 01 -> OBJECT 03
OBJECT 02 -> OBJECT 03
```

Object Registry:

```text
01 = Object A
02 = Object B
03 = Shared Object C
```

Edge Registry:

```text
01 = FRIEND
02 = MEMBER_OF
```

Edge payload:

```text
01 01 02
02 01 01
01 02 03
02 02 03
```

Entry:

```text
SOURCE_REF | EDGE_TYPE | TARGET_REF
```

Evaluate the following features for GraphDDM:

- Directed edges.
- Undirected edges.
- Edge properties.
- Node properties.
- Shared object identity.
- Cyclic references.
- Adjacency lists.
- Adjacency blocks.
- CSR/CSC-style layouts.
- Reverse adjacency index.
- Graph traversal.
- Referential integrity.
- Deleted object policy.
- Lazy reference resolution.
- Garbage collection.

To construct a cyclic graph, the decoder may establish object identities first and then resolve references.

Reference resolution must avoid exhausting the stack through recursion.

---

# 26. ImmutableDDM

ImmutableDDM must provide immutable data blocks and a snapshot architecture.

Updating a VALUE leaves its previous value intact.

```text
ROOT VERSION 1
    REF A
    REF B

ROOT VERSION 2
    REF C
    REF B
```

Both versions may share the unchanged block B.

ImmutableDDM may support:

```text
COPY_ON_WRITE
CONTENT_ADDRESSING
MERKLE_TREE
SNAPSHOTS
DEDUPLICATION
VERSIONED_ROOTS
```

Canonical encoding is particularly important here.

The same logical UINT value may have different physical widths.

When calculating a logical content hash, normalize these encodings to the same canonical representation.

Distinguish the hash of the physical bytes from the logical content hash.

Explicitly specify the cryptographic hash algorithm ID and the digest length.

A hash alone provides neither a digital signature nor proof of authenticity.

Garbage collection must preserve active snapshots and references.

---

# 27. DeltaDDM

DeltaDDM must store only data that has changed.

Example:

```text
BASE:
    health = 100
    gold = 255
    name = Ali

DELTA:
    gold = 256
    name = YoungLion
```

Patch operations:

```text
SET
REMOVE
INSERT
REPLACE
ADD
SUBTRACT
MERGE
MOVE
```

When the Field Registry provides TYPE, omit it from the SET operation.

Example:

```text
01 02 02 00 00 01
01 03 09 00 59 6F 75 6E 67 4C 69 6F 6E
```

Entry:

```text
OPERATION | FIELD_ID | LENGTH | VALUE
```

DeltaDDM must distinguish the following cases:

```text
SET NULL
REMOVE FIELD
UNCHANGED
SET EMPTY
```

When applying a patch, verify the base identity or base hash.

Never apply a delta to the wrong base.

Implement delta chain limits, snapshot generation, conflict detection, and atomic patch application.

---

# 28. LazyDDM

Design LazyDDM to load data on demand.

Distinguish the following concepts:

```text
LAZY_STORAGE
LAZY_COMPUTATION
```

Lazy storage reads an existing VALUE from disk when needed.

Lazy computation evaluates a function or expression to produce a VALUE when needed.

Example descriptor:

```text
FIELD_ID
MODE
LOCATION or FUNCTION_REFERENCE
```

Mode:

```text
INLINE
OFFSET_AND_LENGTH
OBJECT_REFERENCE
COMPUTED_FUNCTION_REFERENCE
CHUNKED_REFERENCE
```

When the registry provides the field type, omit TYPE from the descriptor.

The following profiles must support lazy loading:

```text
StandardDDM
SchemaDDM
ColumnarDDM
PackedDDM
GraphDDM
BlobDDM
ContainerDDM
```

Opening a LazyDDM file must be possible without loading every VALUE into RAM.

Implement memory budgeting, cache eviction, prefetching, and dependency-aware cache invalidation.

Executing computed fields requires explicit permission.

---

# 29. MappedDDM

MappedDDM represents binary layouts suitable for memory-mapped file access.

Never store native memory pointers in the file.

Use the following fields instead:

```text
RELATIVE_OFFSET
LENGTH
ALIGNMENT
```

Memory mapping must be compatible with the following physical layouts:

- Fixed-width sequences.
- FixedRecordArray.
- Column blocks.
- Offset-indexed STRING.
- Tensor blocks.
- Immutable objects.
- Read-only pages.

Never cast non-native widths, such as a three-byte integer, directly to a native integer pointer.

Distinguish zero-copy byte access from zero-copy native typed access.

Define:

- Mapping lifetime.
- Read-only and writable mappings.
- File truncation behavior.
- Page alignment.
- Endianness conversion.
- Safe bounds.
- Concurrent file modification.
- Reference invalidation.
- Platform abstraction.
- Buffer ownership.

Direct typed access may be unavailable for compressed or encrypted blocks.

It must be possible to combine memory mapping as an access policy with other DDM profiles.

---

# 30. BlobDDM

Optimize BlobDDM for large BYTES, STRING, or encoded resource payloads.

Architecture:

```text
BLOB_DESCRIPTOR
CHUNK_DIRECTORY
CHUNK_PAYLOADS
```

Blob descriptor:

```text
LOGICAL_TYPE
TOTAL_LOGICAL_LENGTH
CHUNK_COUNT
CHUNK_SIZE_POLICY
CODEC
CONTENT_METADATA
```

Example of an eight-byte blob:

```text
DE AD BE EF AA BB CC DD
```

Chunk directory:

```text
00 00 | 03 00
03 00 | 03 00
06 00 | 02 00
```

Payload:

```text
DE AD BE
EF AA BB
CC DD
```

Each chunk may carry:

```text
OFFSET
STORED_LENGTH
LOGICAL_LENGTH
OPTIONAL_CHECKSUM
CODEC_REFERENCE
```

Distinguish the stored length from the logical length.

Evaluate the following features for BlobDDM:

- Streaming read.
- Streaming write.
- Partial read.
- Random access.
- Independent chunk compression.
- Optional authenticated encryption.
- Content hashing.
- Deduplication.
- External resource reference.
- Large file support.

---

# 31. SparseDDM

Develop SparseDDM for data structures in which most values are default or empty.

Example:

```text
[0, 0, 0, 256, 0, 0, 0, 1000, 0, 0]
```

Descriptor:

```text
TYPE = UINT
VALUE_WIDTH = 2
LOGICAL_COUNT = 10
STORED_COUNT = 2
DEFAULT_VALUE = 0
```

Payload:

```text
03 00 | 00 01
07 00 | E8 03
```

Each entry has this layout:

```text
INDEX | VALUE
```

Evaluate the following layouts for SparseDDM:

```text
COORDINATE
BITMAP
CSR
CSC
RUN_BASED
DEFAULT_EXCEPTIONS
SPARSE_TENSOR
```

Distinguish DEFAULT VALUE, MISSING VALUE, and NULL.

Select sparse encoding only when it saves space.

The optimizer must analyze cost using density, index width, and VALUE width.

---

# 32. TimeSeriesDDM

TimeSeriesDDM must optimize time-based measurements and events.

Example:

```text
Timestamp   Value

1000        20
1060        21
1120        25
1180        22
```

Descriptor:

```text
TIME_UNIT = SECOND
BASE_TIMESTAMP = 1000
INTERVAL = 60
COUNT = 4
VALUE_TYPE = UINT
VALUE_WIDTH = 1
```

Value payload:

```text
14 15 19 16
```

Timestamp:

```text
timestamp(i) = base + i * interval
```

Irregular time intervals may use deltas:

```text
BASE = 1000
DELTAS = [60, 70, 60]
```

Evaluate the following features for TimeSeriesDDM:

- Fixed interval.
- Irregular interval.
- Delta timestamps.
- Delta-of-delta timestamps.
- Time partitioning.
- Time range queries.
- Block statistics.
- Out-of-order insertion.
- Retention.
- Downsampling.
- Missing samples.
- Multiple measurements.
- Adaptive integer width.
- Floating-point compression.

Explicitly define the metadata for the timestamp unit and epoch.

Support signed timestamps and pre-epoch values.

---

# 33. TensorDDM

Develop TensorDDM for multidimensional numerical data structures.

Keep the element type independent of its physical width.

Example matrix:

```text
1  256   2
3  1000  4
```

Descriptor:

```text
ELEMENT_TYPE = UINT
ELEMENT_WIDTH = 2
RANK = 2
SHAPE = [2, 3]
LAYOUT = ROW_MAJOR
```

Payload:

```text
01 00 00 01 02 00
03 00 E8 03 04 00
```

TensorDDM must be able to support these layouts:

```text
ROW_MAJOR
COLUMN_MAJOR
STRIDED
TILED
BLOCK_ADAPTIVE
SPARSE
RAGGED
```

Each tile may use a different physical width.

The logical element type must remain the same.

Tensor metadata may include:

- Shape.
- Rank.
- Stride.
- Element type.
- Element width.
- Layout.
- Alignment.
- Quantization metadata.
- Scale.
- Zero point.
- Tile shape.
- Sparse index.
- Compression.

Use safe arithmetic for tensor shape products and stride calculations.

DDM can store arbitrary-width integers. Do not assume that hardware can process every width directly.

GPU interoperability must use a separate physical compatibility layer.

---

# 34. ContainerDDM

ContainerDDM must combine all DDM architectures within a single file.

```text
UNIVERSAL HEADER
SECTION DIRECTORY
REGISTRIES

SECTION 01 -> StandardDDM
SECTION 02 -> SchemaDDM
SECTION 03 -> PackedDDM
SECTION 04 -> ColumnarDDM
SECTION 05 -> BlobDDM
SECTION 06 -> IndexDDM
SECTION 07 -> GraphDDM
SECTION 08 -> JournalDDM
```

A section descriptor may include:

```text
SECTION_ID
PROFILE_ID
PROFILE_VERSION
FLAGS
OFFSET
STORED_LENGTH
LOGICAL_LENGTH
WIDTH_CONFIGURATION
ENCODING_REFERENCE
CODEC_REFERENCE
REGISTRY_REFERENCE
CHECKSUM
```

Small sections must be able to use a minimal descriptor.

Simplified example with two sections:

```text
SECTION_COUNT:
02 00

DIRECTORY:
01 01 0E 00 06 00
02 03 14 00 08 00
```

Section 01 StandardDDM payload:

```text
01 00
01 01 00 14
```

The payload occupies 6 bytes. The registry identifies field 01 as UINT.

Section 02 PackedDDM payload:

```text
03
01 00
03 00
01 02 03
```

The payload occupies 8 bytes.

Directory offsets are relative to the start of the container payload.

Total size of the container payload:

```text
2 + 12 + 6 + 8 = 28 bytes
```

ContainerDDM must support:

- Independent section access.
- Section-local width configuration.
- Section-local registries.
- Shared registries.
- Cross-section references.
- Section replacement.
- Section append.
- Section compression.
- Section encryption.
- Section checksum.
- Nested containers within safe limits.
- Unknown optional section skipping.
- Required section validation.
- Lazy access.
- Streaming.
- Directory placement at the front or in the footer.
- Crash-safe root publication.

Cross-section references must remain valid after section relocation.

---

# 35. Distinguishing profiles, storage semantics, and access policies

Present the twenty profiles to users as meaningful architectural choices.

Use independent, reusable layers in the core design.

Example:

```text
Physical Profile = COLUMNAR

Storage Semantics = IMMUTABLE

Access Policy = MAPPED

Encoding = BLOCK_ADAPTIVE

Compression = NONE
```

The following combinations must be possible:

```text
GraphDDM + Immutable
PackedDDM + Mapped
ColumnarDDM + Lazy
SchemaDDM + Compressed
RowPageDDM + Checksummed
BlobDDM + Encrypted
SortedRunDDM + Immutable
ContainerDDM + Versioned
```

Do not create a new Profile ID for each combination.

A profile preset system may be provided.

A preset may combine several independent configuration settings.

---

# 36. Managing metadata and VALUE overflow

DDM has two distinct growth problems.

## 36.1. VALUE width overflow

Example:

```text
UINT WIDTH = 1
VALUE = 255

ADD 1

REQUIRED WIDTH = 2
VALUE = 256
```

The profile and width policy must determine how to handle the overflow.

## 36.2. Metadata width overflow

Example:

```text
LENGTH_WIDTH = 1
Maximum representable length = 255
```

A one-byte LENGTH_WIDTH cannot represent the length of a 256-byte STRING.

In this case, consider:

- Header migration.
- Section-specific width override.
- New segment.
- Chunking.
- Explicit alternative metadata encoding.

Never silently change the width in the global header.

Existing binary data must remain readable using its original width.

## 36.3. Arithmetic safety

Avoid the following unsafe check in the decoder:

```cpp
if (offset + length > file_size) {
    return ERROR;
}
```

After verifying host type conversions, use subtraction-based bounds checks or checked arithmetic instead.

```cpp
if (offset > file_size ||
    length > file_size - offset) {
    return ERROR;
}
```

Check all of the following operations:

```text
OFFSET + LENGTH
COUNT * WIDTH
HEADER_SIZE + BODY_SIZE
INDEX * STRIDE
SHAPE PRODUCT
ALLOCATION SIZE
DECOMPRESSION SIZE
```

The format may support arbitrary-precision values without requiring a decoder to allocate unlimited RAM.

Treat resource limits and format capacity as separate concepts.

---

# 37. DDM Function System

DDM must be able to store portable behavior definitions alongside VALUEs when needed.

The function system must be independent of any particular programming language's callable representation.

Evaluate these function categories:

```text
UniversalFunction
IRFunction
WASMFunction
NativeFunction
ExternalFunction
ExpressionFunction
LazyFunction
RemoteFunction
FunctionRef
```

Distinguish the logical function type, implementation type, and execution policy.

## 37.1. Function Registry

A function must be able to carry the following metadata:

```text
FUNCTION_ID
FUNCTION_NAME
FUNCTION_VERSION
PARAMETERS
RETURN_TYPE
SIGNATURE
IMPLEMENTATION_COUNT
DEPENDENCIES
CAPABILITIES
EXECUTION_POLICY
```

It must be possible to store implementations of one function in multiple programming languages.

Example:

```text
FUNCTION: add

SIGNATURE:
    a: INT
    b: INT
    return: INT

IMPLEMENTATIONS:
    DDM-IR
    C++
    Rust
    WASM
```

The runtime may select an implementation it supports and has authorization to execute.

All implementations of a function must meet the same logical contract.

Do not assume that language-specific native code runs on every platform.

## 37.2. Dependency Registry

It must be possible to declare function dependencies.

```text
LANGUAGE
LANGUAGE_VERSION
RUNTIME
LIBRARY
LIBRARY_VERSION
ABI
PLATFORM
ARCHITECTURE
RESOURCE_REFERENCE
CONTENT_HASH
```

Dependencies may use version constraints when needed.

Opening a file must never automatically download dependencies from the internet or execute them.

## 37.3. FunctionRef

A FunctionRef must avoid storing the entire function again at each use.

```text
FUNCTION_REF -> Function Registry entry
```

A RECORD field, a LIST item, a computed schema field, or another function may carry a FunctionRef.

Define precise rules for FunctionRef identity and version binding.

## 37.4. Closure

A closure may carry:

```text
FUNCTION_REFERENCE
CAPTURED_VALUES
CAPTURED_REFERENCES
CAPTURE_MODE
```

The captured environment must consist of portable DDM VALUEs.

Never serialize arbitrary native memory pointers or process-local state.

---

# 38. DDM-IR and Runtime

Develop DDM-IR as a language-independent intermediate representation.

Universal functions must follow the same logical rules across platforms.

Example:

```text
FUNCTION add(a: INT, b: INT) -> INT

LOAD_ARG 0
LOAD_ARG 1
ADD
RETURN
```

Evaluate these opcode categories:

```text
CONSTANT
LOAD
STORE
ARITHMETIC
COMPARISON
BOOLEAN
BITWISE
CONTROL_FLOW
CALL
RETURN
COLLECTION
RECORD
REFERENCE
CONVERSION
ERROR_HANDLING
```

The runtime must support arbitrary-precision integer operations.

Example:

```text
UINT(255) + UINT(1) = UINT(256)
```

The physical width must be able to grow automatically.

The runtime must provide:

- Bytecode verification.
- Type checking.
- Stack or register validation.
- Instruction budget.
- Memory budget.
- Recursion limit.
- Execution deadline.
- Capability enforcement.
- Dependency validation.
- Deterministic execution mode.
- Error handling.

File parsing and function execution must be separate stages.

Default behavior:

```text
OPEN FILE:
    Parse only.

EXECUTE FUNCTION:
    Explicit authorization required.
```

By default, DDM functions must have no access to:

```text
File system
Network
Shell
Process spawning
Native library loading
Credentials
Host memory
```

Grant permissions through an explicit capability model and enforce them in the runtime.

---

# 39. DDM Compression, Encryption, and Integrity

Compression, encryption, and integrity operations must be independent of the logical Type ID.

Example:

```text
TYPE = STRING
ENCODING = DICTIONARY
COMPRESSION = ZSTD
ENCRYPTION = NONE
```

Create a codec registry.

Evaluate suitable compression algorithms:

```text
NONE
LZ4
ZSTD
DEFLATE
```

These algorithms need not all be mandatory runtime dependencies.

The basic DDM Core must work without compression.

Each compressed block must carry:

```text
STORED_LENGTH
LOGICAL_LENGTH
COMPRESSION_CODEC
CODEC_PARAMETERS
```

Encrypted blocks must use authenticated encryption.

Key management must have security policies independent of the file format.

Ensure nonce uniqueness and verify authentication tags.

Distinguish checksums from cryptographic authentication.

Possible integrity mechanisms include:

```text
CRC32C
Cryptographic hash
Authenticated encryption
Digital signature
Merkle root
```

A checksum can detect corruption. It cannot guarantee authenticity against an attacker.

---

# 40. Canonical Encoding

DDM must be able to map the same logical VALUE to a deterministic representation.

Canonical encoding is used for:

```text
Content hash
Deduplication
Unique index
Digital signature
Deterministic serialization
Cross-platform equality
```

Canonical rules:

- Minimal integer representation.
- Signed integer sign-extension policy.
- Deterministic field order in order-insensitive records.
- Map key ordering.
- Set element ordering.
- NaN canonicalization policy.
- Signed zero policy.
- DECIMAL trailing-zero policy.
- String normalization policy.
- Registry identity.
- Custom type identity.

Canonical hashing of cyclic graphs containing references requires a separate design.

Do not assume an ordinary recursive hash can safely hash every graph.

Keep the canonical logical hash separate from the physical binary hash.

---

# 41. DDM Optimizer

The DDM Optimizer must be able to choose the profile, encoding, and physical width appropriate to the data's intended use.

Properties to analyze:

```text
Dataset size
Field count
Schema stability
Type distribution
Integer magnitude distribution
String repetition
String length distribution
Null density
Default density
Read/write ratio
Random access requirement
Sequential scan requirement
Available memory
Disk characteristics
Mutation frequency
Reference density
Compression potential
```

Optimization targets:

```text
MINIMUM_SIZE
MAXIMUM_READ_SPEED
MAXIMUM_WRITE_SPEED
LOW_MEMORY
LOW_LATENCY
FAST_RANDOM_ACCESS
FAST_SEQUENTIAL_SCAN
BALANCED
```

The optimizer must vary its profile recommendations according to the data.

Example:

```text
Repeated structured records:
    SchemaDDM

Large analytical dataset:
    ColumnarDDM

Write-heavy key-value data:
    SortedRunDDM

Large homogeneous numbers:
    PackedDDM

Mostly empty values:
    SparseDDM

Large binary payload:
    BlobDDM
```

A deterministic option must make the optimizer's choice reproducible.

The optimizer report must include:

```text
Selected profile
Selected encoding
Estimated physical size
Metadata cost
Expected access characteristics
Compatibility restrictions
Conversion warnings
```

The optimizer must avoid lossy conversions by default.

If a conversion to a profile is impossible, return an explicit error or use a lossy conversion explicitly selected by the user.

---

# 42. DDM Analyzer, Validator, and Converter

Develop independent tools for DDM.

The analyzer must be able to display:

```text
File header
Format version
Profile
Root mode
Registry contents
Section list
Physical offsets
Logical values
Metadata size
Payload size
Compression ratio
Type distribution
Schema distribution
Reference graph
```

The validator must perform the following checks:

```text
Magic validation
Version validation
Header validation
Width validation
Registry validation
Section bounds
Field consistency
Type validation
Length validation
Schema validation
Reference validation
Checksum validation
Encoding validation
Resource limits
```

The converter must consider the following conversions:

```text
Standard -> Schema
Schema -> Packed
RowPage -> Columnar
Columnar -> Standard
Packed -> Sparse
Sparse -> Packed
Graph -> Reference-preserving standard representation
Container -> Individual sections
```

Each conversion may apply to only a subset of datasets.

Validate conversions for logical type preservation, references, NULL/MISSING, collection ordering, and custom types.

---

# 43. DDM Database Engine — Overall vision

DDM DB must be a standalone database engine.

Its responsibilities must extend beyond opening a large StandardDDM file and loading every record into RAM.

It must have a full database engine architecture.

```text
DDM DATABASE
    |
    +-- Query Layer
    |     Parser
    |     Binder
    |     Optimizer
    |     Planner
    |     Executor
    |
    +-- Transaction Layer
    |     Transaction Manager
    |     Lock Manager
    |     MVCC
    |     Recovery
    |
    +-- Catalog Layer
    |     Databases
    |     Tables
    |     Schemas
    |     Indexes
    |     Functions
    |
    +-- Storage Engines
    |     Row Engine
    |     Columnar Engine
    |     Key-Value Engine
    |     LSM Engine
    |     Graph Engine
    |     Time-Series Engine
    |
    +-- Storage Foundation
          Page Manager
          Record Manager
          Buffer Pool
          Journal
          Free Space Manager
          File Manager
```

DDM DB must preserve the logical type system of DDM Core.

Do not introduce new logical types such as UINT8, UINT16, or INT64 specifically for DDM DB.

Each table must be able to select its physical storage profile.

---

# 44. Database Catalog

The Database Catalog must be persistent and versioned.

Store the following metadata.

```text
DATABASE_ID
TABLE_ID
TABLE_NAME
SCHEMA_ID
SCHEMA_VERSION
STORAGE_ENGINE
ROOT_REFERENCE
INDEX_REFERENCES
CONSTRAINTS
STATISTICS
```

The catalog itself may use SchemaDDM, RowPageDDM, or other suitable DDM profiles.

The System Catalog must represent the following concepts.

```text
Databases
Namespaces
Tables
Columns
Logical types
Physical layouts
Indexes
Constraints
Sequences
Transactions
Functions
Views
Permissions
Statistics
```

Catalog changes must be transaction-safe.

The catalog and stored data must remain consistent with each other after a database crash.

---

# 45. DDM DB storage engines

## 45.1. Row Storage Engine

Base storage profile

```text
RowPageDDM
```

Optimize this engine for OLTP workloads.

Required operations

```text
INSERT
UPDATE
DELETE
POINT LOOKUP
RANGE SCAN
PRIMARY INDEX
SECONDARY INDEX
```

## 45.2. Columnar Storage Engine

Base storage profile

```text
ColumnarDDM
```

Optimize this engine for OLAP, aggregation, and analytical scans.

Required capabilities

```text
Column projection
Predicate pushdown
Vectorized execution
Row groups
Dictionary encoding
Zone maps
Delta updates
Compaction
```

## 45.3. Key-Value Storage Engine

Base storage profile

```text
KeyValueDDM
```

Target low-latency exact lookups.

## 45.4. LSM Storage Engine

Base storage profiles

```text
SortedRunDDM
JournalDDM
```

Optimize this engine for write-heavy workloads.

It may use a memtable, immutable segments, Bloom filters, and compaction.

## 45.5. Graph Storage Engine

Base storage profiles

```text
GraphDDM
IndexDDM
```

Use this engine to traverse nodes, edges, and relationships.

## 45.6. Time-Series Storage Engine

Base storage profiles

```text
TimeSeriesDDM
ColumnarDDM
```

Support timestamp range queries, retention, and time partitioning.

## 45.7. Hybrid storage

Different tables in a single database must be able to use different storage engines.

Example

```text
users         -> RowPageDDM
analytics     -> ColumnarDDM
sessions      -> KeyValueDDM
event_logs    -> SortedRunDDM
relationships -> GraphDDM
measurements  -> TimeSeriesDDM
attachments   -> BlobDDM
```

The first release need not deliver transaction support for every storage engine at once.

Design the common storage interface and transaction contract from the outset.

An unsupported cross-engine transaction must never silently proceed with partial atomicity.

---

# 46. Page Manager

The Page Manager manages physical pages on disk.

Responsibilities

```text
Allocate page
Read page
Write page
Free page
Extend file
Validate checksum
Resolve page identity
Manage page generation
Track free space
```

A page ID can differ from its physical offset.

A page directory or page mapping can support relocation.

Page types

```text
DATA_PAGE
INDEX_PAGE
OVERFLOW_PAGE
CATALOG_PAGE
FREE_PAGE
LOB_PAGE
MANIFEST_PAGE
```

Page allocation and free-space management must be crash-safe.

A generation number can reduce the risk of stale references when a page is reused.

Handle torn pages, partial writes, and checksum mismatches.

---

# 47. Record Manager

The Record Manager manages logical record identities and physical storage locations.

Required operations

```text
INSERT RECORD
UPDATE RECORD
DELETE RECORD
READ RECORD
RELOCATE RECORD
SCAN RECORDS
RESOLVE RECORD_ID
```

Give records stable identities.

Example

```text
RecordID
    Logical object identity

PhysicalLocation
    File / Segment
    Page ID
    Slot ID
    Generation
```

A growing record may move to a different page.

Preserve its logical identity so indexes and references remain valid.

Manage the row schema and the physical layout version separately.

---

# 48. Buffer Pool and Cache

DDM DB must be able to operate without loading all data into RAM.

The Buffer Pool must manage disk pages in memory.

Features

```text
Page frames
Pin / unpin
Dirty page tracking
Eviction policy
Prefetch
Background flushing
Memory budget
Read-ahead
```

Evaluate LRU, CLOCK, or other suitable replacement algorithms.

Cache categories

```text
Page cache
Schema cache
Catalog cache
Index cache
Decoded value cache
Query plan cache
Column block cache
```

Define explicit rules for cache invalidation.

Flushing dirty pages must respect WAL ordering rules.

---

# 49. Transaction System

DDM DB must provide working transaction mechanisms.

Transaction lifecycle

```text
BEGIN
ACTIVE
PREPARE, if required
COMMIT
ABORT
RECOVERY
```

ACID properties

```text
Atomicity
Consistency
Isolation
Durability
```

Document in detail which mechanism provides each property.

Test the following scenarios in particular.

- Multiple record mutations.
- Updating a record and its index.
- Catalog mutation.
- Constraint enforcement.
- A transaction left incomplete by a crash.
- Rollback.
- Savepoints.
- Commit failure.
- Disk full.
- Interrupted write.

If cross-engine transactions are required, design a common transaction coordinator.

Each storage engine must have an explicit contract for commit and rollback.

---

# 50. WAL and Recovery

DDM DB may use write-ahead logging (WAL) based on JournalDDM.

Write-ahead rule

Before writing a change to a persistent data page, make the WAL record required for that change durable.

Acknowledge a commit only after the commit record is durable as required by the selected durability policy.

Recovery

```text
Open database
    |
Read recovery metadata
    |
Validate journal
    |
Identify relevant transactions
    |
Redo required operations
    |
Undo or discard incomplete work
    |
Restore consistency
```

Depending on the chosen algorithm, recovery may use undo/redo or copy-on-write.

Document the decisions on steal/no-steal and force/no-force buffer policies.

Consider ARIES-style recovery if appropriate.

A checkpoint may include the following information.

```text
Checkpoint LSN
Active transactions
Dirty pages
Durable state information
```

Rotate or truncate the WAL only after verifying that recovery, snapshots, and replication no longer require the old records.

Crash recovery tests must be able to interrupt the process at every possible write boundary.

---

# 51. MVCC and Concurrency

DDM DB must support multiple readers and writers.

If MVCC is implemented, each record version may carry an appropriate subset of the following metadata.

```text
BEGIN_VERSION
END_VERSION
CREATING_TRANSACTION
DELETING_TRANSACTION
PREVIOUS_VERSION_REF
```

Define snapshot visibility rules precisely.

Evaluate each isolation level separately.

```text
READ COMMITTED
SNAPSHOT ISOLATION
SERIALIZABLE
```

Distinguish snapshot isolation from serializable isolation.

Test concurrency anomalies such as write skew, phantom reads, lost updates, and dirty reads.

Concurrency mechanisms may include the following.

```text
Transaction locks
Row locks
Page latches
Index latches
Deadlock detection
Lock timeout
Version visibility
```

MVCC must allow old versions to be reclaimed.

Vacuum or garbage collection must preserve versions that active snapshots still need.

---

# 52. DDM DB Index Engine

Build the database index system on IndexDDM.

Supported logical index types

```text
PRIMARY
SECONDARY
UNIQUE
COMPOSITE
NESTED_PATH
FULL_TEXT
RANGE
HASH
BITMAP
```

Example path for a nested index

```text
profile.address.city
```

Preserve DDM's nested data model in the database.

Index keys must support arbitrary-precision INT and UINT.

Physical width differences must preserve logical equality.

When updating a record, follow these steps.

1. Identify the old index key.
2. Compute the new index key.
3. Check the constraints.
4. Update the affected index entries.
5. Manage the record mutation and index mutation in the same transaction.

Keep the index current.

Define rules for index rebuilding, online or offline index creation, and recovery.

---

# 53. DDM Query Language

Develop a SQL-like language or a suitable independent DDM Query Language for DDM DB.

The query language must work directly with DDM's logical type system.

Example

```sql
CREATE TABLE users (
    id UINT WIDTH 3 GROW,
    name STRING VARIABLE,
    age UINT WIDTH 1,
    balance INT VARIABLE,

    PRIMARY KEY (id)
)
USING ROW_PAGE;
```

This syntax is an initial proposal.

`WIDTH` does not select a Type ID.

`UINT WIDTH 3` and `UINT WIDTH 8` have the same logical type, UINT.

Columnar example

```sql
CREATE TABLE analytics (
    event_id UINT ADAPTIVE,
    timestamp TIMESTAMP,
    event_name STRING DICTIONARY,
    duration UINT ADAPTIVE
)
USING COLUMNAR;
```

Basic operations to support

```text
CREATE TABLE
ALTER TABLE
DROP TABLE
INSERT
UPDATE
DELETE
SELECT
CREATE INDEX
DROP INDEX
BEGIN
COMMIT
ROLLBACK
```

Consider the following query language features.

- Nested path access.
- LIST operations.
- MAP operations.
- NULL checks.
- MISSING checks.
- Type predicates.
- Arithmetic.
- Comparison.
- Sorting.
- Grouping.
- Aggregation.
- Joins.
- Subqueries.
- Parameterized statements.
- Prepared statements.
- Query limits.
- Transactions.
- Schema introspection.
- Explain plans.

Example nested query

```sql
SELECT
    name,
    profile.address.city,
    inventory.item_id
FROM users
WHERE
    tags CONTAINS 'premium'
    AND balance > 1000;
```

Define distinct query semantics for NULL and MISSING.

---

# 54. Query Parser, Binder, and Planner

Queries must pass through the following stages.

```text
Lexer
Parser
Abstract Syntax Tree
Binder
Semantic Validation
Logical Plan
Optimizer
Physical Plan
Executor
```

The binder must perform these tasks.

- Table resolution.
- Column resolution.
- Nested path resolution.
- Function resolution.
- Type checking.
- Schema validation.

The logical plan can represent operators such as the following.

```text
Scan
Filter
Projection
Join
Aggregate
Sort
Limit
```

The physical plan can select storage-aware operators such as the following.

```text
SequentialScan
IndexScan
ColumnarScan
HashJoin
NestedLoopJoin
MergeJoin
HashAggregate
SortAggregate
```

The optimizer may apply the following techniques.

```text
Predicate pushdown
Projection pruning
Index selection
Join ordering
Constant folding
Partition pruning
Cost estimation
```

Base planning decisions on actual statistics and measurements.

---

# 55. Query Executor

The executor must be able to process data without materializing everything at once.

Evaluate these execution models.

```text
Iterator-based execution
Batch execution
Vectorized execution
Streaming execution
```

The row engine must be able to use record batches and the columnar engine must be able to use column vectors.

Arbitrary-width integer operations must use the following.

- A native fast path for small values.
- An arbitrary-precision fallback for large values.
- Checked aggregation.
- Safe comparison.

For example, a SUM can exceed the width of its source column.

```text
Column element:
    UINT WIDTH = 1

SUM result:
    UINT WIDTH = 5
```

The result is still UINT.

Aggregate operations must never silently produce incorrect results on overflow.

---

# 56. Database constraints and schema evolution

Constraints to support

```text
PRIMARY KEY
UNIQUE
NOT NULL
CHECK
FOREIGN KEY
DEFAULT
```

Keep constraints on arbitrary-precision integers distinct from their physical storage width.

A UINT field stored in three bytes need not have a logical maximum of 16,777,215. Its growth policy determines the limit.

Schema migration must distinguish the following operations.

```text
ADD FIELD
REMOVE FIELD
RENAME FIELD
CHANGE CONSTRAINT
CHANGE LOGICAL TYPE
CHANGE PHYSICAL WIDTH
CHANGE ENCODING
CHANGE STORAGE PROFILE
```

Some migrations may affect only metadata.

Others may require rewriting records or rebuilding indexes.

If online migration is implemented, define the rules for concurrent access and transactions across the old and new layouts.

---

# 57. Database file organization

DDM DB may support single-file or multi-file operation.

## Single-file mode

```text
database.ddmdb

    Database Header
    Catalog
    Table storage sections
    Index sections
    Overflow sections
    Manifest
```

If a journal is required, it may reside in a separate durable file or in a dedicated crash-safe segment.

## Multi-file mode

```text
database/
    manifest
    catalog
    data segments
    index segments
    journal segments
    overflow segments
```

All components may use suitable DDM profiles.

Define file extensions and the physical directory layout in the specification.

The proposed `.ddm` and `.ddmdb` extensions are provisional.

Format identification must validate the magic bytes and header. The file extension alone is insufficient.

---

# 58. Database maintenance

Design the following maintenance operations.

```text
CHECKPOINT
VACUUM
COMPACT
REINDEX
ANALYZE
VERIFY
BACKUP
RESTORE
RECOVER
```

Vacuum must perform or support these tasks.

- Remove obsolete record versions.
- Preserve active snapshots.
- Reclaim free space.

Compaction must meet these requirements.

- Reduce fragmentation.
- Support merging SortedRun segments.
- Support merging column deltas.
- Remain crash-safe.

Backup must provide the following capabilities.

- Produce a consistent snapshot.
- Support incremental backups.
- Be able to use ImmutableDDM and DeltaDDM.
- Verify integrity.

Restore must perform the following tasks.

- Check the database version.
- Verify the manifest.
- Detect missing segments.
- Replay the journal if necessary.
- Check catalog and index consistency.

---

# 59. Performance goals

Base DDM performance measurements on actual, reproducible benchmarks.

Metrics to measure

```text
Encoded size
Metadata overhead
Encode throughput
Decode throughput
Random access latency
Sequential scan throughput
Peak RAM
Allocation count
CPU usage
Disk reads
Disk writes
Write amplification
Read amplification
Startup latency
Compression ratio
```

DDM DB benchmarks

```text
Single record insert
Batch insert
Point lookup
Range query
Update
Delete
Concurrent reads
Concurrent writes
Transaction commit
Rollback
Recovery time
Column aggregation
Index build
Compaction
```

Datasets

- Small, heterogeneous records.
- One million similar records.
- Large arbitrary-precision integers.
- STRING values with widely varying lengths.
- Repeated STRING values.
- Sparse data.
- Nested records.
- A cyclic graph.
- A large binary blob.
- Time series.
- Numeric tensor.
- Database OLTP workload.
- Database OLAP workload.

Where appropriate, compare DDM with JSON, MessagePack, CBOR, and similar serialization formats.

Consider suitable columnar formats for storage comparisons, and SQLite and suitable alternatives for database operations.

Account for differences in semantics and durability guarantees when comparing systems.

Claim a performance advantage only after running actual benchmarks.

---

# 60. Security and safe binary parsing

The DDM parser must be able to open untrusted files.

Provide safeguards against the following risks.

```text
Integer overflow
Buffer overflow
Out-of-bounds read
Out-of-bounds write
Use-after-free
Malformed header
Invalid widths
Corrupt lengths
Invalid offsets
Overlapping sections
Invalid UTF-8
Invalid type IDs
Duplicate registry IDs
Recursive nesting attacks
Cyclic reference attacks
Decompression bombs
Excessive allocation
Hash collision denial of service
Malformed bytecode
Untrusted function execution
```

Every parser must check lengths and resource limits before allocating memory.

Cycles are valid in a reference graph. Traversal and materialization algorithms must handle them safely.

The following default limits must be configurable.

```text
Maximum file size
Maximum logical value length
Maximum allocation
Maximum nesting depth
Maximum registry entries
Maximum decoded elements
Maximum decompression ratio
Maximum runtime instructions
Maximum function recursion
```

Return a clear, structured error when a limit is exceeded.

---

# 61. Error model

DDM must use a structured error system.

Example categories

```text
INVALID_MAGIC
UNSUPPORTED_VERSION
UNSUPPORTED_PROFILE
UNSUPPORTED_ENCODING
INVALID_HEADER
INVALID_WIDTH
INVALID_LENGTH
TRUNCATED_INPUT
INVALID_OFFSET
TYPE_MISMATCH
SCHEMA_VIOLATION
WIDTH_OVERFLOW
REFERENCE_ERROR
CHECKSUM_MISMATCH
RESOURCE_LIMIT
UNSUPPORTED_FEATURE
EXECUTION_DENIED
TRANSACTION_CONFLICT
DATABASE_CORRUPTION
```

Where possible, error metadata must include the following information.

```text
Error code
File offset
Section ID
Field ID
Schema ID
Expected value
Actual value
Context
```

Malformed data must never cause undefined behavior.

Distinguish parser errors, recoverable database errors, and fatal corruption errors.

---

# 62. Compatibility and versioning

Keep these version categories separate.

```text
Specification version
Profile version
Schema version
Physical layout version
Encoding version
Runtime version
Database format version
```

An older reader must be able to skip a new optional feature safely.

A reader must reject an operation that requires an unknown feature.

The specification must define the behavior for an unrecognized new Type ID.

An unknown VALUE may be preserved as opaque bytes when necessary. An application that does so must not claim to understand its contents.

The converter must never silently discard unknown fields.

Registry extensions must carry explicit framing and length information.

Use reserved IDs only for their designated purposes.

---

# 63. Proposed project organization

Create a standalone, modular repository structure.

```text
DDM/
├── CMakeLists.txt
├── README.md
├── LICENSE
├── CHANGELOG.md
│
├── specification/
│   ├── index.md
│   ├── terminology.md
│   ├── logical-model.md
│   ├── type-system.md
│   ├── binary-format.md
│   ├── header.md
│   ├── registries.md
│   ├── root-modes.md
│   ├── containers.md
│   ├── schemas.md
│   ├── references.md
│   ├── canonical-encoding.md
│   ├── compatibility.md
│   ├── security.md
│   ├── profiles/
│   ├── encodings/
│   ├── runtime/
│   └── database/
│
├── include/
│   └── ddm/
│
├── src/
│   ├── core/
│   ├── types/
│   ├── bigint/
│   ├── binary/
│   ├── registry/
│   ├── schema/
│   ├── encoding/
│   ├── profiles/
│   ├── references/
│   ├── storage/
│   ├── access/
│   ├── codecs/
│   ├── security/
│   ├── runtime/
│   ├── optimizer/
│   ├── validation/
│   ├── converter/
│   ├── analyzer/
│   └── database/
│       ├── catalog/
│       ├── pages/
│       ├── records/
│       ├── buffer/
│       ├── indexes/
│       ├── engines/
│       ├── transactions/
│       ├── wal/
│       ├── recovery/
│       ├── mvcc/
│       ├── concurrency/
│       ├── query/
│       │   ├── lexer/
│       │   ├── parser/
│       │   ├── binder/
│       │   ├── planner/
│       │   ├── optimizer/
│       │   └── executor/
│       └── maintenance/
│
├── tools/
│   ├── cli/
│   ├── inspect/
│   ├── convert/
│   ├── validate/
│   └── benchmark/
│
├── examples/
├── test-vectors/
├── tests/
│   ├── unit/
│   ├── integration/
│   ├── conformance/
│   ├── fuzz/
│   ├── property/
│   ├── security/
│   ├── compatibility/
│   ├── database/
│   └── crash-recovery/
│
├── benchmarks/
├── docs/
└── scripts/
```

This layout is a proposal.

Avoid unnecessary directories or files that create artificial divisions between modules.

Components that depend directly on each other may be combined where it makes sense.

---

# 64. Test strategy

Testing DDM requires more than a handful of happy-path unit tests.

The following test categories are mandatory.

## 64.1. Golden binary vectors

Create fixed binary examples for every supported profile and encoding.

The tests must perform the following checks.

```text
Decode known bytes -> expected logical data
Encode logical data -> expected canonical bytes
Decode encoded data -> original logical data
```

Programmatically verify the offsets, counts, and LENGTH values in every hex example.

## 64.2. Integer boundary tests

Test these boundaries.

```text
127 -> 128
255 -> 256
32767 -> 32768
65535 -> 65536
16777215 -> 16777216
Maximum native unsigned value -> larger value
-128 -> -129
```

Also test arbitrary-precision integers requiring 9, 17, 33, 100, and more than 100 bytes.

## 64.3. STRING tests

```text
Empty string
ASCII
UTF-8 multibyte characters
Embedded null
Very long string
Invalid UTF-8
Fixed capacity overflow
Offset table corruption
Dictionary corruption
```

## 64.4. Collection tests

```text
Heterogeneous list
Homogeneous variable-width list
Homogeneous fixed-width list
Nested mixed list
Map with mixed values
Tuple with schema
Set uniqueness
Empty collection
Large collection
```

## 64.5. Schema tests

```text
Optional fields
Nullable fields
Missing fields
Default values
Schema evolution
Physical width growth
Unknown fields
Invalid type
Rollback after invalid mutation
```

## 64.6. Reference tests

```text
Shared object
Cyclic object
Dangling reference
Cross-section reference
Reference relocation
Duplicate identity
Deleted object
```

## 64.7. Fuzzing

Randomly mutate header, registry, descriptor, TYPE, LENGTH, OFFSET, and COUNT fields.

For malformed input, test for the following outcomes.

```text
No crash
No undefined behavior
No unchecked allocation
No out-of-bounds access
```

## 64.8. Database crash tests

Interrupt the database process at every critical write stage.

Examples

```text
After WAL append
Before WAL flush
After WAL flush
During page write
Before commit record
After commit record
During checkpoint
During compaction
During catalog update
```

After recovery, verify that committed transactions remain durable and that rollback and visibility behave correctly for incomplete transactions.

## 64.9. Concurrency tests

```text
Concurrent readers
Concurrent writers
Reader during update
Write-write conflict
Deadlock
Snapshot visibility
Index consistency
Vacuum during active snapshot
```

---

# 65. CLI tools

Create a standalone CLI for inspecting DDM files.

Example commands

```bash
ddm inspect file.ddm

ddm validate file.ddm

ddm dump file.ddm --hex

ddm dump file.ddm --logical

ddm info file.ddm --sections

ddm analyze file.ddm

ddm optimize input.ddm output.ddm

ddm convert input.ddm output.ddm --profile columnar

ddm extract container.ddm --section 03

ddm benchmark
```

Database CLI

```bash
ddmdb create database.ddmdb

ddmdb inspect database.ddmdb

ddmdb query database.ddmdb

ddmdb verify database.ddmdb

ddmdb recover database.ddmdb

ddmdb backup database.ddmdb backup.ddm
```

These commands are proposals.

The CLI must support stable exit codes, machine-readable output, and a verbose diagnostic mode.

---

# 66. Development phases

Avoid attempting a superficial implementation of the entire system at once.

At each phase, deliver a working, tested, and documented foundation.

## Phase 1 — Specification Foundation

- Terminology.
- Logical type model.
- Header grammar.
- Registry grammar.
- ID/LENGTH/VALUE.
- Conditional TYPE usage.
- Root modes.
- Integer representation.
- STRING representation.
- Resource limits.
- Error model.

## Phase 2 — Binary Core

- Safe reader.
- Safe writer.
- Arbitrary-precision INT and UINT.
- Header parser.
- Field Registry.
- StandardDDM.
- Nested collections.
- Binary test vectors.

## Phase 3 — Basic Profiles

- SchemaDDM.
- PackedDDM.
- HomogeneousSequence.
- FixedRecordArray.
- ContainerDDM.
- BlobDDM.
- Offset tables.
- Width tables.

## Phase 4 — Advanced Encoding

- Dictionary.
- RLE.
- Bit packing.
- Delta.
- Frame-of-reference.
- Block adaptive.
- Sparse encoding.
- Canonical encoding.

## Phase 5 — Storage Foundation

- Section manager.
- Stable references.
- Lazy access.
- Memory mapping.
- Immutable storage.
- Delta storage.
- Chunking.
- Overflow storage.

## Phase 6 — Database Core

- Database catalog.
- Page Manager.
- Record Manager.
- RowPageDDM.
- Buffer Pool.
- Primary index.
- Basic CRUD.

## Phase 7 — Transactions

- JournalDDM.
- WAL.
- Recovery.
- Commit.
- Rollback.
- Concurrency control.
- Crash testing.
- Secondary indexes.

## Phase 8 — Query Engine

- Lexer.
- Parser.
- AST.
- Binder.
- Planner.
- Executor.
- Nested path query.
- Aggregation.
- Joins.
- Explain plans.

## Phase 9 — Advanced Storage Engines

- ColumnarDDM.
- Columnar engine.
- KeyValueDDM.
- SortedRunDDM.
- LSM engine.
- GraphDDM.
- TimeSeriesDDM.
- EventDDM.
- TensorDDM.
- SparseDDM.

## Phase 10 — Runtime

- Function Registry.
- FunctionRef.
- Dependency Registry.
- DDM-IR specification.
- Bytecode verification.
- VM.
- Universal arithmetic.
- Capability model.
- Portable functions.

Account for FunctionRef and runtime metadata in the Phase 1 specification, even if the full execution engine is developed later.

## Phase 11 — Tooling and Stabilization

- Analyzer.
- Optimizer.
- Converter.
- Validator.
- CLI.
- Performance benchmarks.
- Security audit.
- Cross-platform builds.
- Conformance tests.
- Documentation.

---

# 67. Engineering standards

Follow these rules throughout development.

- Avoid large, monolithic changes.
- Divide tasks into small, independent logical stages.
- Record each meaningful, completed change in a separate atomic commit.
- Write English commit messages in Conventional Commits format.
- Separate tests, documentation, refactoring, features, and fixes into distinct commits where appropriate.
- Commit a nonworking intermediate state only when necessary.
- Avoid unnecessary or artificial commits.
- Verify that existing tests still pass at each stage.
- Document changes to public interfaces and the binary format.
- Avoid undefined behavior in native code.
- Avoid unnecessary third-party dependencies.
- Provide portable fallbacks for platform-specific optimizations.
- Accurately report unsupported features as such.
- Clearly identify placeholder implementations.
- Report only genuine benchmark results.
- Report a test as passing only after it passes.

Consider the following techniques where appropriate for performance-critical code.

```text
SIMD
Cache-friendly layouts
Batch processing
Memory pooling
Arena allocation
Zero-copy views
Memory mapping
Lazy decoding
Sequential I/O
Parallel scanning
```

Optimizations must preserve logical type semantics, security, and binary compatibility.

---

# 68. Specification writing rules

Distinguish binding rules from implementation recommendations in the specification.

Use normative terms where appropriate.

```text
MUST
MUST NOT
SHOULD
SHOULD NOT
MAY
```

Define an unambiguous grammar for each binary structure.

Specify the following for each field.

```text
Name
Offset or position
Width
Data interpretation
Byte order
Required or optional
Default
Validation rules
Compatibility behavior
```

The binary grammar for each profile must be understandable on its own.

Turn every example hex dump into an actual test vector.

Specify exactly whether each LENGTH denotes a byte count, an element count, a stored size, or a logical size.

Specify whether each OFFSET is relative to the file, section, block, or payload.

Reject ambiguous binary grammars.

---

# 69. Assessing architectural decisions

Analyze the entire brief before starting development.

Prepare an architecture decision report that answers these questions.

1. Which rules are immutable foundational decisions for DDM?
2. Which parts are still specification proposals?
3. Which metadata introduces unnecessary duplication?
4. Which profiles define actual physical layouts?
5. Which describe storage semantics?
6. Which describe access policies?
7. Which are reusable encodings?
8. Which binary examples require additional framing?
9. Which registries can be combined?
10. Which registries need separate namespaces?
11. Which features introduce unnecessary complexity for the first release?
12. Which features need to be specified in the first phase?
13. Which features can be deferred?
14. Which profile conversions are lossless?
15. Which combinations are invalid?
16. What security and compatibility risks exist?
17. Which test vectors are required for minimum conformance?

Propose improvements that preserve the user's foundational decisions.

Explain any simplification of unnecessary design elements. Retain the dynamic type system and the principle of inferring TYPE from the header.

---

# 70. Final deliverables

The project must produce the following deliverables.

```text
Complete DDM Specification

DDM Reference Core

Safe Binary Reader and Writer

Arbitrary-Precision INT and UINT

StandardDDM

SchemaDDM

PackedDDM

All Specialized DDM Profiles or Clearly Documented Extension Points

DDM Registry System

DDM Reference System

DDM Encoding Library

DDM Storage Layer

DDM Runtime Specification and Implementation

DDM Database Engine

DDM Query Language

DDM CLI

Analyzer

Validator

Converter

Optimizer

Documentation

Examples

Binary Test Vectors

Conformance Suite

Security Tests

Fuzz Tests

Database Crash Recovery Tests

Benchmarks

Build and Release Infrastructure
```

The delivery report must state the actual status of each component.

```text
Implemented
Tested
Partially implemented
Specification only
Extension point
Not implemented
```

Never report an incomplete component as complete.

---

# 71. DDM's core design manifesto

The final DDM system must follow these principles.

**First principle.** A data type is independent of its physical width in bytes.

**Second principle.** INT and UINT each retain their Type ID across widths.

**Third principle.** Store TYPE information only where required.

**Fourth principle.** When the header determines the type of a Field ID, standard field encoding contains only ID, LENGTH, and VALUE.

**Fifth principle.** In homogeneous collections, shared metadata determines TYPE.

**Sixth principle.** Fixed-width collections omit per-item repetition of TYPE and LENGTH.

**Seventh principle.** LENGTH can always be determined reliably.

**Eighth principle.** The general format excludes per-value LENLEN.

**Ninth principle.** The header and section descriptors determine metadata widths.

**Tenth principle.** The logical data model is independent of the physical storage architecture.

**Eleventh principle.** All DDM profiles use the same logical type system.

**Twelfth principle.** A DDM file may contain multiple DDM profiles.

**Thirteenth principle.** Handle growing data through safe growth, relocation, overflow storage, or an explicit error.

**Fourteenth principle.** Silent overflow, truncation, and wraparound are forbidden.

**Fifteenth principle.** References are independent of the programming language and native memory addresses.

**Sixteenth principle.** Functions can be transported with explicit, verifiable metadata.

**Seventeenth principle.** Opening a file does not imply executing a function.

**Eighteenth principle.** DDM DB supports multiple physical storage engines.

**Nineteenth principle.** Working mechanisms must provide database transactions, recovery, and index consistency.

**Twentieth principle.** Performance, security, low overhead, extensibility, and data integrity are fundamental engineering goals.

---

Use this draft specification to design DDM as a standalone, long-lived, extensible data technology. Its scope extends beyond binary serialization to a common standard for data types, encodings, storage profiles, references, functions, and database engines.

First, critically review the current design, identify technical ambiguities, complete the missing binary rules, and prepare the normative specification. Then implement the architecture incrementally.

Preserve DDM's core rules. Where other technical solutions offer better performance, lower overhead, stronger security, or greater extensibility, evaluate their rationale, alternatives, and consequences.

