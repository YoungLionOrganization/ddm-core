# DDM-25 · Explicit bit-packed UINT sequences

## 6.2.7.5 · Conversion to PackedDDM 1.1 mode 8

Use `SequenceLayout::bit_packed` with the PackedDDM profile in
[writer.hpp](../include/ddm/writer.hpp). For example, given a live
reader for a list of unsigned integers, request a 1 MiB expansion cap
and a 64 KiB output cap with

```cpp
auto result = ddm::repack_sequence_bounded(
    reader, ddm::Profile::packed, ddm::SequenceLayout::bit_packed,
    {.max_materialized_bytes = 1024 * 1024, .max_output_bytes = 65536});
```

Inspect the result for DocumentError. The [two caps](SEQUENCE-BUDGETS.md)
cover different resources. The original repack_sequence still applies one
cap to both. From the command line, use a fresh destination path.

```sh
ddm-inspect repack input.ddm output.ddm packed bit-packed
ddm-inspect validate output.ddm
```

For direct construction, supply homogeneous RecordValueInput views
of type ValueType::unsigned_integer to encode_sequence with the same
profile and layout. Keep their storage valid throughout the call.
The writer accepts nonempty little-endian magnitudes with at most
64 significant bits. Extra high zero bytes are allowed. Decoding returns
minimal nonempty bytes, so applications needing the original padding
should keep the source representation. NULL, mixed types, signed values
and required custom type registries cannot be represented by this target.

The writer retains the specified metadata widths and feature order.
A count that does not fit the supplied length width fails. Empty typed
UINT lists and all-zero lists use a bit width of one. The dedicated
encode_packed_uint API retains its existing layout selection and
metadata planning. No automatic mode selection was added to repacking.

## Implementation

[src/profile_writer.cpp](../src/profile_writer.cpp) measures the largest
magnitude, checks the bit product and rounded byte extent, then fills a
zero-initialized output region. It reads the supplied views twice and
does not construct another array of native integers. Both reads charge
payload inspection work. The context also charges the bit extent.
[src/packed_bits.hpp](../src/packed_bits.hpp) emits low bits first in
chunks of at most eight, including across byte boundaries. The dedicated
writer in src/writer.cpp shares this operation. Final high padding stays
zero. The reader still checks the exact extent and padding.

## Verification

Assignment a1f4211. Linux x86-64 with GCC 14.2.

- ddm-core `91bfb1598b13ba5706126b9ca08f48aa65b070041d87dcb23c0c53006fe8d86a`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0` (FORMAT-1.1.md, PackedDDM bit-packed UINT sequence)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e` (fixtures/packed-bits.md)

The original generic writer failed the independent mode 8 target check.
In tests/document.cpp, test_sequence_bits now matches all 25 bytes for
1, 2, 7, 4 with the final payload D1 09. Both repacking APIs match this
vector from modes 0–4, 7 and 9. Tests cover high padding, truncation,
an invalid index, independent limits, cancellation, release, retry and
metadata around a required list registry. test_packed_widths compares
both writers for 1–64 bits and reads each ordinal. It covers count
255/256, three-byte metadata, padded zeros, UINT64_MAX and overflow.
tests/inspect.py converts the independent example to a StandardDDM
variable sequence and back through the CLI.

Run `ctest --test-dir build -R '^(document|inspect)$' --output-on-failure`
after building. Follow the [Release and installed consumer commands](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter procedure](CONTAINER-EXTRACTION.md#reproduction), toggling
OpenSSL, Zstd, Deflate and mapping together. For strict Make run
`make test-document CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`.

Strict Make passed. Each Release configuration passed 20 CTests, seven
installed consumers, 397 independent cases with no errors or skips,
19 lazy checks, 19 each mapped and buffered and 35 Blob checks at
both 1 and 4 workers including large cases.

For the installed probe, extract the includes, aliases, check function
and test_sequence_bits from tests/document.cpp into a disposable client.
Call the test from main. Compile with GCC C++20 against each installed
include directory and libddm-core.a with pthread, adding zstd, crypto
and z for the enabled build. Both clients passed. Changing only the
expected D1 byte from 209 to 208 made both fail at
`independent mode 8 target`.
