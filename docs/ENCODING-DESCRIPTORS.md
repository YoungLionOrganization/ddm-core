# DDM-37 · Encoding descriptors and operations (5.1.7.1)

## Inspecting an in-memory plan

Include ddm/binary.hpp. Pass a typed plan to describe_encoding and
retain the resulting EncodingDescriptor. Its parameters variant keeps
the original plan by value. PackedUIntShape supplies count and bit width.
FrameShape pairs IntegerFramePlan with the base width in bytes and the
numeric order. Other plans already carry enough context. No payload
pointer is retained. All three descriptor functions are noexcept,
allocation-free and constant in time and space.

For example, PackedUIntShape{4, 3} represents four one-byte UINT slots.
The payload occupies two bytes and needs no context. The independent
mode 8 fixture uses d1 09 for 1, 2, 7 and 4. The in-memory descriptor
also permits widths outside that file mode. Its revision is 1.
Neither enum ordinals nor native object layouts are file identifiers.

### Storage accounting

The layout counts elements and their logical bytes before encoding.
Numeric values use count times physical width, rounded up per slot for
bit packing. Byte dictionaries use the sum of original entry sizes.
Stored bytes add payload_bytes, context_bytes and sign_bytes. Plans,
span objects outside the buffers, allocator overhead, excess capacity,
destination slots and scratch are excluded. A zero-sized context can
still have a context type, for example an empty prefix record array.

| Kind | Primary payload | Context bytes | Sign bytes | Reader scratch |
| --- | --- | --- | --- | --- |
| packed_uint | packed bits | 0 | 0 | 0 |
| frame | residuals | one base slot | 0 | 0 |
| delta | magnitudes | checkpoint slots | packed signs | one slot |
| second_delta | magnitudes | checkpoint slots | packed signs | two slots |
| varint, zigzag_varint | encoded groups | 0 | 0 | 0 |
| prefix, front | suffixes | count × sizeof(PrefixRecord) | 0 | longest entry |

Context tags distinguish absent, frame_base, checkpoints_and_signs
and prefix_records. The native record extent can differ across ABIs.

## Standalone operation matrix

supports_encoding reports availability for a kind. Estimate measures
an encoding from its input or dimensions. Decode restores the whole
sequence. Validate checks the whole encoded payload independently.
Get reads one ordinal. A caller loop over get does not provide a native
iterator. Unknown kinds and operations return false.

| Kind | Estimate | Encode | Decode | Validate | Get | Iterate |
| --- | --- | --- | --- | --- | --- | --- |
| packed_uint | packed_uint_size | pack_uint_bits | — | — | unpack_uint_bits_at | — |
| frame | plan_integer_frame | pack_integer_frame | — | — | read_integer_frame_at | — |
| delta | plan_integer_deltas | pack_integer_deltas | — | — | read_integer_delta_at | — |
| second_delta | plan_second_deltas | pack_second_deltas | — | — | read_second_delta_at | — |
| varint | plan_varints | pack_varints | unpack_varints | validate_varints | — | — |
| zigzag_varint | plan_varints | pack_varints | unpack_varints | validate_varints | — | — |
| prefix | plan_prefixes | pack_prefixes | — | validate_prefixes | read_prefix_at | — |
| front | plan_prefixes | pack_prefixes | — | validate_prefixes | read_prefix_at | — |

## Preflight and trust

check_encoding recomputes the layout from parameters before checking
equality and operation support. It returns invalid_width for invalid
metadata or unsupported operations, integer_overflow for arithmetic
overflow and work_limit for exceeded limits. Count and logical and
stored byte limits apply to the entire plan, including for get. Scratch
is charged only for reads. Exact limits are accepted. The underlying
operation still needs its own buffers, overlap checks and work limits.

The implementation in src/binary.cpp checks frame and packed extents,
reuses delta_shape and bounds VARINT groups between one and
ceil(8 × width / 7) per slot. Prefix sums are bounded by count times
maximum length and by interval times suffix bytes since a stored byte
can contribute to at most one block. A theoretical upper bound may
exceed size_t when the actual size fits. All actual extents must fit.

Shape checks cannot prove that a stream exists, is canonical or can
produce the claimed values. Equal layouts may describe different
parameters or contents. Keep trusted context alongside the buffers
and validate the data with the relevant reader. [WD-013](WIRE-DECISIONS-OPEN.md)
remains open for persisted descriptors and ordered composition.

## Evidence and reproduction

Linux x86-64, GCC 14.2, ddm-core
`bd4f1900d9a19bc55642c52028d7962d53dc9e6b5cfc6c79f56352655b8d3f29`.
The [1.1 specification](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent packed vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-bits.md)
cover existing mode 8. File conformance is separate regression evidence.
In tests/binary.cpp, test_descriptors checks actual plans and buffers.
test_encoding_checks covers all 48 cells, invalid enums, forged context,
overflow, empty and wide shapes and one-short limits.

Use the [strict Make and binary sanitizer checks](UINT-BIT-PACKING.md#51513-and-5154--evidence),
[Release and installed consumer procedure](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter checks](CONTAINER-EXTRACTION.md#reproduction) with OpenSSL,
Zstd, Deflate and mapping toggled together.

For independent Python controls, use each matrix row and counts n of
1, 2, 3, 4, 7, 8, 9, 11, 15, 16, 17, 31, 32, 33, 63 and 64.
Set w = [1, 2, 9, 17, 33][n % 5] and interval 3. Use unsigned
little-endian w-byte slots holding x[i] = (73 × i) mod 251 except
for the signed VARINT interpretation of the same bytes. Compare the
installed client's actual plan layouts with these expectations.

- Packed UINT uses 8w − 3 bits per slot. Frames use the bit length
  of max(x) − min(x), at least one. Round each stream up once.
- Compute differences within each block with Python integers. For
  second differences subtract the preceding difference after the
  first step. Use the largest absolute bit length, at least one.
  Multiply by the number of changes and round up. Separately round
  one sign bit per change and count w bytes per restart.
- For VARINT sum the number of seven-bit groups, at least one each.
  Apply ZigZag to signed values first.
- For both prefix modes use b'a' repeated i mod 5 times followed by
  the byte i mod 2. Subtract Python os.path.commonprefix lengths
  against the selected context at non-restarts from total input bytes.
  Count three native size_t fields per record on this platform.

Compare all fields including scratch and require encode preflight
with exact limits and zero scratch. Repeat with the final expected
stored extent increased by one and require a failed comparison.

Strict GCC Make binary and document tests passed. The binary suite
passed under ASan and UBSan. Both binary translation units compiled
with Clang and -Wall -Wextra -Wconversion -Werror. Each installed
client matched 128 layouts and rejected the altered total. Each
Release configuration passed 20 CTests, seven installed consumers,
397 independent file cases without errors or skips, 19 lazy checks,
19 each mapped and buffered and 35 Blob checks including large cases
at each of one and four workers. With mapping disabled the mapped
request used buffered fallback.

For discovery and input-domain checks see the [shared registry](ENCODING-REGISTRY.md).
