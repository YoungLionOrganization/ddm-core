# DDM-23 · Ordered and bounded StandardDDM list edits

## Editing a registered list

Use `mutate_standard_list` from [writer.hpp](../include/ddm/writer.hpp)
on a standalone list in modes 0 through 4. Edits use zero-based ordinals
in the result of the preceding edit. The destination of a move is the
final ordinal. The caller retains the source and any spans in the edits
until the call returns. For example, to move the first item to the third
position in a list with at least three items, use

```cpp
std::array edits{ddm::ListMutation{ddm::ListMutationKind::move, 0, 2}};
auto result = ddm::mutate_standard_list(bytes, edits,
    ddm::WidthGrowthPolicy::reject, output_limit, limits);
```

A successful call returns a complete verified document. An error returns
no partial document. A stale canonical expectation yields a conflict.
An expectation exceeding max_value_bytes is rejected before copying
the guard. Unknown operation tags are invalid. Supply a fresh operation
context for an independent retry because cumulative charges survive
failure.

## 6.2.7.1 · Header order

The previous writer extracted required feature 0x0001 and prepended its
replacement even for an empty batch. As a result, an optional envelope
originally preceding the registry moved behind it. The regression
reported `ordered list no-op` on the assignment revision.

In [profile_writer.cpp](../src/profile_writer.cpp), unchanged widths now
use the complete original feature span. For permitted width growth the
writer emits the preceding span, the rebuilt list descriptor and the
remaining span in order. The bootstrap registry stays empty. No extra
vector of copied feature payloads is needed. Unknown optional metadata
still blocks width changes. Repacking or editing can rebuild the list
body, so envelope preservation does not promise byte identity for every
physical grouping of values. Mode 5 and mixed roots are outside this API.

## 6.2.7.2 · Batch accounting

The old erase-and-insert move touched a suffix twice and the work meter
did not distinguish a one-slot move from a 127-slot move. The regression
reported `list shift budget` before the fix. The writer now reserves the
peak simultaneous item-view count in one allocation, including capacity
reused after clear or erase. A preliminary pass costs one work unit per
requested edit. The context also accounts for declaration views and
the final item-size array. These are logical charges, not process RSS.
The existing API materializes the input list and output document.

In addition to dispatch and validation, the writer charges one unit
per existing view displaced by insert or erase and one per ordinal
crossed by a move. The latter rotates only the affected interval.
Equal positions do no shift work. With 128 equal-length strings, tests
measure deltas of 128 for front versus end insertion, 127 for first
versus last erasure, and 1 or 127 for short or full moves versus a
stationary move. They exercise exact and one-below measured work and
live limits, cancellation, output exhaustion, late invalid destinations,
both directions, source stability and release on return.

## Reproduction

Assignment 7afefc8. Linux x86-64 with GCC 14.2.

- ddm-core `67cbdb08fd1570fbfffe90339c32fcbc55c9bf5c542cf9066aaef498353a62c5`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0` (BOOTSTRAP-DRAFT.md list modes and FORMAT-1.1.md envelope and registry rules)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e` (fixtures/list-registry.md)

In [tests/document.cpp](../tests/document.cpp), test_ordered_list_edits
checks the complete independent RECORD example. Local derivatives cover
a binary optional envelope before the descriptor and an empty one after
it, all five layouts, exact edited mode 0 bytes, malformed metadata and
255 to 256 items with a required type catalog preceding the registry.
test_list_edit_budgets exercises the accounting above. Run
`ctest --test-dir build -R '^document$' --output-on-failure` after building.
Use the [Release and install commands](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter procedure](CONTAINER-EXTRACTION.md#reproduction) with
OpenSSL, Zstd, Deflate and mapping all ON and all OFF. For strict Make
run `make test-document CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`.

Strict Make passed. Each Release configuration passed 20 CTests, seven
installed consumers, 397 independent cases without errors or skips,
19 lazy checks, 19 each mapped and buffered and 35 Blob checks at both
1 and 4 workers including large cases.

In a disposable copy of tests/document.cpp, set `expected[17]=B{253}`
immediately after `auto expected=ordered;` to change the first optional
feature ID by one. Compile with GCC C++20 against the enabled installed
headers and static library, linking zstd, crypto, z and pthread. Run with
a fresh path for the document. The binary exited unsuccessfully with
`ordered list full bytes`.
