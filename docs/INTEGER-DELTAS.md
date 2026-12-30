# DDM-33 · First-order integer differences with restarts

## 5.1.6.2 · Planning and packing

Include ddm/binary.hpp. Supply nonempty equal-width little-endian slots,
a [FrameOrder](INTEGER-FRAMES.md) and a positive restart interval.
For [100, 102, 105, 109] with interval four the checkpoint is 100.
The differences are +2, +3 and +4. The three-bit magnitudes occupy
two bytes, 1a 01 in hexadecimal. All sign bits are clear.

```cpp
#include <array>
#include <ddm/binary.hpp>

bool example() {
    using B = std::byte;
    const std::array values{B{100}, B{102}, B{105}, B{109}};
    const auto order = ddm::FrameOrder::unsigned_magnitude;
    const auto estimate = ddm::plan_integer_deltas(values, 1, order, 4);
    const auto* plan = std::get_if<ddm::IntegerDeltaPlan>(&estimate);
    if (!plan || plan->bits != 3) return false;
    std::array<B, 1> starts{}, signs{}, scratch{}, out{};
    std::array<B, 2> magnitudes{};
    const auto result = ddm::pack_integer_deltas(values, 1, order, 4, starts, signs, magnitudes);
    const auto* actual = std::get_if<ddm::IntegerDeltaPlan>(&result);
    return actual && *actual == *plan &&
           ddm::read_integer_delta_at(starts, signs, magnitudes, *actual, 3, 3, scratch, out)
               == ddm::BinaryError::none && out[0] == B{109};
}
```

Keep the returned plan and three separate buffers together. Allocate
checkpoint_bytes, sign_bytes and magnitude_bytes respectively. Packing
computes the plan again before writing. Only the written prefixes need
to be disjoint from each other and the input. Failures preserve all
destinations. No helper retains references or allocates heap memory.

Every block starts with an unchanged slot. Each other ordinal contributes
one negative flag and one absolute difference. Zero always has a clear
flag. Both streams start at the low bit, with zero high padding. The
global magnitude width is the largest difference's bit length, at least
one. Interval one gives two empty streams. An interval larger than the
count produces a single block. Cross-block jumps do not affect width.

The implementation in src/binary.cpp compares signed slots using the
same high-bit bias as integer frames. It subtracts the smaller ordered
value from the larger with bytewise borrow, so even a minimum-to-maximum
transition fits the original width as an unsigned magnitude. The sign
is independent of the source interpretation. Planning and packing take
linear work in the source bytes with constant scratch.

## 5.1.6.4 · Indexed reads

Pass exact input lengths, one writable slot of scratch and a separate
output slot. Both writable prefixes must be disjoint from all inputs.
For ordinal i and interval r, block = floor(i / r) and steps = i mod r.
The first difference in that block has index i minus steps minus block.
No index table or scan of earlier blocks is needed.

The reader checks global dimensions and tail padding, then checks the
step budget. A checkpoint needs zero steps. Each step updates scratch
in biased order with carry or borrow and checks range immediately.
Only success copies scratch into output. Scratch may change on error.
The reader checks arithmetic and negative zero only along the selected
path. Reading one ordinal does not certify unrelated blocks. Work is
proportional to width times (steps + 1).

| BinaryError | Examples |
| --- | --- |
| invalid_width | Invalid plan, overlap, dirty padding, negative zero or extra input |
| truncated_input | Absent ordinal or short stream |
| insufficient_output | Inadequate scratch or destination |
| integer_overflow | Unrepresentable shape or intermediate value |
| work_limit | Fewer steps allowed than required |

## Evidence

Linux x86-64, GCC 14.2, ddm-core
`7c40b13324481c7c32b71e38404f1d54243691df60622ba64e8adbf00ea4ccbe`.
The [1.1 specification](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent packed vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-bits.md)
establish the existing bit order. These delta buffers are an in-memory
API. No persisted grammar, profile or mode changed. The file corpus
checks compatibility separately from the local delta controls.

In tests/binary.cpp, test_integer_deltas compares exact checkpoints,
signs, magnitudes and every ordinal against source slots. Cases include
a partial block, descending and repeated values, mixed signs, full
signed ranges and carry chains through 9, 17 and 33 bytes.
test_delta_limits exercises malformed plans, overflow before a later
recovery, disjointness, failure atomicity, corrupted padding and access
to an independent block following an invalid one.

Use the [strict Make and binary sanitizer checks](UINT-BIT-PACKING.md#51513-and-5154--evidence),
[Release and installed consumer procedure](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter checks](CONTAINER-EXTRACTION.md#reproduction) with OpenSSL,
Zstd, Deflate and mapping toggled together.

For the installed C++20 clients generate independent controls with Python
random.Random(33) once. In nested order use widths w of 1, 2, 3, 5, 8,
9, 17, 33 and 65 bytes, unsigned then signed, then intervals k of
1, 2, 3, 7, 16, 19 and 31.

```python
bias = (1 << (8*w - 1)) if signed else 0
values = [r.getrandbits(8*w) - bias for _ in range(19)]
values[4] = values[3]
starts = values[::k]
ds = [v - values[i-1] for i, v in enumerate(values) if i % k]
bits = max(1, max(map(abs, ds), default=0).bit_length())
flags = sum((d < 0) << i for i, d in enumerate(ds))
payload = sum(abs(d) << (i*bits) for i, d in enumerate(ds))
```

Serialize the controls as little-endian bytes with w bytes per source
and checkpoint, rounding the two unsigned bit streams up to whole
bytes. Compare both plans and all streams, then read in reverse order
with exact and one-short budgets where applicable. Repeat with bit zero
of the final expected payload byte flipped.

Strict Make and binary AddressSanitizer and UndefinedBehaviorSanitizer
checks passed. Each installed client matched 126 sequences and 2,394
indexed values and detected the modified byte. The example compiled and
ran against the provider-disabled installation. Each configuration
passed 20 CTests, seven installed consumers, 397 independent cases
without errors or skips, 19 lazy checks, 19 each mapped and buffered
and 35 Blob checks including large cases at each of one and four workers.
