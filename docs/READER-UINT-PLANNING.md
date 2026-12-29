# DDM-28 · Planning UINT layouts from a reader

## 8.1.8.5 · Contract

Call `ddm::plan_packed_uint_list(reader)` from ddm/writer.hpp for a
feature-free Standard or Packed list. Supply a second argument for the
selected byte limit (default 64 MiB) and a third to force a layout.
Inspect DocumentError before using PackedUIntPlan. For example, to
budget a forced bit-packed destination of up to 4096 bytes

```cpp
auto result = ddm::plan_packed_uint_list(reader, 4096, ddm::PackedUIntLayout::bit_packed);
if (const auto* plan = std::get_if<ddm::PackedUIntPlan>(&result)) {
    return plan->selected_bytes();
}
// Handle std::get<ddm::DocumentError>(result).
```

The reader must support visit_list. Each visited item must narrow to a
machine UINT. Empty lists need a shared UINT type. Packed input receives
full validation before visitation, including unused dictionary entries.
A failure discards the estimate. The reader context pays one planning
work unit per logical value in addition to reader costs.

In src/writer.cpp the visitor combines equal adjacent logical values,
including separate stored runs with different physical widths. The
span and reader paths share measure_uint_runs and the
[existing cost and selection rules](PACKED-UINT-PLANNING.md). The
visitor retains the current value and count, with constant additional
planning state. Reader metadata, validation and value scratch remain.
Traversal still takes time proportional to logical length. In
tools/ddm-inspect.cpp only previews use this API. Actual publication
still collects the integers and encodes the selected output.

## Reproducing the allocation check

On Linux x86-64 with GCC 14.2 compare Release ddm-inspect at be7c621 and
f9f7d7d4aa13b2ce39fc432c8064074189095923767fab752cbd427396d04444.
Save the 34 bytes from the compact fixture in tests/inspect.py to run.ddm.
One RLE run expands to 99,999 copies of 42. Build this disposable
allocation probe as probe.cpp for the two isolated test executables.

```cpp
#include <cstdlib>
#include <new>
#include <unistd.h>
void* operator new(std::size_t size) {
    if (size == 799992) write(2, "799992\n", 7);
    if (auto p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
```

```sh
g++ -shared -fPIC probe.cpp -o probe.so
for flag in --dry-run --explain; do
  for exe in before after; do
    LD_PRELOAD="$PWD/probe.so" "./$exe" optimize run.ddm "$flag" >"$exe.out" 2>"$exe.log"
    wc -l "$exe.log"
  done
  cmp before.out after.out
done
```

For each flag the matching allocation count fell from one to zero.
Both comparisons matched. Fixed, RLE, bit-packed and variable totals
were 100026, 34, 75025 and 400020 bytes. This probe detects a specific
allocation size. It provides no process RSS or timing estimate.

## Regression evidence

At the tested f9f7d7d revision, tests/inspect.py checks previews, source
integrity, exact published bytes and refusal of a malformed dictionary.
In tests/document.cpp, test_reader_plan compares automatic and forced
plans with span estimates and encoded lengths across formats and count
widths. The 65,535-value run succeeded under a 16 KiB live allocation
limit and zero output allowance. Live charges returned to baseline.
Cancellation, insufficient work, short extents and unsupported inputs
returned errors.

The [DDM 1.1 rules](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent fixture](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-choice.md)
supply mode 8 bytes for [1, 1, 256, 7] and costs 29, 29, 31 and 26
for modes 1, 2, 7 and 8. The wire grammar is unchanged.

Use the [Release and consumer commands](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter procedure](CONTAINER-EXTRACTION.md#reproduction), toggling
OpenSSL, Zstd, Deflate and mapping together. Run focused tests with
`ctest --test-dir build -R '^(document|inspect)$' --output-on-failure`
and strict Make with
`make test-document CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`.

Strict Make passed. Each configuration passed 20 CTests, seven installed
consumers, 397 independent cases without skips or errors, 19 lazy checks,
19 each mapped and buffered and 35 Blob checks including large cases at
each of one and four workers.

For the installed control, compile the preamble through check() and
test_reader_plan from tests/document.cpp with a main calling that test.
Use GCC C++20, installed headers, libddm-core.a and pthread, adding zstd,
crypto and z in the enabled build. Both passed. Changing only the expected
bit-packed size from 26 to 25 failed both at `independent reader costs`.

The initial 6104c88 delivery failed the Clang and sanitizer jobs in
[CI](https://github.com/YoungLionOrganization/ddm-core/actions/runs/52608343574).
Clang 19.1.7 locally rejected the two captureless arithmetic lambdas in
the new function template because they referenced an automatic local
constant. Giving that sentinel static storage allowed both writer.cpp
and the document tests to compile with Clang. The results above include
the repeated Release, strict Make and allocation checks after this fix.
