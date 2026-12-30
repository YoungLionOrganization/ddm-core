# DDM-41 · Capacity and relocation policies (5.1.8)

## Placement

Use ddm/binary.hpp with caller-owned byte values. A CapacityPolicy
selects a positive uniform capacity and an OverflowPolicy. Every
value has a CapacityRecord containing a marker, actual length and
tail-relative offset. One payload contains all fixed slots, followed
by a contiguous tail in ordinal order. Neither the records nor the
payload define a file format.

| Policy | Length ≤ capacity | Length > capacity | Chunk size |
| --- | --- | --- | --- |
| fixed | local | invalid_width | zero |
| whole | local | external | zero |
| chunked | local | chunks | positive |

A local entry begins at ordinal × capacity, has offset zero and
zero-filled slack. Empty entries are real byte strings. The caller
keeps presence, validity and logical type information separately.
An external value occupies no part of its inline slot. The entire
slot is zero and the complete value begins at inline_bytes + offset.

Whole overflow reserves exactly the actual length. Chunked overflow
rounds each value up separately to a multiple of chunk_size. The final
chunk has zero padding. An exact multiple has no extra chunk. Adjacent
targets cannot share padding. For capacity two and chunk size two,
ABC occupies two chunks, AB and C followed by a zero byte. A subsequent
overflow value starts at tail offset four. Under whole overflow its
offset would be three.

## Calling and relocating

1. Build CapacitySource from a span of read-only byte spans or from an
   existing CapacityTable. Call plan_capacity with the desired policy
   and EncodingLimits. The resulting CapacityPlan reports count, the
   sum of actual lengths, inline and tail byte counts and stored_bytes.
   Stored size includes count × sizeof(CapacityRecord) and both payload
   regions. Descriptor objects and excess caller capacity are excluded.
2. Supply at least count records and inline_bytes + tail_bytes payload
   bytes to pack_capacity. It checks the plan again. Keep both written
   prefixes disjoint from each other and from all input bytes, including
   any input span array or source table metadata. Failed calls preserve
   both outputs. Spare destination capacity is untouched.
3. Build CapacityTable with the target policy and exact written spans.
   The record span defines count. validate_capacity recomputes extents,
   markers and offsets from lengths before trusting any reference.
   It checks the exact payload size, metadata separation and all padding.
   Arbitrary changes to occupied bytes require independent integrity
   checks. Structural validation alone cannot detect them.
4. Use read_capacity to borrow the actual bytes or read_capacity_chunk
   with a zero-based chunk index within a chunks entry. Both check the
   entire table before exposing any value. Neither returns padding.
5. To relocate, repeat steps 1–3 with the old table as source and
   disjoint storage. The implementation recomputes each destination
   reference and copies actual bytes directly. Increasing capacity can
   move a tail value inline. Shrinking it can move the value out again.
   Keep all views and underlying memory stable while in use. The caller
   chooses when to replace the original table after success.

## Limits and errors

The same count, logical and stored limits apply independently to
source and destination tables. Budget for their simultaneous lifetime
when relocating. All helpers are noexcept and use constant local state
without allocation or caller scratch. Planning from raw spans visits
each length. Full validation costs at most linear work in record count
plus payload size. Each read repeats validation. Packing adds linear
work in destination storage and the bytes copied.

| BinaryError | Examples |
| --- | --- |
| invalid_width | Invalid policy, disallowed overflow, bad marker, gap, overlap, nonzero padding, excess payload or chunk request on a non-chunked entry |
| truncated_input | Short payload, absent ordinal or absent chunk |
| insufficient_output | Short destination record or payload span |
| integer_overflow | Unrepresentable capacity product, logical sum, rounded extent or aggregate storage |
| work_limit | Count, logical bytes or total stored bytes over budget |

## Evidence and reproduction

Linux x86-64, GCC 14.2, ddm-core
`6b9032c8fb7b9c28fdc7cb3358ac3f9f652b08cbb4f54659cef450c6293b3ce7`.
The [1.1 specification](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent capacity vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/schema-capacity.md)
supply a whole-overflow control. In tests/binary.cpp, test_capacity
checks the capacity-two ABC case with offset zero, actual length three
and two zero inline bytes. It also checks relocation and final chunks.
test_capacity_limits exercises malformed data, limits and failure
atomicity against src/binary.cpp. Chunk placement is in memory only.
[WD-013](WIRE-DECISIONS-OPEN.md) remains open. Existing file readers,
writers and independent conformance cases are unchanged.

Use the [strict Make and binary sanitizer checks](UINT-BIT-PACKING.md#51513-and-5154--evidence),
[Release and installed consumer procedure](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter checks](CONTAINER-EXTRACTION.md#reproduction) with OpenSSL,
Zstd, Deflate and mapping toggled together.

For independent installed C++20 clients initialize Python random.Random(41)
once as r. In nested order use fixed, whole and chunked with chunk sizes
1, 3 and 16 for the last policy. Set k to zero for the first two.
Use capacities cap of 1, 2, 7 and 32 and counts n of 0, 1, 2, 3, 7,
16 and 33.

```python
values = [r.randbytes(r.randrange(cap+1 if fixed else cap*3+1))
          for _ in range(n)]
slots, tail, records = bytearray(), bytearray(), []
for v in values:
    external = len(v) > cap
    marker = ('chunks' if k else 'external') if external else 'local'
    records.append((marker, len(v), len(tail) if external else 0))
    slots.extend(bytes(cap) if external else v.ljust(cap, bytes(1)))
    if external:
        tail.extend(v)
        if k:
            tail.extend(bytes(-len(v) % k))
```

Compare both plans at exact limits, every record and slots + tail.
Validate the independently generated table and compare every returned
value and every occupied chunk with slices of the originals. Repeat
with the low bit of the final expected byte flipped and require a
failed comparison.

Strict GCC Make binary and document tests passed. The binary suite
passed under ASan and UBSan. Both binary translation units compiled
with Clang and -Wall -Wextra -Wconversion -Werror. Each installed
client matched 140 tables and detected the altered byte. Each Release
build passed 21 CTests, seven installed consumers, 397 independent
file cases without errors or skips, 19 lazy checks, 19 each mapped
and buffered and 35 Blob checks including large cases at each of one
and four workers. Disabled mapping used buffered fallback.
