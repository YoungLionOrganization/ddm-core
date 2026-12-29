# DDM-22 · Ordered metadata in StandardDDM 1.1 field trees

## Rebuild with the original feature sequence

When rebuilding a field root with the same field declarations and
metadata widths, pass the original reader's complete sequence as the
fifth member of `StreamedTree`. For example, given a live reader, field
definitions, preorder nodes, widths and a sequential output stream:

```cpp
ddm::StreamedTree tree{fields, nodes, widths, nullptr, reader.features()};
auto error = ddm::write_standard_tree(tree, output, byte_limit);
```

The reader owns the borrowed feature array and its opaque payloads.
Keep the reader, field names, nodes and input streams alive for the
entire call. The caller supplies the sequence explicitly. Omitting
it requests a new tree without that metadata. The three-member form
and [single required registry shortcut](REGISTERED-TREES.md) still
work. Recompile clients because the by-value tree layout has grown.

Use either the shortcut or the complete sequence. Combining both fails
before transfer. Optional envelopes retain their IDs, flags, order and
exact bytes, including zeros and empty payloads. A required 0x0002
may appear anywhere in the sequence. It must fit the document widths
and define the local types used by the tree. Optional 0x0002 remains
opaque. Duplicate or zero IDs, malformed registries and any other
required feature fail. The writer neither interprets unknown payloads
nor establishes their suitability for a different document.

## Limits and failure behavior

The shared planner in src/writer.cpp bounds each seven-byte frame
and payload against the header and file ceilings before building
an ID index. The complete header, including bootstrap and declarations,
must fit 65535 bytes and the caller's header budget. With an operation
context, each planning pass charges work for envelope bytes and reserves
live space for payload copies, vector growth, IDs and type definitions.
A sequential sink can contain partial output after a late failure.
Discard that output and retry with fresh inputs and context.

For independent EOF inputs use zero leaf lengths and
`write_standard_eof_tree`. The spool in src/storage.cpp carries the
same borrowed sequence through preflight and replay. For verified
create-only output use `publish_standard_tree` or
`publish_standard_eof_tree`. Leave room for the staged document plus
the captured leaves in the EOF case.

## Evidence for 6.1.8.2.12 and 6.1.8.3.12

Assignment 900ca7b. Linux x86-64 with GCC 14.2.

- ddm-core `7bc4cefd210555a018fea644acde8c7624988e30fd87ea400b11d8d11659bbc8`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0` (FORMAT-1.1.md, bootstrap and feature envelopes)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e` (fixtures/header-negotiation.md block 2 and fixtures/feature-envelopes.md block 1)

Before the change, GCC rejected the five-member initializer in
tests/nested_stream.cpp. ordered_headers compares independently
constructed trees to the complete 41- and 27-byte vectors.
feature_bounds covers twelve preflight failures and a 65535-byte
header followed by a one-byte root count. Adding one payload byte
fails without writing a prefix.

ordered_publication uses a local derivative of type-registry.md
block 1 with optional IDs 65534 and 1 around required ID 2. It checks
119 exact bytes, the padded UINT under type 300, nonseekable sinks,
unsupported required metadata, invalid UTF-8, exact and short scratch
budgets, cleanup, fresh retry and unchanged occupied destinations.

Follow the [Release and installed consumer commands](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter procedure](CONTAINER-EXTRACTION.md#reproduction) with
OpenSSL, Zstd, Deflate and mapping all ON and then all OFF. Run
`make test-nested-stream CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`.
Run each Release ddm-test-nested-stream with a fresh directory path
and 8388611 as the second argument. The ordered STRING case checks
each byte through file and forward projection under a 131072-byte
live cap with 4096-byte transfers. Peaks below are operation charges
in bytes, independent of process RSS.

| Source | Encoded | Peak live ON / OFF | Peak temporary |
| --- | ---: | ---: | ---: |
| Measured | 8388740 | 7345 / 7329 | 8388740 |
| EOF | 8388740 | 7521 / 7505 | 16777351 |

The second peak includes the entire leaf spool. Both paths released
all live and temporary charges. Strict Make passed. Each configuration
passed 20 CTests, seven installed consumers, 397 independent cases
without errors or skips, 19 lazy checks, 19 each mapped and buffered
and 35 Blob checks at both 1 and 4 workers including large cases.

For the negative control, change the first expected payload byte in
optional_document from 85 to 84 in a disposable tests/nested_stream.cpp.
Rebuild ddm-nested-stream-consumer against the enabled installation.
It exited unsuccessfully with `nested stream check failed: optional header bytes`.
