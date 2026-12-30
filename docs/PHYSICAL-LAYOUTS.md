# DDM-38 · Physical layouts (5.1.7.4)

## In-memory scope

Include ddm/binary.hpp. PhysicalDescriptor revision 1 describes how
to find byte ranges in an existing buffer. It carries a typed layout
and borrows any native size_t arrays. Keep these alive and stable
through each call and while using the result. This is independent of
logical type, text interpretation, presence, nullability and defaults.
The same slot arithmetic can be used with different profile adapters
after their own framing and metadata checks.

The [encoding operations](ENCODING-DESCRIPTORS.md) retain their
existing parameter set. The physical helpers share EncodingLimits
and checked size arithmetic. They do not select or execute a codec.
[WD-013](WIRE-DECISIONS-OPEN.md) remains open. No new file identifiers,
overflow policies or persisted native metadata are defined here.

## Measurements and lookup

Pass a descriptor and limits to measure_physical. PhysicalSize reports
count, logical_bytes, payload_bytes, context_bytes and stored_bytes.
The last is payload plus context. Descriptor objects, allocator overhead
and unused buffer capacity outside the layout are excluded.

Pass the same descriptor, exact payload byte count, logical ordinal
and limits to locate_physical. Success returns PhysicalRange with a
stored flag, byte offset from the payload start and byte length. Both
helpers are noexcept, use constant additional space, require no caller
scratch and never read the payload. Callers must supply the correct
extent and maintain the association between metadata and payload.

| Parameter type | Count | Logical bytes | Payload bytes | Native context |
| --- | --- | --- | --- | --- |
| SmallInlineLayout | lengths.size() | sum of lengths | count × capacity | one length per slot |
| SparseLayout | count | count × width | ordinals.size() × width | one ordinal per stored slot |
| TiledLayout | rows × columns | count × width | count × width | none |

**SMALL_INLINE.** Each slot reserves the same positive capacity.
Length must fit. Slot i starts at i × capacity. Return its occupied
prefix only. A zero length still yields stored = true. Unused bytes
have no prescribed content. There is no overflow tail.

**Sparse.** Each stored slot has the same positive width. Ordinals
must be strictly increasing and below count. The position of an
ordinal in that array times width gives its offset. An absent ordinal
inside the logical domain yields {false, 0, 0}. A gap leaves its
interpretation to the caller. For indices [0, 2, 6] and width two,
ordinal six starts at byte four.

**Tiled.** Both tile dimensions and cell width must be positive.
Either grid dimension may be zero. Tiles are arranged in row-major
order and cells in each tile also follow row-major order. Clip the
bottom and right edges without padding. For a 3 × 5 grid with
2 × 3 tiles, the physical sequence of logical ordinals is
0, 1, 2, 5, 6, 7, 3, 4, 8, 9, 10, 11, 12, 13, 14.
The implementation counts cells in complete bands, then earlier
tiles in the current band, then cells preceding the requested one
inside its clipped tile. These disjoint counts fit the checked grid
extent even for tile dimensions larger than the grid.

## Validation and costs

Both calls enforce count and stored byte limits before scanning any
metadata. Dense logical sizes are checked directly. The inline logical
limit is checked as lengths accumulate. Every successful query checks
the whole context. Inline work is linear in slot count. Sparse work
is linear in stored count including validation, followed on lookup
by binary search. Tiled work is constant. For repeated calls these
costs recur. No cached validation state is trusted.

| BinaryError | Conditions |
| --- | --- |
| invalid_width | Unsupported revision, zero capacity, width or tile dimension, invalid metadata or extra payload |
| integer_overflow | A required dimension, byte product or stored sum exceeds size_t |
| work_limit | Count, storage or logical extent exceeds its respective limit |
| truncated_input | Payload too short or ordinal outside the logical domain |

## Evidence and reproduction

Linux x86-64, GCC 14.2, ddm-core
`719f6bfa96e386b5a3a279539d93ea305a70b8206bd9b994b1995a05472bf1e7`.
The [1.1 specification](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent capacity vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/schema-capacity.md)
define and exercise SchemaDDM capacity and overflow separately.
File corpus checks measure compatibility with existing behavior.
In tests/binary.cpp, test_physical_layouts and test_physical_limits
exercise src/binary.cpp including full permutations for 72 tile
shapes, exact and short limits, invalid final indices, maximum
extents and overflow. The DDM-37 operation checks still run.

Use the [strict Make and binary sanitizer checks](UINT-BIT-PACKING.md#51513-and-5154--evidence),
[Release and installed consumer procedure](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter checks](CONTAINER-EXTRACTION.md#reproduction) with OpenSSL,
Zstd, Deflate and mapping toggled together.

For independent installed C++20 clients use Python with n from 0
through 50 for each family. Set w = n % 7 + 1 and account for native
context with struct.calcsize('P') per entry on this platform. Compare
all five sizes using the table above, then every stored flag, offset
and length with exact limits and zero scratch.

- Inline uses n slots of capacity w and lengths (3 × i) % (w + 1).
- Sparse uses n positions of width w. Keep i when i % 3 equals 1.
  Use the index in the filtered list for the physical position.
- Tiled uses the following enumeration, with offsets advanced in
  physical order. Repeat with the final expected offset increased
  by one and require a failed comparison.

```python
h, c, a, b = n % 8, n % 11, n % 5 + 1, n % 4 + 1
slots = [None] * (h*c)
offset = 0
for top in range(0, h, a):
    for left in range(0, c, b):
        for row in range(top, min(h, top+a)):
            for col in range(left, min(c, left+b)):
                slots[row*c+col] = (True, offset, w)
                offset += w
```

Strict GCC Make binary and document tests passed. The binary suite
passed under ASan and UBSan. Both binary translation units compiled
with Clang and -Wall -Wextra -Wconversion -Werror. Each installed
client matched 153 layouts and 3,335 ordinals and rejected the altered
offset. Each Release configuration passed 20 CTests, seven installed
consumers, 397 independent file cases without errors or skips, 19 lazy
checks, 19 each mapped and buffered and 35 Blob checks including large
cases at each of one and four workers. With mapping disabled the mapped
request used buffered fallback.
