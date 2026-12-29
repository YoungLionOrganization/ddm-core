# DDM-31 · Optional packed UINT buffers

## 5.1.5.3 · Using the binary API

Keep the packed payload and its two masks in separate caller-owned
buffers. The element count and positive bit width are supplied by the
caller. The masks each occupy ceil(count / 8) bytes. Bit zero is the
low bit of the first byte. Unused high bits must be clear.

| Present | Valid | State | Slot contents |
| --- | --- | --- | --- |
| 0 | 0 | missing | zero filler |
| 1 | 0 | null_value | zero filler |
| 1 | 1 | value | unsigned magnitude, including zero |
| 0 | 1 | invalid | rejected |

For example, [0, NULL, 0, 1] uses four one-bit slots. Its presence,
validity and packed bytes are 0f, 0d and 08 respectively.

```cpp
#include <array>
#include <ddm/binary.hpp>

bool example() {
    using B = std::byte;
    const std::array present{B{15}}, valid{B{13}};
    const ddm::UIntMasks masks{present, valid};
    const std::array slots{B{0}, B{0}, B{0}, B{1}};
    std::array<B, 1> packed{}, slot{};
    if (ddm::pack_optional_uint_bits(slots, 4, 1, masks, packed) != ddm::BinaryError::none)
        return false;
    ddm::OptionalUIntView view;
    if (view.open(packed, 4, 1, masks) != ddm::BinaryError::none)
        return false;
    const auto result = view.read(1, slot);
    const auto* state = std::get_if<ddm::UIntSlotState>(&result);
    return state && *state == ddm::UIntSlotState::null_value;
}
```

The [dense packing rules](UINT-BIT-PACKING.md) apply to all slots.
Each slot consumes ceil(bits / 8) bytes before packing and exactly bits
after packing. Use packed_uint_size for the payload alone. The masks
remain unchanged. Invalid masks or nonzero filler give invalid_width.
Packing checks the entire source before writing. Zero count requires
empty inputs and a positive width.

In src/binary.cpp, open checks mask lengths and padding, presence
implications, packed extent, tail and every nonvalue slot. A failed
open keeps the previous view intact. Keep the borrowed masks and
payload alive and unchanged for every view copy. A default view is empty.
Read returns a variant of UIntSlotState and BinaryError. Only value
writes a complete little-endian slot. Missing and NULL allow an empty
output. The written prefix must be disjoint from all input buffers.

Packing and opening use constant scratch without heap allocation.
Opening scans the masks and all nonvalue filler. After validation a
lookup checks the selected mask bits. A numeric read costs at most a
slot plus the final padding check. Other states take constant time.
No default value is resolved.

## Compatibility and evidence

The state rules follow the [SchemaDDM mode 12 description](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and existing mask ordering illustrated by [schema-writer controls](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/schema-writer.md).
The three spans are an in-memory API. The independent corpus covers
existing document formats. No combined file layout was introduced.
DDM 1.1 mode 8 remains limited to 1 through 64 bits.

Tested ddm-core `9e4ede20105a61a37a8fee209d140e2d650ec6b18ce4ab4d00b420dc3282b40d`
on Linux x86-64 with GCC 14.2. In tests/binary.cpp, test_optional_uint_bits
checks the four-value example and 19 ordinals at each width from 1
through 264. Expected masks are de 7b 07 and 9c 73 06. An independent
scalar loop sets payload bits individually. Reverse lookup verifies
the exact state, payload and guard bytes. test_optional_uint_errors
covers invalid masks, dirty tail and filler, short input and output,
overlap, arithmetic boundaries and continued access after a failed open.

Follow the [binary sanitizer and Make checks](UINT-BIT-PACKING.md#51513-and-5154--evidence),
[Release and installed consumer procedure](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter checks](CONTAINER-EXTRACTION.md#reproduction) with OpenSSL,
Zstd, Deflate and mapping toggled together.

For installed controls use Python random.Random(31) once and iterate
widths 1, 7, 9, 17, 33, 65, 71, 129, 133, 257 and 264. For each width
generate thirteen slots cycling missing, NULL, zero and random UINT.
Draw getrandbits(width) only for random values. The masks are ee 0e
and cc 0c. Compute expected bytes independently.

```python
numbers = [r.getrandbits(width) if i % 4 == 3 else 0 for i in range(13)]
value = sum(n << (width * i) for i, n in enumerate(numbers))
expected = value.to_bytes((width * 13 + 7) // 8, "little")
```

Embed the fixed-slot input and expected arrays in a C++20 client
against each installed static library. Compare packed bytes and
all indexed states, values and unwritten sentinel slots. Repeat with
the first expected byte changed to 254.

Strict Make and the binary AddressSanitizer and UndefinedBehaviorSanitizer
checks passed. Both installed clients matched eleven Python controls and
rejected the modified byte. The example above compiled and ran against
the provider-disabled installation. Each configuration passed 20 CTests,
seven installed consumers, 397 independent cases without errors or skips,
19 lazy checks, 19 each mapped and buffered and 35 Blob checks including
large cases at each of one and four workers.
