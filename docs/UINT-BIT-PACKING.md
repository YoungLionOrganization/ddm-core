# DDM-30 · Unsigned bit packing in memory

## 5.1.5.1 · Binary API

Include ddm/binary.hpp. Each little-endian magnitude occupies exactly
ceil(bits / 8) bytes. Pass the number of slots and their common positive
bit width separately. A zero count has zero payload size. For example,
the second three-bit value below straddles no boundary, while the third
starts in the first byte and ends in the second.

```cpp
using B = std::byte;
const std::array slots{B{1}, B{7}, B{4}};
std::array<B, 2> packed{};
std::array<B, 1> third{};
if (ddm::pack_uint_bits(slots, 3, 3, packed) == ddm::BinaryError::none) {
    // packed contains 0x39, 0x01
    const auto status = ddm::unpack_uint_bits_at(packed, 3, 3, 2, third);
    // On success third[0] is B{4}.
}
```

Use `packed_uint_size(count, bits, bytes)` before provisioning storage.
The bit product must fit size_t. All three functions leave their output
unchanged on error. Input lengths must be exact. A larger destination
keeps its suffix. Its written prefix must be disjoint from the input.

| BinaryError | Condition |
| --- | --- |
| invalid_width | Zero width, excess input, overlap or dirty packed padding |
| integer_overflow | Dimension overflow or a slot exceeding the requested width |
| truncated_input | Short input or missing ordinal |
| insufficient_output | Short destination |

### 5.1.5.1.1 and 5.1.5.1.2 · Bounds

In src/binary.cpp, extraction checks the ordinal before multiplying by
width. The checked total bit extent bounds every cursor advance. Each
transfer takes the smaller of the remaining bits and room in each byte.
The indexed read touches the selected bytes and checks final padding.
The returned slot has zero high padding. Packing validates every partial
slot before modifying the destination and copies aligned inputs directly.
Both operations use constant scratch and require no allocation. Runtime
scales with the selected slot for reading and the full input for writing.

The planner in src/writer.cpp uses the same checked size function.
The [DDM 1.1 mode 8 contract](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
continues to require 1 through 64 bits. tests/document.cpp checks the
reader rejects a 65-bit descriptor with a complete nine-byte payload.
Wider raw buffers carry no wire header or additional type identity.
Signed transforms and optional validity remain open.

### 5.1.5.1.3 and 5.1.5.4 · Evidence

Linux x86-64, GCC 14.2, ddm-core
`b07891d06b2b373ac8639de5151cddf299d1be7b16ae8fc02124894db3422002`.
In tests/binary.cpp the [independent nine-bit fixture](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-choice.md)
yields bytes 01 02 00 3c 00. Local controls extend beyond the wire range.
For two 65-, 129- or 257-bit slots with endpoint bits set, the expected
packed bytes at the start, shared boundary and end are 01, 03 and 02.
Every other byte is zero. A separate one-bit scalar loop constructs
expected output for eleven values at every width from 1 to 264.
Extraction visits ordinals in reverse order. Tests include final partial
bytes, invalid late slots, dirty padding, zero count and width, maximum
size_t, short spans, overlap and unchanged sentinels.

Run `make test-binary test-document CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`.
For the binary sanitizer check compile src/binary.cpp and tests/binary.cpp
with GCC and `-std=c++20 -Iinclude -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer`
and execute the result. Follow the [Release and consumer procedure](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter commands](CONTAINER-EXTRACTION.md#reproduction) with OpenSSL,
Zstd, Deflate and mapping toggled together.

For an independent installed-client control, use Python random.Random(30)
once. For widths 1, 7, 9, 17, 33, 65, 71, 129, 133, 257 and 264 in order,
draw thirteen getrandbits(width) integers each. Concatenate their fixed
slot bytes in little-endian order. Independently compute the packed
payload with Python arbitrary-precision arithmetic.

```python
value = sum(n << (width * i) for i, n in enumerate(numbers))
expected = value.to_bytes((width * len(numbers) + 7) // 8, "little")
```

Embed those arrays in a C++20 client linked against each installed static
library. Compare the full packed output and every indexed read from the
Python bytes. Repeat with the first expected byte replaced by 254.

Strict Make and the binary sanitizer check passed. Both installed clients
matched all eleven Python controls and rejected the modified byte.
Each Release configuration passed 20 CTests, seven installed consumers,
397 independent cases with no errors or skips, 19 lazy checks, 19 each
mapped and buffered and 35 Blob checks including large cases at each
of one and four workers.
