# DDM-32 · Integer frame of reference

## 5.1.6.1 · Using the binary API

A frame groups equally wide little-endian slots. The caller chooses
unsigned magnitude or signed two's complement. Keep the returned plan,
order, exact base bytes and packed residual bytes together in memory.
The plan reports count, residual bits per value and total bytes for the
residual stream. Budget the original slot width separately for the base.

```cpp
#include <array>
#include <ddm/binary.hpp>

bool example() {
    using B = std::byte;
    const std::array slots{B{64}, B{66}, B{15}, B{65}, B{66}, B{15},
                           B{69}, B{66}, B{15}, B{73}, B{66}, B{15}};
    const auto order = ddm::FrameOrder::unsigned_magnitude;
    const auto estimate = ddm::plan_integer_frame(slots, 3, order);
    const auto* plan = std::get_if<ddm::IntegerFramePlan>(&estimate);
    if (!plan || plan->residual_bytes != 2) return false;
    std::array<B, 3> base{}, value{};
    std::array<B, 2> packed{};
    const auto encoded = ddm::pack_integer_frame(slots, 3, order, base, packed);
    const auto* actual = std::get_if<ddm::IntegerFramePlan>(&encoded);
    return actual && *actual == *plan &&
           ddm::read_integer_frame_at(base, packed, *actual, order, 2, value)
               == ddm::BinaryError::none &&
           value == std::array{B{69}, B{66}, B{15}};
}
```

The minimum is 1,000,000. The four residuals 0, 1, 5 and 9 fit in
four bits each, giving bytes 10 95 in hexadecimal. Constant frames
use one zero bit per entry. Empty frames and incomplete slots are invalid.
Inputs need to remain alive and unchanged during each call. The helpers
retain no references. Encoding computes its own plan before writing.

## Arithmetic and bounds

In src/binary.cpp, comparing signed values flips the high bit of the
last byte. This adds the same bias to every signed value and makes the
bytewise order unsigned. Subtraction propagates borrow from the low
byte. The highest nonzero byte of the range determines the width.
The original minimum is copied unchanged. Differences are packed low
bit first with zero tail padding using the [UINT primitives](UINT-BIT-PACKING.md).

Indexed lookup checks the dimensions, ordinal and final padding before
using the checked bit offset. It adds the difference to the biased base
once to check for carry beyond the slot, then again to write the result
and undo the bias. It validates only the selected sum. The caller
supplies the order and the exact base span, whose length defines the
reconstructed width. No header records those choices.

| Condition | BinaryError |
| --- | --- |
| Zero width, empty frame, incomplete slots, unsupported order, inconsistent shape, dirty padding or overlap | invalid_width |
| Arithmetic overflow or sum outside the selected numeric range | integer_overflow |
| Short residual input or absent ordinal | truncated_input |
| A destination lacks capacity | insufficient_output |

Written prefixes must be mutually disjoint and separate from the inputs.
Errors preserve all destinations. Planning and packing take linear work
in the source bytes. Lookups take linear work in one slot, independent
of ordinal. All use constant auxiliary storage without heap allocation.

## Evidence

Linux x86-64, GCC 14.2, ddm-core
`124f4eab3aea56a24591723968644cb98ef074d451065d866546b715155c8f79`.
The [1.1 specification](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent packed vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-bits.md)
establish the existing bit ordering. The frame tests are local arithmetic
controls. No file mode, signed packing grammar or wire descriptor changed.

In tests/binary.cpp, test_integer_frames covers the example, negative
and mixed signs, constant frames, borrow and carry chains and full signed
ranges in 9, 17 and 33 bytes. For [-129, -1, 0, 1, 128] the residuals
use nine bits and yield 00 00 05 12 14 10. test_frame_limits covers
short buffers, aliasing, invalid shapes, dirty padding, overflow and
preservation of outputs. Run the [strict Make and sanitizer checks](UINT-BIT-PACKING.md#51513-and-5154--evidence),
[Release and consumer procedure](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter checks](CONTAINER-EXTRACTION.md#reproduction) with OpenSSL,
Zstd, Deflate and mapping toggled together.

For installed-client checks use Python random.Random(32) once. Iterate
slot widths w of 1, 2, 3, 5, 8, 9, 17, 33 and 65 bytes, then unsigned
and signed order, then residual widths b of 1, 3, 7, 8*w-1 and 8*w.

```python
bias = (1 << (8*w - 1)) if signed else 0
lo = r.randrange(0, (1 << (8*w)) - (1 << b) + 1) - bias
values = [lo + r.getrandbits(b) for _ in range(11)] + [lo, lo + (1 << b) - 1]
raw = b"".join(n.to_bytes(w, "little", signed=signed) for n in values)
base = min(values).to_bytes(w, "little", signed=signed)
stream = sum((n - min(values)) << (b*i) for i, n in enumerate(values))
packed = stream.to_bytes((13*b + 7)//8, "little")
```

Compare the dimensions, base, payload and every reconstructed slot in
reverse order with a C++20 client linked to each installed static
library. Repeat with bit zero of the final expected payload byte flipped.

Strict Make and the binary AddressSanitizer and UndefinedBehaviorSanitizer
checks passed. Both installed clients matched 90 frames and 1,170 indexed
values and detected the modified byte. The example compiled and ran against
the provider-disabled installation. Each configuration passed 20 CTests,
seven installed consumers, 397 independent cases without errors or skips,
19 lazy checks, 19 each mapped and buffered and 35 Blob checks including
large cases at each of one and four workers.
