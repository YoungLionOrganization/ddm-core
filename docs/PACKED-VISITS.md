# DDM-26 · Logical traversal of compressed PackedDDM lists

## 8.1.4.1 · Using the list visitor

For a standalone PackedDDM 1.1 list in mode 7, 8 or 9, process
values in ordinal order through the existing reader. For example,
to inspect a prefix with a caller-provided consume function:

```cpp
auto error = reader.visit_list([&](std::uint64_t ordinal,
                                  const ddm::FieldValue& value) {
    consume(ordinal, value);
    return ordinal < 99;
});
```

Inspect the returned error even after successful callbacks. A false
return ends traversal successfully. Only use the reference during
the call. Copy the value if it must survive the callback. Keep the
underlying file or memory stable. Structural checks on opening still
apply, including run totals and final bit padding.

- Mode 7 reads and validates one payload per visited run. Each repeated
  ordinal shares the same temporary value, including stored padding.
  The first delivery pays for the value and any nested validation.
  Each additional delivery costs one node and one unit of work.
- Mode 8 decodes each selected bit range as a minimal nonempty UINT.
  Adjacent ranges can share a byte. Each ordinal consumes a node
  and the decoded byte count.
- Mode 9 follows each index and reads its referenced payload, including
  repeat references. No expanded value cache is retained. The visitor
  can finish without reading an unused entry. Use validate_all to check
  the entire dictionary, including unreferenced values.

In src/document.cpp, validation bytes, nodes and cumulative allocations
remain bounded across the traversal. Temporary live storage releases
after each item or run and on failure. The reader still retains its
descriptor indexes. Errors identify the failing logical ordinal.
A later failure does not reverse work already done by the caller.

## Optimizer integration

The ddm-inspect optimize command collects checked machine-width UINTs
directly into the native array consumed by encode_packed_uint. Packed
inputs undergo full validation before traversal, so malformed unused
entries cannot pass silently. This separate validation can read data
again. The CLI still stores the native integers and builds the candidate
output, including for --dry-run and --explain. It rejects features,
non-UINT values and significant bits above 64. Existing create-only
publication and layout selection remain in effect.

## Verification

Assignment 6c62115. Linux x86-64 with GCC 14.2.

- ddm-core `88bf644c9d256761a266558f2495b107af06db50e946f360596a915330c48d03`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0` (FORMAT-1.1.md, modes 7–9)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e` (fixtures/packed-rle.md, packed-bits.md and packed-dictionary.md)

Before implementation, test_packed_visits in tests/document.cpp failed
at `packed visit count` on the first RLE example. The test now checks
the independent examples in memory and on disk. Local derivatives
exercise empty lists, 64-bit values, invalid UTF-8, unused entries,
bad indices, early stop, cumulative caps and cancellation. A local
30-byte run with 65535 padded UINTs produced 65535 callbacks under a
16384-byte live operation cap. trace_read recorded one two-byte read
at offset 28 during traversal. Live charges returned to the reader
baseline. These charges do not measure process RSS.

tests/inspect.py compares optimization reports across all three
compressed layouts and checks refusal of an unused empty UINT.
Run `ctest --test-dir build -R '^(document|inspect)$' --output-on-failure`
after building. Follow the [Release and installed consumer commands](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter procedure](CONTAINER-EXTRACTION.md#reproduction), toggling
OpenSSL, Zstd, Deflate and mapping together. For strict Make use
`make test-document CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`.

Strict Make passed. Each configuration passed 20 CTests, seven installed
consumers, 397 independent cases without errors or skips, 19 lazy checks,
19 each mapped and buffered and 35 Blob checks at both 1 and 4 workers
including large cases.

For the installed probe, extract the includes, aliases, check function
and test_packed_visits from tests/document.cpp into a disposable client.
Call the test with a fresh path. Compile with GCC C++20 against each
installed include directory and libddm-core.a with pthread, adding zstd,
crypto and z for the enabled build. Both passed. Changing only the
expected RLE byte from 42 to 43 made both fail at `packed visit ordinal`.
