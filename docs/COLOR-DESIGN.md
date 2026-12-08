# COLOR — compact format-aware values and packed memory design

Status: owner-requested design direction, wire proposal not finalized. 2026-12-08. No implementation or performance measurement is claimed here. Candidate Type ID 0x0A is unused in the current core ValueType enum; it is reserved in the original master allocation plan. It must be reviewed in ddm-spec before activation. See [open decisions](WIRE-DECISIONS-OPEN.md) WD-031–034 and [architecture](../ARCHITECTURE.md) §3.3.

## Goals and invariants

One logical COLOR type, many fixed physical formats. A reader must discover the original format without an out-of-band parameter. Fixed-width channel bytes, including all-zero RGB, must be preserved. Unlike canonical integer magnitude, COLOR must never drop leading or trailing zero channel bytes. Format, color-space context and raw sample values remain available; conversion is explicit. No per-value allocation, mandatory object, pointer or redundant width/type when context supplies them. A million arbitrary RGB888 values must be representable in exactly 3,000,000 payload bytes plus collection metadata (decimal MB, not total process memory). Keep core independent from Qt, GPU APIs and mandatory color-management providers.

## 1. Logical type versus physical format

COLOR is a logical type. ColorFormatId is a separate namespace, not a second logical Type ID, not a Field ID, not a byte count. A fixed format descriptor supplies component model, channel order, bit widths, sample encoding, packed bit positions, physical byte width, byte order, default color space and alpha convention. Different encodings of the same perceived color are not necessarily the same typed value. Preserve original format and samples unless caller explicitly opts into conversion. A packed COLOR can be accessed as an unsigned bit pattern, but it is not semantically UINT. RGB byte order R,G,B is fixed; FF 00 0A means R=255,G=0,B=10, regardless of host endian. For packed RGB565 define R bits 11..15, G bits 5..10, B bits 0..4, little-endian packed word; red 0xF800 is bytes 00 F8. A scalar numeric accessor must document whether it is a little-endian word (RGB example 0x0A00FF) or a display hex code (#FF000A); they are not interchangeable.

## 2. Owner clarification: reuse the existing LEN slot, preserve the physical wire layout

The owner clarified on 2026-12-08: COLOR must not introduce a specialized physical layout, independent FMT field, FORMAT_WIDTH, additional bytes or a memory-specific wire encoding. Where the existing grammar already contains a per-value LEN slot, its physical position, order, little-endian encoding and full LENGTH_WIDTH are unchanged. Its meaning for a resolved COLOR is the ColorFormatId, not a byte count. Resolve the type from existing registry/schema or existing type tag. Derive the exact channel payload width from the format descriptor. For non-COLOR values, LEN retains its existing meaning. All structural lengths (record/section/header/transform bounds, name lengths, counts, offsets) retain their actual respective meaning. No new header structure. This supersedes the earlier one-byte-selector and alternative wire-layout recommendation.

Illustrative RGB888 format selector 04; IDs remain proposed:

| Context | LENGTH_WIDTH | Bytes | Meaning |
| --- | ---: | --- | --- |
| Registered UINT field 01 | 2 | 01 01 00 FF | length=1, value=255 |
| Registered COLOR field 02 | 1 | 02 04 FF 00 0A | format=04, three channel bytes |
| Registered COLOR field 02 | 2 | 02 04 00 FF 00 0A | format=04, three channel bytes |
| Registered COLOR field 02 | 3 | 02 04 00 00 FF 00 0A | format=04, three channel bytes |
| Registered RGB888 black field 02 | 2 | 02 04 00 00 00 00 | format=04, exactly three zero channel bytes |
| Explicitly typed item | 2 | 0A 04 00 FF 00 0A | TYPE=COLOR, existing LEN slot=04, three channels |

The same slot width is used even if the selector fits one byte. A format ID that cannot fit the declared LENGTH_WIDTH must reject or use the ordinary negotiated metadata-width migration; never truncate. Use a checked unsigned format-ID representation compatible with the existing width; a uint8_t enum alone would artificially restrict future extensions. Distinguish stored slot value and derived payload byte extent in every internal API. For COLOR, neither raw integer canonicalization nor zero elision can alter the original sample bytes.

Physical layout compatibility is not semantic backward compatibility: old readers interpret LEN as actual bytes and may skip the wrong number even if they never request a COLOR. Existing 1.0/1.1 files with no COLOR remain unchanged. Before enabling the new type, use an existing version or required-feature negotiation mechanism that prevents an unsupported reader from entering COLOR-bearing framing. This is a versioned type rule, not a redesign of the DDM header or field structure. Unknown format without independently recoverable bounds must reject; do not guess from selector or skip it as a length. Unknown opaque optional outer envelopes may be preserved as whole bounded bytes according to existing rules.

Implementation must resolve TYPE before interpreting per-value slot, even when skipping fields/elements or validating unrelated payloads. Centralize resolve_value_extent(type, slot, context), return format identity and actual extent separately; update reader/writer, nested parser, skip, cursor, full validation, migration, reencoder, analyzer and canonical logic consistently. Use actual extent for arithmetic, bounds and resource budgets, never the selector. Preserve original selector in ordinary serialization; on width migration re-encode it at the target LENGTH_WIDTH. All-zero COLOR still has its full fixed payload.

The current DYNAMIC field grammar stores the actual TYPE inside an already length-delimited payload. The exact COLOR interaction is an open decision: evaluate bounded discriminator-first dispatch using the existing tag and LEN slot (with actual payload extent including the tag) without adding fields or changing order. Do not silently convert a structural outer length to a selector. If a particular existing layout has no per-value LEN (fixed schema/packed stride or offset table), specify how an existing descriptor/context supplies a format identity; do not insert a new per-value slot, substitute a structural stride/offset, assume that a width identifies a format, or require a memory layout to appear in the file. If an existing layout cannot represent an unambiguous COLOR without an approved compatible descriptor rule, explicitly reject that combination until reviewed. No alternate on-disk layouts are selected by the memory planner.

## 3. Candidate format registry

Illustrative IDs only; review all allocations in ddm-spec. For byte-aligned channels, values are stored in descriptor channel order. For wider integer/float components use little-endian components, and for packed words specify bit positions and little-endian word representation. Reserved bits have canonical zero or reject policy, not arbitrary memory padding. A format descriptor must include color-model range, transfer and alpha semantics or a validated shared color-space reference.

| Candidate FMT (hex) | Format | Bytes | Channels / sample semantics |
| --- | --- | ---: | --- |
| 01 | GRAY8 | 1 | Gray 8-bit, color-space semantics required |
| 02 | RGB332 | 1 | R3 G3 B2 packed |
| 03 | RGB565 | 2 | R5 G6 B5 packed |
| 04 | RGB888 | 3 | R8 G8 B8 |
| 05 | RGBA8888 | 4 | R8 G8 B8 A8 |
| 06 | CMYK8888 | 4 | C8 M8 Y8 K8 |
| 07 | BGR888 | 3 | B8 G8 R8 |
| 08 | BGRA8888 | 4 | B8 G8 R8 A8 |
| 09 | ARGB8888 | 4 | A8 R8 G8 B8 |
| 0A | RGB555 | 2 | 15 sample bits and one defined padding bit |
| 0B | RGBA4444 | 2 | Four 4-bit packed samples |
| 0C | RGBA5551 | 2 | Three 5-bit channels and one alpha bit |
| 0D | GRAY16 | 2 | 16-bit gray |
| 0E | RGB10A2 | 4 | R10 G10 B10 A2 packed |
| 0F | HSV888 | 3 | Explicit hue mapping and S/V ranges |
| 10 | HSL888 | 3 | Explicit hue mapping and S/L ranges |
| 11 | RGB161616 | 6 | Three 16-bit unsigned components |
| 12 | RGBA16161616 | 8 | Four 16-bit unsigned components |
| 13 | CMYK16161616 | 8 | Four 16-bit unsigned components |
| 14 | RGB_F16 | 6 | Three IEEE binary16 components |
| 15 | RGBA_F16 | 8 | Four IEEE binary16 components |
| 16 | RGB_F32 | 12 | Three IEEE binary32 components |
| 17 | RGBA_F32 | 16 | Four IEEE binary32 components |
| TBD | Other | descriptor-defined | Gray+alpha, RGBX, CMYKA, Lab/LCh/XYZ, YCbCr, HDR, indexed palette, custom formats |

For a fixed-format custom extension, a versioned bounded descriptor may define width and component semantics. Never assume arbitrary unknown extensions are convertible. Distinguish an indexed palette reference from a standalone fully described color; palette index only has meaning with its palette. Sub-byte RGB332 and RGB565 are already packed words; bit-packing several small indexed values is a collection encoding, not a logical color width change.

## 4. Memory representations

### 4.1 Fixed homogeneous format: default fast path

Store one array descriptor (format, color-space ID/profile, count, stride, backing ownership) and a contiguous byte buffer. No per-color format tag, heap allocation, length, pointer or 32/64-bit alignment padding.

```cpp
struct RGB888 { std::uint8_t r, g, b; };
static_assert(sizeof(RGB888) == 3);
// Example specialized owning storage, not the universal COLOR API.
std::vector<RGB888> rgb;
```

For generic fixed format use byte buffer + validated runtime stride rather than a template instantiation per arbitrary format. A view can be a small borrowed value containing descriptor and span; create it on access, do not retain one per element. A retained array owns one backing handle. Check index and checked multiplication before accessing offset=i*stride. If wire data is already fixed, compatible, contiguous, validated and untransformed, borrow/mmap it; otherwise decode to one bounded buffer. Mapping still consumes address space and touched pages may occupy RAM; zero-copy is not zero memory. For mutable arrays use staged/copy-on-write storage and explicit view invalidation. Align a buffer or SIMD chunk, not every 3-byte sample. Avoid unsafe reinterpret_cast, native unaligned loads, strict-aliasing violations, padding-dependent serialization and out-of-bounds vector loads.

### 4.2 Homogeneous structures of arrays (SoA)

RGB channels are separate R[N], G[N], B[N] buffers, total 3N bytes. Same raw memory as packed interleaved AoS; beneficial for channel-wise transforms, SIMD, column projection and sometimes compression. Interleaved layout usually better for per-pixel lookup and upload where required. Support explicit conversion; do not keep both full copies by default. Choose based on measured workload. GPU format compatibility and row pitch must be queried rather than assumed.

### 4.3 Mixed formats: share descriptors and pack metadata

For heterogeneous collections use a local dictionary mapping small tag values to full format descriptors (format + color space/profile + alpha context) and one of:
- Interleaved variable-width payload plus tag plane: keep exact original order, sum widths, use block prefix checkpoints for bounded random lookup, avoid a pointer/offset per color. Sequential cursor tracks running offset.
- Per-format dense buffers + packed tag plane: each color stores bytes in its format pool; ordinal maps to local rank through block checkpoints or rank index. Stable original order is reconstructed. Dense offsets per item are optional speed/memory tradeoff; 32-bit per-color offsets can erase savings. Validate count per pool, tag range, index origin and sum.
- Format runs/adaptive blocks: one descriptor for contiguous same-format run; choose checkpoints and directory only as needed. Best when format locality exists; worst-case alternating formats may favor tag plane.
For K local formats, theoretical fixed tag width is ceil(log2 K) bits (K=1 requires zero bits). Example 2 formats = 1 bit per item, 4 = 2, 16 = 4, 256 = 8; check padding and unknown IDs. Add all descriptor/checkpoint/index/validity overhead when comparing. For 1M colors split evenly between RGB888/RGBA8888, raw 3.5 MB + 0.125 MB tag bitmap = 3.625 MB before checkpoints; 1-byte tags would use 4.5 MB. With 1-bit rank tag and two 32-bit prefix counters every 256 items, overhead is about 31.3 KB (one counter suffices if other derived); this is illustrative, not a measured implementation. Choose checkpoint interval from target latency and memory; bound scans and use popcount where supported.

### 4.4 Palette/dictionary and runs

If many exact COLOR identities repeat, use palette entries (descriptor identity + raw samples) and packed indices. Do not merge values just because display RGB is equal; original format, context and alpha may differ. K unique colors require ceil(log2 K) bits per index (K=1 can be constant encoding). For N uniform stride B and K entries, raw payload N*B; palette payload K*B+ceil(N*ceil(log2 K)/8), plus headers/dictionary/index/validity. Select only when total bytes and workload improve. Examples N=1M RGB888: 256 unique -> 1,000,768 bytes, 16 unique -> 500,048 bytes; one repeated color can be represented by constant/run count plus 3 sample bytes. No quantization in lossless mode. RLE for long runs; dictionary for repeats scattered throughout; compression may be advantageous for coherent images but sacrifices direct access and requires bounded decode/cache. Never promise all arbitrary RGB values can be stored in fewer than 24 bits per color losslessly.

### 4.5 Public API design (names illustrative, no ABI claim)

```cpp
enum class ColorFormatId : std::uint64_t; // illustrative current 1–8-byte metadata range; checked serialization
struct ColorFormatDescriptor;           // immutable, registry-scoped
class ColorView;                        // format/context + bounded span, no per-value heap
class ColorValue;                       // owning standalone convenience, not array storage
class ColorArray;                       // owns one packed buffer or dictionary/pools
class ColorArrayView;                   // retained backing + shared descriptor or tag layout
```

Operations: format(), bytes(), channel_count(), component_bits(), color_space(), alpha_mode(), channel(index), as_packed_unsigned() (document endian), get(index), iterate(), slice(), convert(target, policy), convert_into(output), validate(), estimate_storage(), optimize_layout(). Construct source colors with explicit format or an unambiguous typed constructor (rgb8, rgba8, cmyk8); raw input of four bytes alone cannot identify RGBA versus CMYK. File readers infer declared format automatically. Preserve source format on read; expose conversions on demand; no automatic RGBA32 expansion. Typed bulk APIs may select specialized in-memory representation; generic view should avoid allocation on access. Ordinary generic value retrieval is primary; specialized APIs are optional conveniences. Optional adapters to Qt QColor/QRgb/QRgba64, Vulkan/DXGI, and ICC provider belong outside mandatory core dependency. Use explicit ownership, thread safety, error and allocation contracts.

## 4.6. Preferred general RAM engine: adaptive blocked packed arena (not a wire profile)

The memory representation is independent of the DDM physical profile. Any supported wire reader yields validated (logical identity, original format/context, exact bytes); the arena may reorganize only its private representation. The ordinary writer reconstructs the selected existing DDM profile and the same COLOR LEN-slot convention. Never persist the arena's block indexes, local tags, palettes or other RAM-only choices merely because the loader used them. If an existing file encoding independently supports dictionary/RLE, using it on disk is a separate explicit writer/optimizer decision. Original source bytes can be retained by a source view for exact file-byte preservation; semantic rewrite need not be byte-identical for unrelated metadata. The stronger COLOR invariant is exact format, context, order, presence/validity and raw sample bits (including float NaN payload, signed zero, padding if accepted and transparent hidden RGB).

### 4.6.1. Layout choice

Prefer a fixed-stride fast path when all elements have the same width, even if their formats differ: address = base + i * stride; local bit-packed descriptor tags only when more than one format/context occurs. Do not conflate RGBA and CMYK because both have width 4. For one descriptor and one width, no tags or indexes. For mixed widths and arbitrarily many formats, use an interleaved packed byte arena in original logical order, local descriptor tags, fixed-size block directory and small intra-block checkpoints. Do not allocate a per-format vector or a per-color pointer/offset by default. A local tag is not a persisted wire ID and cannot truncate a global format ID. The registry maps tags to complete immutable descriptors; if local K grows beyond 256 use a wider packed tag or split block and retain explicit descriptor mapping. Use one global/shared dictionary when smaller, block-local dictionary when locality pays for descriptor overhead. No limit of two formats; support every approved built-in format and registered custom formats, subject only to explicit resource/addressability limits.

### 4.6.2. Concrete O(1)-in-N addressing candidate

Let B=256 elements per block, M=32 elements per microblock, Wmax=16 bytes for the illustrated built-in formats. B/M are tuning candidates, not wire constants. Use B and M powers of two to make division and remainder cheap. For each block store an absolute 64-bit byte base (or checked 32-bit base for <=4 GiB arena); per microblock store an unsigned 16-bit relative byte checkpoint, sufficient for B*Wmax=4096. For larger custom widths choose larger checkpoint type or smaller B, verifying capacity before conversion. Keep descriptor tag arrays and checkpoints themselves directly indexed: a fixed global tag width and fixed-size checkpoint directory is the simplest path; variable block-local tags require per-block directory of their bases and widths, counted in memory cost.

```text
block = i / B
micro = (i % B) / M
first = block * B + micro * M
byteOffset = blockBase[block] + microOffset[block][micro]
for j = first .. i-1:
    byteOffset += descriptor[tag[j]].byteWidth
return borrowed view(descriptor[tag[i]], payload[byteOffset .. byteOffset + width])
```

The loop inspects at most M-1=31 tags (not N, not number of formats); bounded fixed-size lookup is O(1) in collection size on a RAM model. A direct fixed-width path needs no scan. Optimize with a width lookup table for local tags, safe vectorized prefix sums or packed-tag group LUT when profitable; scalar fallback mandatory. Do not allocate a large global LUT indexed by unbounded IDs. For tighter latency use M=8/16, or optional per-element compact relative offset array if workload justifies extra RAM. With B=256 and Wmax=16, a relative per-element offset fits 12 bits for valid element starts (block endpoint may require 13; do not store as a 12-bit start). An optional 16-bit direct offset costs 2 bytes/element, while microblock checkpoints cost about 2/M bytes/element. A bounded 32-tag scan is not the same latency as one pointer dereference; benchmark p50/p95/p99 and cold/warm access. Sequential iterator uses running byte offset and is O(N), without per-element checkpoint rescans.

### 4.6.3. Memory budget illustration — all 23 candidate formats, not a two-format assumption

One million instances of each of the 23 currently listed formats, 23 million colors, all original values arbitrary and distinct where possible. Width sum across formats is 108 bytes, so raw channel payload is 108,000,000 bytes. A single global local descriptor table of 23 entries requires 5-bit tags (14,375,000 bytes). 64-bit block bases every 256 entries cost 718,752 bytes, 16-bit microblock checkpoints every 32 entries cost 1,437,500 bytes (including zero checkpoints for simple indexing). Total modeled buffer bytes 124,531,252 (124.531252 decimal MB), before descriptor storage, arena capacity, nullable bitmap, block headers, alignment, ownership, and allocator overhead. Average 5.4144 bytes/color. Optional validity bitmap for N slots adds ceil(N/8) = 2,875,000 bytes; if NULL payload is omitted, count/prefix policy must account for it, and absent/NULL is not black. For comparison: 16-byte fixed objects = 368 MB; 32-byte objects = 736 MB; a dense-union-like 1-byte tag + 4-byte local offset = raw +115 MB = 223 MB, before equivalent overhead. Those are modeled alternatives, not measured RAM or universal ABI sizes. The packed path must support arbitrarily distributed mixed formats, not rely on sorting values by format or assume repeats. Do not assume unique arbitrary RGB332 values beyond its finite domain; no palette is assumed in this calculation.

### 4.6.4. Further access strategies (optional, selected by cost model)

For two widths with a tag bitmap, offset = minWidth*i + (maxWidth-minWidth)*rank1(i) where rank counts set bits strictly before i. Shared rank directories and popcount can give constant-time prefix queries. For bounded Wmax, use width bitplanes encoding width-1 and weighted prefix ranks: offset = i + sum(2^b * rank1(widthPlane[b], i)); Wmax<=16 needs four planes, extra ~0.5 bytes/element before rank indexes. This trades memory for more regular lookup; do not duplicate width planes if the tag already yields a cheap prefix calculation. For per-format pools, a wavelet matrix or succinct rank structure can map ordinal to local rank; generic cost O(log K) for K distinct descriptors, not automatically O(1) in unbounded K. For bounded alphabets it is independent of N. A full per-format bitmap or prefix counter for every format at every block may become expensive with many formats. Compare against the preferred interleaved blocked arena and do not force pools. Apache Arrow dense union uses tags and per-element offsets; the DDM candidate deliberately avoids mandatory 4-byte offsets. Research: [Arrow columnar format](https://arrow.apache.org/docs/format/Columnar.html), [rank/select overview](https://curiouscoding.nl/teaching/rank-select/slides/), [wavelet matrix paper](https://www.sciencedirect.com/science/article/pii/S0306437914000945).

### 4.6.5. Mutation and read API trade-offs

Use immutable published backing and bounded block-level copy-on-write when fixed-width updates or format changes are allowed; mutable block directory holds backing span/base and capacity, with explicit arena compaction when necessary. Replacing one same-width value can be O(1) lookup and bounded memcpy in an exclusively owned block; width-changing update requires rebuilding that block/checkpoints, potentially copying a block, not all N values. Appending may be amortized O(1) per bounded-width value; arbitrary insertion/deletion in a dense sequence cannot universally promise O(1) while maintaining positional order. Use chunked/segmented order indexes if needed; disclose O(log blocks) or shifted indices and choose by workload. Avoid per-element handles; if a stable logical object ID already exists, use the general DDM identity layer, not a separate COLOR identity. Cache and mutation must preserve all bytes. Every retained view holds backing through the existing ownership model; a borrowed span cannot outlive its owner; no allocation/refcount per stored color. If a shared owner is needed per returned handle, construct only on access. Budget build-time scratch, retained capacity, incremental loading and optional lazy mapping; release transient source/decoded copies where ownership allows, without compromising unknown opaque data or other DDM values.

### 4.6.6. Transparent integration with ordinary DDM values

The existing field/element/nested_field/record_field and generic traversal APIs are the primary entry points. Do not require a separate getColor or getColorArray, a user-supplied format, a special storage selector, or a caller-managed palette for ordinary retrieval. Extend the existing generic FieldValue/ValueView representation (API naming remains subject to code review) with logical COLOR and a lightweight format descriptor reference plus exact sample span; separate view ownership from storage. Existing generic type inspection, read, write, mutation, conversion, equality, validation, serialization and CLI paths must dispatch COLOR through common interfaces. A value.as_color() convenience returns a view after type checking, with format(), bytes(), channel() and explicit convert(); optional typed helpers do not replace generic access. Existing field(name) or field(id) lookup should work identically to other types wherever supported; do not invent a current string-path overload. For example, current field(id) returns a result/optional FieldValue; a future color accessor can use that result, not bypass it.

O(1) targets apply to indexed in-memory array element access, already-resolved field handles, descriptor lookup (dense local index), width and channel access for bounded fixed formats. Existing field lookup by ID/name may require scan or indexing; add common optional shared field ID/name indexes with bounded memory and describe expected O(1) hash lookup versus worst-case collisions or deterministic alternatives. Path traversal costs depend on depth, reading from disk/decryption/decompression is not a constant-latency RAM lookup, and conversion costs depend on channels/profile and precision. No separate COLOR-specific field index. User should not need to know which packed storage mode is selected. Preserve error, optional/missing/null and ownership semantics of other values. Benchmark retrieval via public generic API, not merely private pointer arithmetic.

### 4.6.7. Strict lossless acceptance and selection

Lossless optimization means reconstructing original per-element format ID and descriptor context, logical order, exact byte sequence, fixed-width zeros, every accepted sample bit, null/missing states and meaningful identity. A color-space transform, channel reorder without restoration, float normalization, dropping hidden alpha-zero channels, quantization or merging merely visually equal values is forbidden during loading/compaction. Exact palette equality includes raw bytes plus stable format/context identity; use hash only as an accelerator, verify full equality on collisions. Compression/dedup optional and bounded; choose a simpler packed representation when random access or memory peak is worse. The planner must minimize measured total retained bytes subject to explicit latency and working-memory limits, not only payload size. Avoid materializing one full temporary C++ object per color, or holding uncompressed and compressed arrays simultaneously beyond budget. A no-compression packed arena is the correctness fallback. Tests cover all formats mixed randomly, format cardinalities 1,2,4,23,256,>256, custom widths, same-width different contexts, zeros, bit-exact floating cases, palette collisions, boundary indices, mutable block relocation and original order. Verify normal API results match an independent logical oracle, including exact wire re-encoding. Keep wire and memory benchmark/results separate.

## 5. Color semantics and conversion

Color format is not sufficient for color fidelity unless descriptor or shared color-space reference also defines interpretation. RGB888 in sRGB, linear-sRGB, Display-P3 or other spaces has same width but different meaning. Specify transfer function, primaries/white point, sample normalization/range, profile identity and rendering intent. CMYK is device/print-condition dependent: require ICC profile or explicit caller-selected approximate model; never silently call a generic formula exact. HSL/HSV require specified base RGB space and hue range/wrapping; distinguish Lab/LCh/XYZ with reference white; HDR float encodings need defined NaN/infinity/out-of-range policy. Alpha must distinguish straight, premultiplied, absent/implicit opaque; premultiplication and unpremultiplication with rounding or zero alpha may lose hidden RGB. Preserve stored channels and original representation.

Conversion policy candidates: EXACT_ONLY (default for lossless conversion), ALLOW_ROUNDING, ALLOW_GAMUT_MAPPING, ALLOW_ALPHA_DROP, explicit approximation/ICC intent; report losses. RGB565 -> RGB888 normalized expansion may be injective/reversible back to RGB565 under specified rounding, but arbitrary RGB888 -> RGB565 is lossy. RGB888 -> RGBA8888 with implicit opaque alpha is value-preserving under a defined context, yet original format is changed. RGBA -> RGB is not lossless for nonopaque alpha. Typed equality/hash includes format and color-space identity; optional perceptual comparison is separate, with tolerance and conversion context. Canonical bytes cannot silently normalize or discard original format. For MAP/SET keys define stable exact equality and hash before supporting COLOR keys; no approximate equality as hash equivalence.

## 6. Validation and acceptance

- Verify supported format ID/version and fixed width, exact count*stride, checked span, descriptor/profile references, bit masks and padding; reject truncated RGB888 (including all-zero values), unknown required formats, incompatible stride, malformed tag/offset/bitmap/palette index, corrupt descriptor and impossible count before allocation.
- Provide independent examples: RGB888 FF 00 0A; black 00 00 00; RGBA8888 FF 00 0A 80; CMYK8888 with same bytes but different format; RGB565 red 00 F8; GRAY8 00; mixed tags, empty and nullable arrays, unsupported format, unknown optional outer frame; old/new reader behavior. Values and framing must be pinned only after reviewed allocation.
- Test fixed/variable, registered and dynamic fields, nested list/map/set/tuple/union, schemas (format constrained versus flexible), Packed/Columnar/Container, lazy/mapped views, transforms, migration, mutation, canonicalization, provider-disabled paths. Ensure format and color context survive round trip, conversion, re-encode and opaque preservation.
- Benchmarks: 1M, 10M, 100M generated colors; uniform/random, repeats, long runs, mixed formats and contexts. Compare packed AoS, SoA, palette, tag plane/checkpoints, runs, optional compression, generic object baseline and aligned RGBA cache. Report exact storage bytes including metadata, allocator capacity, peak RSS separately, sequential and random access, conversion, mutation, cold/warm mmap and provider overhead. Test x86-64 and AArch64 where available, compiler/build flags and scalar versus SIMD equality. No speed claim without measured results.

## 7. Expanded engineering design (2026-12-08)

This section extends the candidate COLOR engineering plan, not the set of approved wire allocations. The owner's existing physical wire layout, full LENGTH_WIDTH slot reuse, losslessness and transparent generic access are controlling constraints. All additional formats and optimization modes are design candidates; the 23-format baseline and its memory example in section 4.6 remain valid as an illustrative subset. Do not assign numeric format IDs, change existing DDM profiles, or enable the COLOR wire type until the required spec review and fixtures are complete.

### 7.1. Format registry coverage and descriptor schema

Keep one logical type. Expand the candidate format catalog by families, not by generating a separate logical type for each precision. An entry must specify exact fixed extent; arbitrary-width or variable-size color-like content belongs in ordinary DDM composite/blob types, not a COLOR format with ambiguous extent.

| Family | Additional candidates (no numeric allocations) | Required definition |
| --- | --- | --- |
| Gray / gray-alpha | GRAY32 (4 B), GA88 (2 B), GA1616 (4 B), GA_F16 (4 B), GA_F32 (8 B) | Gray transfer/white point, alpha convention |
| Packed low precision | RGB444 (2 B with 4 defined unused bits), RGB555, RGB565, RGB101010 (4 B with 2 defined unused bits), RGBX8888 (4 B) | Bit positions, accepted reserved/padding policy and byte order; never drop accepted bits |
| Channel permutations | ABGR8888 (4 B), BGR565 (2 B), BGR48 (6 B), BGRA64 (8 B), ARGB64 (8 B) | Exact channel order, packed word versus component order |
| High precision | RGB_UINT32 (12 B), RGBA_UINT32 (16 B), RGB_F64 (24 B), RGBA_F64 (32 B) | Normalized vs integer samples; floating representation and valid bit patterns |
| HDR / shared exponent | RGB9E5 (4 B), R11G11B10_UFLOAT (4 B) | Exponent/mantissa, rounding, permitted nonfinite encodings; preserve exact original word |
| Print | CMY888 (3 B), CMYKA88888 (5 B), CMYK_F32 (16 B), CMYKA1616161616 (10 B) | ICC/profile identity, ink ranges, alpha separate from K |
| Cylindrical | HWB888 (3 B), HSVA8888 (4 B), HSLA8888 (4 B), HSV_F32/HSL_F32 (12 B) | Hue scaling/wrapping, base RGB space, missing/undefined hue representation if supported |
| Perceptual | Lab_F32, LCh_F32, OKLab_F32, OKLCh_F32 (12 B each); alpha variants (16 B) | Reference white, ranges, chroma/hue semantics |
| Tristimulus | XYZ_F32, xyY_F32 (12 B each); alpha variants (16 B) | Observer/reference white, normalized or absolute luminance |
| Video | YCbCr444_8 (3 B), YCbCr444_16 (6 B), YUV444_F32 (12 B) | Matrix coefficients, range, transfer, primaries; do not model shared/chroma-subsampled pixels as standalone scalar colors |
| Custom | Fixed-size descriptor-registered color formats | Stable namespace/identity/version, positive bounded byte width, exact component/bit rules and context; unknown unsupported format cannot be interpreted or converted |

Distinguish format identity, physical layout identity, and color-space/context identity. A named built-in descriptor should declare at least format ID, immutable name, width in bytes, model, ordered channel descriptors (semantic role, bit offset, width, storage kind, endianness, normalization/range), packed-word rules, alpha convention, color-space binding/default, and validation policy. Color-space definitions may include primaries, white point, transfer curve, matrix, reference luminance, range and immutable profile reference. Metadata in RAM must not be mistaken for a new wire field. If a needed context cannot already be represented by an approved existing registry/descriptor mechanism, keep that context/format unavailable on wire until reviewed; do not silently drop it or invent metadata. Exact raw bytes and stable descriptor identity are authoritative, not a display hex string.

Reserve no new IDs here. Registry evolution must never reuse old IDs for different widths or meanings, including across implementation versions; custom descriptor lookup must be bounded, validate width before allocation, and prevent conflicting identities. For built-ins generate the width/dispatch/name metadata from one reviewed table to avoid reader/writer divergence. A local memory tag remains separate from the wire ID. Format selector 0 remains unassigned in this proposal; no implication that it means NULL or zero-byte COLOR.

### 7.2. Byte-exact validation and conversion boundary

Storage/compaction/retrieval must preserve every accepted byte, including unused bits, negative zero, NaN payloads, infinities where valid, out-of-range samples where allowed, and nonzero RGB under zero alpha. Validation can reject encodings expressly forbidden by a reviewed descriptor, but cannot silently repair an accepted value. Structural validation (extent, known descriptor, bounds) is distinct from descriptor-specific semantic validation and optional application gamut checks. Do not treat out-of-gamut values as automatically malformed. A missing color component in external formats is not the same as numeric zero; if no approved fixed COLOR representation exists, reject or use an explicit composite representation instead of silently losing it.

Use separate operations for raw identity, numeric/channel equality and perceptual equivalence. A raw identity key is stable descriptor/context identity plus exact channel bytes (not a pointer, memory tag, hash alone or display string). Never use an approximate color-distance predicate for MAP/SET keys or lossless deduplication. Optional conversion returns a new value plus a status/report for rounding, clipping, gamut mapping, alpha change, profile approximation and unsupported semantics. Default conversion policy does not authorize loss; loading never calls conversion. CMYK and HDR transforms depend on explicit context. Channel access must distinguish raw unsigned bits, typed sample and normalized numeric access, without modifying the backing value. Endianness conversion for numerical access must not rewrite authoritative bytes.

### 7.3. Adaptive storage planner v2 — memory only

For each immutable collection or bounded block, compute actual retained bytes and build scratch, select a supported mode subject to latency and budget constraints, and use ordinary DDM access regardless of chosen mode. The planner may choose different layouts for different blocks. Keep fixed-width direct access as the default for one format or for multiple descriptors with the same byte width. Never sort logical order away. Store block-level mode and directory only where needed; avoid forcing a block header on large homogeneous zero-copy arrays.

Candidate modes (all private RAM structures):
- SINGLE_DESCRIPTOR / SAME_WIDTH: one shared descriptor or packed descriptor tag plane plus direct fixed stride.
- MIXED_PACKED: global/local dense descriptor dictionary, packed tags, interleaved samples, bounded block/microblock checkpoints from section 4.6.
- HOMOGENEOUS_BLOCKS: one descriptor per fixed-count block; no per-element tags within homogeneous blocks; mixed blocks use their own descriptor mapping. Preserve original order and account for block directory.
- DOMINANT_FORMAT_EXCEPTIONS: default descriptor plus exception bitmap and dense exception tags; if exceptions have different widths, derive offsets by bounded prefix/rank or checkpoints. Only choose if bitmap, rank and exception data cost less than ordinary tags; no approximation of rare formats. Same-width exceptions require no extent correction.
- WIDTH_CLASS / WEIGHTED_RANK: identical-width descriptors share a physical-width class, never semantic identity. Fixed bounded width bitplanes with rank directories or bounded microblock prefix arithmetic; format tags remain exact. Use only if total bytes and access latency improve.
- COMPACT_DIRECT_OFFSETS: relative offsets packed to ceil(log2 maximum valid block start + 1) bits, not mandatory 4/8-byte offsets; validate endpoint separately. Direct O(1)-in-N access for hot workloads with metadata cost justified.
- EXACT_PALETTE / CONSTANT / RUNS: only bit-exact identities. Palette index width derives from K; constant encoding uses no per-element tag. For RLE, block-local bounded runs or a direct directory preserves the access target; unrestricted run search is not O(1). Compare palette/index/directory bytes and scratch before choosing.
- MAPPED / LAZY / BOUNDED_COMPRESSED_CACHE: borrow validated existing wire spans only where compatible, otherwise build bounded decoded blocks. Cache byte budget, explicit eviction, source lifetimes and error handling; compressed cold random access has decode/IO cost, not constant RAM latency.
- OPTIONAL_CHANNEL_PLANES: SoA for channel-projection or SIMD workloads; one authoritative representation, no permanent duplicate AoS/SoA unless a bounded cache explicitly pays for itself.

Planner estimate includes payload capacity (not just used length), tags, descriptor registry/profile storage, presence/validity, directory/checkpoints, palette/hash scratch, ownership, alignment, allocation granularity, mutation capacity and peak live source/decode buffers. Use checked arithmetic, reject impossible limits, and expose measurable accounting for retained versus temporary memory and mapped resident pages. For mixed formats K, compare global tags (ceil(log2 K) bits) against local tags (sum over blocks of ceil(n_b*ceil(log2 K_b)/8) plus per-block mapping and directory). Do not assume one option always wins. Enforce deterministic tie-breaking (simpler layout, less allocation, then lower measured access cost), avoid pathological repeated replanning, and provide an explicit opt-in performance policy without requiring ordinary callers to choose. A planner may estimate distributions by bounded sampling, but final allocation and exact representation must be validated against real input. Resource exhaustion must return an ordinary DDM error or fall back to a safe representation; no hidden lossy option.

### 7.4. Fast lookup and block engineering

Optimize in layers: direct fixed stride; fixed-width mixed descriptor tags; a two-width rank fast path; bounded microblock prefix scan for arbitrary widths; optional compact direct offsets for repeated hot lookups. Block and microblock size candidates: 64/128/256/512 and 8/16/32 respectively; benchmark rather than freeze. For built-in widths through 32 bytes, B=256 needs up to 8192-byte block extent (13-bit valid starts, 14-bit endpoint); 16-bit relative checkpoints still fit. Custom formats with larger widths require checked wider offsets or a smaller block. A block with one descriptor needs no tag plane; global uniform arrays need no per-block index.

Optional packed-group LUT: for K<=16, four 4-bit tags fit 16 bits; a 65536-entry table of uint16_t prefix totals would cost 128 KiB per mapping, often too large. Prefer a smaller 2-tag table (256 entries) or scalar width lookup, with SIMD/broadword prefix sums as optional measured acceleration. Never allocate a lookup table proportional to the numeric wire format ID or exponential in an unbounded K. Safe bit extraction must avoid word-width shift UB, unaligned over-read, or reading beyond the tail. Cache-line align whole buffers rather than every COLOR. Use an unaligned-safe scalar fallback, architecture-specific dispatch only when supported, and verify identical outputs.

For the 23-format baseline, fixed-size tags/checkpoints use about 0.71875 bytes/element of metadata (5/8 + 8/256 + 2/32), excluding descriptor/capacity/directory overhead. At B=256, M=8, checkpoint overhead rises to 0.28125 bytes/element including block bases, but scans at most seven predecessors. At M=32, metadata is smaller and scan at most 31. These are analytical tradeoffs, not benchmark results. Test very high descriptor cardinality, custom widths, alternating formats, locally homogeneous blocks, and distributions where local mapping overhead exceeds savings.

### 7.5. Load pipeline, generic API and mutation

Pipeline: existing reader -> resolve type and LEN slot -> validate descriptor/derived extent -> stream samples and exact identity into bounded block builder -> select lossless RAM mode -> publish immutable backing -> ordinary value/field/index API. Do not build an array of temporary generic heap objects. For read-only compatible fixed-stride backing, reuse validated source bytes with a retained owner. For mixed wire spans with repeated headers, compare direct borrowed access plus a compact index against repacking. Release temporary buffers when no other field/opaque data needs them; report peak memory during load, not only final arena size. Avoid rescanning non-seekable input; use bounded one-pass block builders, or two-pass planning only when source and budget permit.

Do not expose internal local tags or offsets as persistent identities. Generic get/field/element/mutation/visitor/serialization paths retain the same result, optionality, error and lifetime contracts as other DDM values. Typed as_color, channel, raw_bytes and conversion helpers are conveniences, not required special retrieval. A view is lightweight and returned on access; no heap object or reference-count field per stored color. For scalar inline convenience, consider a small-buffer optimization only when it does not inflate all generic values or add an ABI break. Measure sizeof generic value and storage separately. A handle retaining backing must remain valid across copy-on-write; borrowed views follow documented lifetimes.

Use block-level copy-on-write, bounded chunk replacement, checked capacity, atomic publication and rollback on failure. Same-width edits may change format descriptor without shifting payload; update tags and preserve original bytes of other elements. Different-width edits rebuild only affected block when feasible. Global positional insert/delete, path lookup, map hash collisions, disk IO and conversion do not get blanket O(1) claims. Repacking/compaction must be explicit or policy-controlled and have a bounded scratch limit, not surprise large allocation or blocking pauses. Multi-reader immutable snapshots retain their original descriptor and value bytes.

### 7.6. Acceptance gates and benchmark protocol

Separate spec/conformance from implementation and performance. First freeze approved format IDs, descriptor widths, slot dispatch, unknown format/required-feature behavior, dynamic/fixed-context handling and legacy fixtures. No additional wire field or new physical COLOR profile. Verify reader, skip, writer, nested parser, reencoder, canonicalization, validation, migration and mixed-container paths. Tests should include COLOR before and after ordinary variable-length values at LENGTH_WIDTH 1, 2, 3, 5, 8; format IDs numerically smaller and larger than payload width; exact zero-filled values; unsupported selector; truncated payload; count/offset overflow; reserved-bit policy; custom registry conflicts. Structural extents retain actual byte semantics.

For each enabled RAM mode, compare an independent reference sequence of (stable format/context ID, raw bytes, presence state) before and after indexing, iteration, slicing, compaction, mutation, save/reopen and concurrent retained views. Fuzz packed tag tails, local maps, checkpoints, bitplanes, indexes, malformed format widths, corrupted palette entries, collisions, budgets, cancellation and exception safety. Test NULL, MISSING, black, transparent black, hidden RGB, same bytes across distinct formats, accepted NaN payloads and signed zero. Validate unknown optional source preservation only where independently bounded by existing grammar.

Performance matrix: 1M, 10M, 100M elements; 1, 2, 4, 23, 64, 256 and >256 distinct descriptors, plus millions per supported format; uniform, alternating, random, skewed, locally homogeneous, repeated exact values and incompressible patterns; sparse NULLs and mixed custom widths. Compare existing generic value baseline, raw fixed-stride, Arrow-like tag+offset model, blocked arena, rank, direct offsets, palette and mapped path. Report exact retained allocation, peak scratch, peak RSS, allocation count, load throughput, sequential iteration, random read p50/p95/p99, generic field/element API overhead, edit/copy-on-write latency, save throughput and zero-copy eligibility. Run release builds and scalar/SIMD consistency, x86-64/AArch64 when available, cold/warm sources separately. Use repeated trials, fixed seeds and machine/compiler/provider manifest. No measured performance claim without reproducible results. Keep all new tasks unchecked until verified against independent acceptance evidence.

Research anchors: [Khronos Vulkan format definitions](https://docs.vulkan.org/spec/latest/chapters/formats.html), [Khronos format registry](https://registry.khronos.org/vulkan/specs/latest/registry.html), [W3C CSS Color 4](https://www.w3.org/TR/css-color-4/), [Apache Arrow columnar buffers](https://arrow.apache.org/docs/format/Columnar.html). These are design inputs, not adopted wire IDs or binary compatibility claims.

## Research references

- [Vulkan format reference](https://docs.vulkan.org/refpages/latest/refpages/source/VkFormat.html) and [format chapter](https://docs.vulkan.org/spec/latest/chapters/formats.html): channel order, sample type, packed bit widths and layouts.
- [Microsoft DXGI_FORMAT](https://learn.microsoft.com/en-us/windows/desktop/api/dxgiformat/ne-dxgiformat-dxgi_format): interoperable GPU format concepts, not DDM wire allocations.
- [Apache Arrow columnar format](https://arrow.apache.org/docs/format/Columnar.html): fixed-size data, validity bitmaps, dictionary, union arrays; DDM's compact local tags/checkpoints are a proposed design, not Arrow compatibility.
- [PNG specification](https://libpng.org/pub/png/spec/iso/index-object.html): palette indexing, sample depth and alpha; inspiration for lossless exact-color dictionary selection.
- [W3C CSS Color 4](https://www.w3.org/TR/css-color-4/): distinct RGB color spaces, transfer functions, conversion and gamut.
- [ICC profile introduction](https://www.color.org/iccprofile/) and [device profiles](https://www.color.org/creatingprofiles/): device-dependent color spaces and explicit profile-based color management.
- [Qt QColor](https://doc.qt.io/qt-6/qcolor.html) and [QRgba64](https://doc.qt.io/qt-6/qrgba64.html): convenient adapters and 64-bit four-channel representation; not mandatory storage in core.
