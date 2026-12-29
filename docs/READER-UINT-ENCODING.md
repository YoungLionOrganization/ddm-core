# DDM-29 · Encode UINT lists from a stable reader

## 8.1.8.6 · Using the encoder

Include ddm/writer.hpp. For a feature-free Standard or Packed list
accepted by [reader planning](READER-UINT-PLANNING.md), call
`ddm::encode_packed_uint_list(reader)`. Supply a second argument for
the maximum document length (default 64 MiB) and an optional third
argument to force a layout. For example

```cpp
auto result = ddm::encode_packed_uint_list(reader, 4096, ddm::PackedUIntLayout::run_length);
if (const auto* encoded = std::get_if<ddm::EncodedPackedUInt>(&result)) {
    // Use encoded->plan and encoded->bytes while result remains alive.
} else {
    // Inspect std::get<ddm::DocumentError>(result).
}
```

Keep the input alive and unchanged through both traversals. The encoder
does not snapshot the source. The first visit measures runs and selects
the output size. Packed validation also checks unused dictionary values.
The second visit groups adjacent equal UINTs, even when their physical
widths differ. The span and reader paths share the output writer in
src/writer.cpp. It checks run and logical counts, width fit and final
extent. The bit writer preflights the total bit count and bounds each
run by the remaining entries. Padding begins zeroed.

Budget for validation, reader metadata and scratch, two logical scans
and the full selected output. Planning and emission each charge work
per logical item in addition to reader costs. The output lease ends
when the function returns. A successful caller owns the returned bytes.
An error returns no partial document. Repeated reads can increase I/O.

The CLI in tools/ddm-inspect.cpp still plans previews alone. A destination
now uses the reader encoder followed by atomic create-only publication.
An occupied destination, including the source path, returns
`destination_exists`. Older optimizer versions could replace an existing
file. The storage library's replacement API remains available separately.

## Evidence

Linux x86-64, GCC 14.2, ddm-core
`cecb4f7394fc846e56a6f1bad8a8904223f916acc2cf012edd623d1b48dae945`.
The [1.1 rules](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [packed-choice controls](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-choice.md)
govern these existing formats. No wire change.

In tests/document.cpp, test_reader_plan compares output bytes with span
encoding in automatic and all four forced modes. Cases include typed
empty, 255 and 256 entries, UINT64_MAX, a split run, dictionary input,
padding, invalid values, unused dictionary damage and exact and short
caps. A 65,535-item run encoded under a 16 KiB live limit with exactly
the selected output allowance. Live charges returned to baseline.
Zero output allowance, cancellation and a work limit covering only
planning all failed as expected. tests/inspect.py checks reports,
compressed source conversion, exact files and preservation on failure.

Repeat the [allocation probe](READER-UINT-PLANNING.md#reproducing-the-allocation-check)
with optimized Release executables at 462fd31 and the tested revision.
Use distinct fresh output paths instead of preview flags.

```sh
for exe in before after; do
  LD_PRELOAD="$PWD/probe.so" "./$exe" optimize run.ddm "$exe.ddm" >"$exe.out" 2>"$exe.log"
  wc -l "$exe.log"
done
cmp before.out after.out
cmp before.ddm after.ddm
cmp run.ddm after.ddm
```

For 99,999 copies of 42 the 799,992-byte allocation count dropped from
one to zero. All three comparisons matched, including the 34-byte RLE
file. This isolates the former value array. It measures neither total
process memory nor execution time.

Follow the [Release and installed consumer commands](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter procedure](CONTAINER-EXTRACTION.md#reproduction), toggling
OpenSSL, Zstd, Deflate and mapping together. Run
`ctest --test-dir build -R '^(document|inspect)$' --output-on-failure`
and `make test-document CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`.

Strict Make passed. Each configuration passed 20 CTests, seven installed
consumers, 397 independent cases without errors or skips, 19 lazy checks,
19 each mapped and buffered and 35 Blob checks at each of one and four
workers including large cases.

Compile the preamble through check() and test_reader_plan from
tests/document.cpp with a main calling that test. Use GCC C++20,
installed headers, libddm-core.a and pthread, adding zstd, crypto and z
in the enabled build. Both passed. Inverting the direct versus span
byte equality failed both at `reader emission parity`.

For a separate independent test, decode each packed-choice hexadecimal
block to a file named by byte 17. Open file 8 through DocumentReader.
For each of modes 1, 2, 7 and 8, force that mode in plan_packed_uint_list
with a 32-byte limit, then force it in encode_packed_uint_list using
the planned length as the cap. Compare through EOF with the corresponding
file. Both installed builds matched all four controls (29, 29, 31 and
26 bytes respectively).
