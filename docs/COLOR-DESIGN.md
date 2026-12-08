# COLOR — compact format-aware values and packed memory design

Status: owner-requested design direction, wire proposal not finalized. 2026-12-08. No implementation or performance measurement is claimed here. Candidate Type ID 0x0A is unused in the current core ValueType enum; it is reserved in the original master allocation plan. It must be reviewed in ddm-spec before activation. See [open decisions](WIRE-DECISIONS-OPEN.md) WD-031–034 and [architecture](../ARCHITECTURE.md) §3.3.

## Goals and invariants

One logical COLOR type, many fixed physical formats. A reader must discover the original format without an out-of-band parameter. Fixed-width channel bytes, including all-zero RGB, must be preserved. Unlike canonical integer magnitude, COLOR must never drop leading or trailing zero channel bytes. Format, color-space context and raw sample values remain available; conversion is explicit. No per-value allocation, mandatory object, pointer or redundant width/type when context supplies them. A million arbitrary RGB888 values must be representable in exactly 3,000,000 payload bytes plus collection metadata (decimal MB, not total process memory). Keep core independent from Qt, GPU APIs and mandatory color-management providers.

## 1. Logical type versus physical format

COLOR is a logical type. ColorFormatId is a separate namespace, not a second logical Type ID, not a Field ID, not a byte count. A fixed format descriptor supplies component model, channel order, bit widths, sample encoding, packed bit positions, physical byte width, byte order, default color space and alpha convention. Different encodings of the same perceived color are not necessarily the same typed value. Preserve original format and samples unless caller explicitly opts into conversion. A packed COLOR can be accessed as an unsigned bit pattern, but it is not semantically UINT. RGB byte order R,G,B is fixed; FF 00 0A means R=255,G=0,B=10, regardless of host endian. For packed RGB565 define R bits 11..15, G bits 5..10, B bits 0..4, little-endian packed word; red 0xF800 is bytes 00 F8. A scalar numeric accessor must document whether it is a little-endian word (RGB example 0x0A00FF) or a display hex code (#FF000A); they are not interchangeable.

## 2. Wire framing alternatives

The owner's direction: the old LEN position becomes a format selector for COLOR because the format determines size. This is valid as a **new specialized fixed-extent grammar**, not an unannounced reinterpretation of LENGTH_WIDTH bytes in the existing parser.

| Case | Proposed grammar | Byte cost with 1-byte IDs/selectors/lengths, RGB888 |
| --- | --- | --- |
| Existing-style self-describing typed payload | TYPE + LEN + FMT + channel bytes | 6 |
| New typed COLOR frame | TYPE + FMT + channel bytes | 5 |
| Registered COLOR field (new specialized layout) | FIELD_ID + FMT + channel bytes | 5 |
| Field registry fixes COLOR and FMT (new specialized layout) | FIELD_ID + channel bytes | 4 |
| Homogeneous fixed-format sequence/column | descriptor once, then channel bytes | 3 per element |
| Mixed-format sequence (new specialized layout) | format tag per element or side plane + fixed-format bytes | typically 4 per RGB888 element, less with local tag packing |

For current StandardDDM or generic typed LIST/TUPLE/UNION/MAP framing, existing LEN means actual byte length; preserve that rule. A compatible future envelope can contain FMT as the first payload byte, with actual LEN = 1 + channel width. With field ID 01, example 01 04 04 FF 00 0A (FIELD_ID=01, actual LEN=04, illustrative FMT=04). New specialized layout: 01 04 FF 00 0A (FIELD_ID=01,FMT=04,RGB bytes), or 0A 04 FF 00 0A if a runtime TYPE is needed. Example 04 is provisional RGB888 selector, not a stable ID. If the registry fixes RGB888, 01 FF 00 0A is sufficient in a new fixed field layout. For schema fixed records or packed homogeneous collections use a descriptor rather than repeating FMT.

**Decision pending:** prefer a one-byte ColorFormatId in the LEN position of a version-negotiated specialized layout. Call it FMT in documentation and implementation; do not pretend FMT is a byte length. If it must reuse the full old LENGTH_WIDTH slot, overhead scales with that width and the parser must still explicitly dispatch; evaluate rather than assume. Generic LEN framing remains the preferred fallback for heterogeneous/unknown optional content and old-compatible structural skipping. This preserves the core invariant that extent is always recoverable. Old readers must reject the unsupported required feature/version before parsing any such field. Unknown format without independent extent must fail; if opaque skipping is needed, keep a real length-delimited outer envelope or an independently validated format-width table with required capability policy. Do not guess width from a numeric format code. Require exact payload extent; fixed record/section boundaries and count/stride must be checked. All-zero samples occupy their complete width. Nullability uses explicit validity/presence planes; black, transparent black, missing, NULL and empty collections are distinct.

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
enum class ColorFormatId : std::uint8_t; // candidate fixed selector
struct ColorFormatDescriptor;           // immutable, registry-scoped
class ColorView;                        // format/context + bounded span, no per-value heap
class ColorValue;                       // owning standalone convenience, not array storage
class ColorArray;                       // owns one packed buffer or dictionary/pools
class ColorArrayView;                   // retained backing + shared descriptor or tag layout
```

Operations: format(), bytes(), channel_count(), component_bits(), color_space(), alpha_mode(), channel(index), as_packed_unsigned() (document endian), get(index), iterate(), slice(), convert(target, policy), convert_into(output), validate(), estimate_storage(), optimize_layout(). Construct source colors with explicit format or an unambiguous typed constructor (rgb8, rgba8, cmyk8); raw input of four bytes alone cannot identify RGBA versus CMYK. File readers infer declared format automatically. Preserve source format on read; expose conversions on demand; no automatic RGBA32 expansion. Typed bulk APIs may select specialized format; generic view should not allocate on access. Optional adapters to Qt QColor/QRgb/QRgba64, Vulkan/DXGI, and ICC provider belong outside mandatory core dependency. Use explicit ownership, thread safety, error and allocation contracts.

## 5. Color semantics and conversion

Color format is not sufficient for color fidelity unless descriptor or shared color-space reference also defines interpretation. RGB888 in sRGB, linear-sRGB, Display-P3 or other spaces has same width but different meaning. Specify transfer function, primaries/white point, sample normalization/range, profile identity and rendering intent. CMYK is device/print-condition dependent: require ICC profile or explicit caller-selected approximate model; never silently call a generic formula exact. HSL/HSV require specified base RGB space and hue range/wrapping; distinguish Lab/LCh/XYZ with reference white; HDR float encodings need defined NaN/infinity/out-of-range policy. Alpha must distinguish straight, premultiplied, absent/implicit opaque; premultiplication and unpremultiplication with rounding or zero alpha may lose hidden RGB. Preserve stored channels and original representation.

Conversion policy candidates: EXACT_ONLY (default for lossless conversion), ALLOW_ROUNDING, ALLOW_GAMUT_MAPPING, ALLOW_ALPHA_DROP, explicit approximation/ICC intent; report losses. RGB565 -> RGB888 normalized expansion may be injective/reversible back to RGB565 under specified rounding, but arbitrary RGB888 -> RGB565 is lossy. RGB888 -> RGBA8888 with implicit opaque alpha is value-preserving under a defined context, yet original format is changed. RGBA -> RGB is not lossless for nonopaque alpha. Typed equality/hash includes format and color-space identity; optional perceptual comparison is separate, with tolerance and conversion context. Canonical bytes cannot silently normalize or discard original format. For MAP/SET keys define stable exact equality and hash before supporting COLOR keys; no approximate equality as hash equivalence.

## 6. Validation and acceptance

- Verify supported format ID/version and fixed width, exact count*stride, checked span, descriptor/profile references, bit masks and padding; reject truncated RGB888 (including all-zero values), unknown required formats, incompatible stride, malformed tag/offset/bitmap/palette index, corrupt descriptor and impossible count before allocation.
- Provide independent examples: RGB888 FF 00 0A; black 00 00 00; RGBA8888 FF 00 0A 80; CMYK8888 with same bytes but different format; RGB565 red 00 F8; GRAY8 00; mixed tags, empty and nullable arrays, unsupported format, unknown optional outer frame; old/new reader behavior. Values and framing must be pinned only after reviewed allocation.
- Test fixed/variable, registered and dynamic fields, nested list/map/set/tuple/union, schemas (format constrained versus flexible), Packed/Columnar/Container, lazy/mapped views, transforms, migration, mutation, canonicalization, provider-disabled paths. Ensure format and color context survive round trip, conversion, re-encode and opaque preservation.
- Benchmarks: 1M, 10M, 100M generated colors; uniform/random, repeats, long runs, mixed formats and contexts. Compare packed AoS, SoA, palette, tag plane/checkpoints, runs, optional compression, generic object baseline and aligned RGBA cache. Report exact storage bytes including metadata, allocator capacity, peak RSS separately, sequential and random access, conversion, mutation, cold/warm mmap and provider overhead. Test x86-64 and AArch64 where available, compiler/build flags and scalar versus SIMD equality. No speed claim without measured results.

## Research references

- [Vulkan format reference](https://docs.vulkan.org/refpages/latest/refpages/source/VkFormat.html) and [format chapter](https://docs.vulkan.org/spec/latest/chapters/formats.html): channel order, sample type, packed bit widths and layouts.
- [Microsoft DXGI_FORMAT](https://learn.microsoft.com/en-us/windows/desktop/api/dxgiformat/ne-dxgiformat-dxgi_format): interoperable GPU format concepts, not DDM wire allocations.
- [Apache Arrow columnar format](https://arrow.apache.org/docs/format/Columnar.html): fixed-size data, validity bitmaps, dictionary, union arrays; DDM's compact local tags/checkpoints are a proposed design, not Arrow compatibility.
- [PNG specification](https://libpng.org/pub/png/spec/iso/index-object.html): palette indexing, sample depth and alpha; inspiration for lossless exact-color dictionary selection.
- [W3C CSS Color 4](https://www.w3.org/TR/css-color-4/): distinct RGB color spaces, transfer functions, conversion and gamut.
- [ICC profile introduction](https://www.color.org/iccprofile/) and [device profiles](https://www.color.org/creatingprofiles/): device-dependent color spaces and explicit profile-based color management.
- [Qt QColor](https://doc.qt.io/qt-6/qcolor.html) and [QRgba64](https://doc.qt.io/qt-6/qrgba64.html): convenient adapters and 64-bit four-channel representation; not mandatory storage in core.
