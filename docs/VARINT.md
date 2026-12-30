# DDM-35 · ZigZag and canonical VARINT (5.1.7.2)

## Revision 1

Use these helpers in ddm/binary.hpp for caller-owned numeric buffers.
The caller supplies a common physical width in bytes and FrameOrder.
The plan stays with the encoded buffer. Revision 1 identifies this
in-memory algorithm only. [WD-013](WIRE-DECISIONS-OPEN.md) remains
open for persisted descriptors and composition. No reader infers this
encoding from a file, including existing metadata and PackedDDM mode 8.

Read each fixed-width slot little-endian. For unsigned_magnitude use
the unsigned value directly. For twos_complement, ZigZag maps x ≥ 0
to 2x and x < 0 to −2x−1. This maps the full signed range onto the
same width of unsigned values. Even codes restore half their value.
Odd codes restore the bitwise complement of their unsigned right shift
by one, taken across the full slot.

Emit seven low bits at a time, setting bit 7 exactly when another group
follows. A value consumes between one and ceil(8 × width / 7) bytes.
The final payload must be nonzero unless this is a one-byte value.
The final group at the width limit cannot continue or use excess bits.

| Order | Input slot (hex) | Value | Encoded (hex) |
| --- | --- | ---: | --- |
| unsigned | 00 00 | 0 | 00 |
| unsigned | 2c 01 | 300 | ac 02 |
| unsigned | 00 40 | 16384 | 80 80 01 |
| signed | ff ff | −1 | 01 |
| signed | 40 | 64 | 80 01 |
| signed | 80 | −128 | ff 01 |

## Caller contract

1. Pass whole slots to plan_varints. Empty input yields zero count and
   zero encoded bytes. Use the returned VarintPlan to size the buffer.
   Width must be positive and its bit count must fit size_t.
2. Call pack_varints with the same slots, width and order. It measures
   again, then checks capacity and overlap. Retain the returned plan
   including count, width, order, encoded_bytes and version.
3. Supply exactly encoded_bytes to validate_varints or unpack_varints.
   Both check revision, width, order and arithmetic, then input length
   and max_bytes before scanning. The budget caps encoded extent.
   Unpack scans again after validation. Bound count × width separately
   before allocating output for untrusted plans. The order and width
   are external context. A valid stream alone cannot authenticate them.
4. Validation checks every element and rejects trailing data. Unpack
   then checks capacity and overlap and restores count × width bytes,
   including high zero or sign bytes. Each written prefix must be
   disjoint from its input. Suffixes and all outputs on failure remain
   unchanged. No references are retained.

| BinaryError | Cause |
| --- | --- |
| invalid_width | Bad version, order, zero width, partial slot, overlap, extra data or redundant final zero |
| integer_overflow | Dimension overflow, excess payload bits or continuation at the width limit |
| truncated_input | Missing bytes, missing value or premature end before the width limit |
| work_limit | Exact input extent exceeds the caller's byte budget |
| insufficient_output | Destination too short |

All operations are noexcept with constant auxiliary space. Planning
and packing take at most linear work in source bytes. Validation is
linear in encoded bytes. Unpacking is linear in encoded plus restored
bytes. The implementation in src/binary.cpp computes ZigZag bytes
from adjacent digits and checks all groups before restoring any slot.
This avoids native signed shifts and temporary wide integers.

## Evidence and reproduction

Linux x86-64, GCC 14.2, ddm-core
`f799dbfe25d73781bb0dba6d2e74a353a561414f4b3fc6db9d2f66539417cc66`.
The [1.1 specification](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent packed vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-bits.md)
cover existing mode 8. File conformance is regression evidence only.
In tests/binary.cpp, test_varints checks explicit bytes, all one-byte
values in both orders, padded inputs and wide extrema. test_varint_limits
checks malformed final values, bounds, overlap and failure atomicity.

Use the [strict Make and binary sanitizer checks](UINT-BIT-PACKING.md#51513-and-5154--evidence),
[Release and installed consumer procedure](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter checks](CONTAINER-EXTRACTION.md#reproduction) with OpenSSL,
Zstd, Deflate and mapping toggled together.

For independent installed C++20 client controls initialize Python
random.Random(35) once as r. Iterate in order over widths w of 1, 2, 3,
5, 7, 8, 9, 17, 33 and 65 bytes, unsigned then signed, then counts n of
0, 1, 2, 3, 19, 64 and 257. Generate each sequence as follows.

```python
def encode(x, signed):
    if signed:
        x = 2*x if x >= 0 else -2*x-1
    result = bytearray()
    while x >= 128:
        result.append(128 + x % 128)
        x //= 128
    result.append(x)
    return bytes(result)

bias = 1 << (8*w-1) if signed else 0
values = [r.getrandbits(8*w) - bias for _ in range(n)]
raw = b''.join(x.to_bytes(w, 'little', signed=signed) for x in values)
expected = b''.join(encode(x, signed) for x in values)
```

Compare both plans and every encoded byte. Validate expected with the
exact budget and one byte less where possible. Decode expected and
compare all raw bytes. Repeat with bit zero of the last expected byte
flipped and require a comparison failure.

Strict GCC Make binary and document tests passed. The binary suite
passed with ASan and UBSan. Each installed client matched 140 sequences
and 6,920 values and rejected the altered control. Each Release build
passed 20 CTests, seven installed consumers, 397 independent file cases
without errors or skips, 19 lazy cases, 19 each mapped and buffered
and 35 Blob checks including large cases at each of one and four workers.
With mapping disabled the mapped request used buffered fallback.

The initial [CI run](https://github.com/YoungLionOrganization/ddm-core/actions/runs/52672605266)
failed during the Clang test build. Local strict Clang compilation
reported a signedness conversion from std::bit_width to size_t in
group_count. The revision above makes the conversion explicit. Both
binary translation units compiled with Clang and -Wall -Wextra
-Wconversion -Werror. The full local matrix above was rerun after
the fix.
