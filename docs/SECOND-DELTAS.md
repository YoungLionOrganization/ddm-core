# DDM-34 · Second differences with bounded replay

## 5.1.6.3 · In-memory revision 1

For [100, 102, 105, 109] with interval four, keep checkpoint 100.
The increments are 2, 3 and 4. Encode 2, 1 and 1 in two bits each.
The sign byte is zero and the magnitude byte is 0x16. Compare the
[three-bit first differences](INTEGER-DELTAS.md). A changing slope
can also increase space. A jump from 0 to 255 and back to 0 needs
nine bits for the magnitude of −510.

Use ddm/binary.hpp with a nonempty sequence of fixed-width little-endian
slots, an explicit FrameOrder and a positive interval. Call
plan_second_deltas and retain the SecondDeltaPlan. Allocate three
separate buffers using shape.checkpoint_bytes, shape.sign_bytes and
shape.magnitude_bytes. Pass the same parameters and these buffers to
pack_second_deltas. It repeats planning and checks all capacities and
overlap before any writes. Written prefixes must be disjoint from each
other and the source. Suffixes remain untouched.

Each block begins with a verbatim slot and resets the slope. Its
second slot contributes the ordinary difference. For each subsequent
slot x with predecessor y and earlier value z, encode x − 2y + z.
Each change contributes a negative flag and its absolute magnitude.
Zero is positive. Both streams use low bits first with zero high padding.
All magnitudes share the smallest sufficient positive width, including
the initial differences. Interval one leaves both streams empty.
Interval two produces only first differences. The last block may be
short, including when the interval exceeds the sequence length.

The signed order flips the top bit of each slot for arithmetic. This
adds a constant bias that cancels in differences. A scan in base 256
determines the sign from the final carry. A second scan applies that
sign to the coefficients and emits the magnitude, including any extra
bit. Planning and packing take linear time in input bytes and constant
additional space. All three operations are noexcept and allocation-free.

## Reading one ordinal

Pass read_second_delta_at the exact three input spans, the returned
plan, ordinal, replay limit, two contiguous scratch slots and one
output slot. Keep the writable prefixes separate from each other and
all inputs. Version values other than 1 return invalid_width. The
[other error categories](INTEGER-DELTAS.md#5164--indexed-reads) are
shared with first differences.

The reader checks global dimensions and padding, then loads the closest
preceding or matching checkpoint. For the first step add the signed
change. Thereafter predict twice the current value minus the previous
one, add the signed change and swap scratch roles. Only the combined
value must fit on each step. An out-of-range intermediate fails even
if a later change would recover. Scratch can change on failure. Output
is copied only on success.

Replay requires exactly ordinal % interval steps. Work is proportional
to width times (steps + 1). Negative zero and overflow are checked only
along that path. Reading one value cannot certify other blocks, later
changes or globally minimal bit width. There is no persisted descriptor
or change to the file format.

## Reproduction

Linux x86-64, GCC 14.2, ddm-core
`94f61bbd26d515cd7a595427a38b3fb2a71806648a7ed0a61030795884fd971a`.
The [1.1 specification](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent packed vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-bits.md)
establish the existing bit order. These delta buffers are an in-memory
API. No persisted grammar, profile or mode changed. The file corpus
checks compatibility separately from the local delta controls.

In tests/binary.cpp, test_second_deltas compares exact checkpoints,
signs, magnitudes and every ordinal against source slots. Cases include
a partial block, constant slopes and oscillations, mixed signs, full
signed ranges and carry chains through 9, 17 and 33 bytes.
test_second_limits exercises malformed plans, overflow before a later
recovery, disjointness, failure atomicity, corrupted padding and access
to an independent block following an invalid one.

Use the [strict Make and binary sanitizer checks](UINT-BIT-PACKING.md#51513-and-5154--evidence),
[Release and installed consumer procedure](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter checks](CONTAINER-EXTRACTION.md#reproduction) with OpenSSL,
Zstd, Deflate and mapping toggled together.

For the installed C++20 clients generate independent controls with Python
random.Random(34) once. In nested order use widths w of 1, 2, 3, 5, 8,
9, 17, 33 and 65 bytes, unsigned then signed, then intervals k of
1, 2, 3, 7, 16, 19 and 31.

```python
bias = (1 << (8*w - 1)) if signed else 0
values = [r.getrandbits(8*w) - bias for _ in range(19)]
values[4] = values[3]
starts = values[::k]
ds = [v - values[i-1] - (values[i-1] - values[i-2] if i % k > 1 else 0)
      for i, v in enumerate(values) if i % k]
bits = max(1, max(map(abs, ds), default=0).bit_length())
flags = sum((d < 0) << i for i, d in enumerate(ds))
payload = sum(abs(d) << (i*bits) for i, d in enumerate(ds))
```

Serialize the controls as little-endian bytes with w bytes per source
and checkpoint, rounding the two unsigned bit streams up to whole
bytes. Compare both plans and all streams, then read in reverse order
with exact and one-short budgets where applicable. Repeat with bit zero
of the final expected payload byte flipped.

Strict GCC Make binary and document tests passed. The binary suite
passed under AddressSanitizer and UndefinedBehaviorSanitizer. Both
installed clients matched 126 sequences and 2,394 ordinals apiece
and rejected the altered control. Each configuration passed 20 CTests,
seven installed consumers and 397 independent scenarios without skips
or errors. Each also passed 19 lazy checks, 19 mapped and 19 buffered
cases and 35 Blob cases at both one and four workers. The disabled
build used buffered fallback for the mapped request.

The binary regression suite includes [frames](INTEGER-FRAMES.md) and
[first differences with bounded lookup](INTEGER-DELTAS.md). Together
with revision 1 these cover all four children of 5.1.6.
