# DDM-24 · Separate list expansion and output budgets

## 6.2.7.3 · Choosing limits

A compact encoding can represent many in-memory values. Clearing a
list can yield fewer bytes than even one decoded item occupies.
The original repack_sequence and mutate_standard_list use their
single size argument for both operations. Their signatures and this
conservative behavior are unchanged.

Use the following entry points from [writer.hpp](../include/ddm/writer.hpp)
to set the limits independently. Here the reader and source bytes
describe standalone lists, and edits contains the requested batch.

```cpp
ddm::SequenceBudgets caps{
    .max_materialized_bytes = 4 * 1024 * 1024,
    .max_output_bytes = 64 * 1024
};
auto converted = ddm::repack_sequence_bounded(
    reader, ddm::Profile::standard, ddm::SequenceLayout::offsets, caps);
auto changed = ddm::mutate_standard_list_bounded(bytes, edits, caps);
```

Check each result for DocumentError. Both budgets default to 64 MiB.
Zero means zero. Materialization includes one FieldValue per logical
element and the capacities of decoded payload vectors. Even an unused
dictionary entry must fit the available validation budget. Output
includes the entire document. Planning, indexes, input and reader
state have additional costs. The APIs materialize the list and return
a complete vector. Use OperationContext to constrain aggregate work and
live charges as well. No new wire encoding or width policy is implied.

The collector in src/document.cpp keeps decoded storage charged via
src/list_scratch.hpp while src/profile_writer.cpp holds views into it.
If the reader and writer share a context, one lease covers the storage.
A distinct writer context tracks the same storage against its own
limits. A reader retains its existing input and validation context.
The caller keeps borrowed source data alive and unchanged. Temporary
leases release on failure or return. Cumulative charges survive a
failed attempt, so use fresh budgets for an independent retry.

## 6.2.7.4 · Compressed output

Run discovery charges one unit per candidate and, for equal lengths,
the payload length before byte comparison. Dictionary ordering charges
one plus the shorter length per comparison during construction and
index emission. These are conservative upper bounds on byte inspection.
A mismatch near the beginning costs as much as one near the end.
The tree implementation can change the number of comparisons across
platforms. Distinct entries reserve a logical node charge before
insertion. A duplicate reuses the existing index. First occurrence
still determines dictionary order. Different byte strings stay distinct.

## Verification

Assignment 68b3a6d. Linux x86-64 with GCC 14.2.

- ddm-core `36145384c14b1138544c8ed7208b186235ac8e6aefe52fb4bd2bc7f2d92b3855`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0` (BOOTSTRAP-DRAFT.md lists, FORMAT-1.1.md modes 7 and 9)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e` (fixtures/packed-dictionary.md, packed-rle.md and list-registry.md)

In [tests/document.cpp](../tests/document.cpp), test_sequence_budgets
reproduces resource_limit with single caps of 36 for dictionary to
offset conversion and 25 for clear. With expansion set separately,
both exact outputs match. It also checks independent run bytes, 4096
repetitions, a bad index, a zero run, NULL versus empty, five source
modes, stale guards, cancellation, tight limits and release.
test_ordered_list_edits exercises registered values and ordered features.

Before the comparison fix, test_compressed_work failed at
`compressed comparison charge`. For both layouts, changing a one-byte
pair to 4096-byte values with a shared prefix raises measured work by
at least 12285 units. Each test repeats at the observed work and live
peaks and one unit below each. It checks the six ordinals, four runs
and first-occurrence indices 0, 0, 1, 0, 2, 2.

Run `ctest --test-dir build -R '^document$' --output-on-failure` after
building and `make test-document CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`.
Use the [Release and install commands](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter procedure](CONTAINER-EXTRACTION.md#reproduction) with
OpenSSL, Zstd, Deflate and mapping all ON and all OFF.

Strict Make passed. Each configuration passed 20 CTests, seven installed
consumers, 397 independent cases without errors or skips, 19 lazy checks,
19 each mapped and buffered and 35 Blob checks at both 1 and 4 workers
including large cases.

For an installed probe, extract the includes, aliases, check function
and test_sequence_budgets into a disposable client and call it from
main. Use repack_sequence_bounded with budgets {1024,36} for the first
offset comparison. Compile with GCC C++20 against each installed include
directory and libddm-core.a with pthread, adding zstd, crypto and z for
the enabled build. Both passed. Changing only the final expected offset
document byte from 67 to 68 made both fail at `independent offset result`.
