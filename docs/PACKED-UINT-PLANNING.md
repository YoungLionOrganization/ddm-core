# DDM-27 · Planning PackedDDM UINT output

## 8.1.8.4 · Library and CLI

Use the public writer header to compare complete DDM 1.1 document sizes
before allocating output. For example, with a 26-byte destination limit

```cpp
const std::array<std::uint64_t, 4> input{1, 1, 256, 7};
auto result = ddm::plan_packed_uint(input, 26);
if (const auto* plan = std::get_if<ddm::PackedUIntPlan>(&result)) {
    // plan->layout is bit_packed and plan->selected_bytes() is 26.
} else {
    // Inspect std::get<ddm::DocumentError>(result).
}
```

The cap applies to the chosen layout. Forcing fixed storage here requires
29 bytes. A forced request never falls back to another mode. Ties prefer
fixed, bit-packed, RLE and then variable. Empty input keeps the historical
fixed default even though variable framing alone is shorter.

In src/writer.cpp, both public calls measure the header and scan runs once
to accumulate the maximum, run count and payload costs. The scan retains
constant state for values. Feature validation still tracks distinct IDs.
The plan includes metadata and padding. Planning charges work per input
element and checks cancellation. It does not reserve output or charge
output bytes. Encoding recomputes the plan against the supplied input
and accounts for allocation and output as before. Budget for both calls
when using the same context. A successful estimate cannot guarantee a
later allocation or publication.

In tools/ddm-inspect.cpp, `ddm-inspect optimize source.ddm --dry-run`
and `--explain` validate and collect input, then call the planner.
Both still store one uint64_t per value. With a destination path the
command encodes and publishes the file. All three reports include the
variable candidate. For [1, 2, 3, 4, UINT64_MAX], the old preview called
a 37-byte file bit-packed. tests/inspect.py now checks the variable
label, fixed and bit-packed costs of 61, RLE cost of 43, source integrity
and exact mode 1 bytes. It also checks rejection of malformed dictionary
input. This work makes no RSS or latency claim. Workload ranking and
additional layouts remain outside this leaf.

## Evidence

Linux x86-64, GCC 14.2, ddm-core
`00d14ecc6aa2eca4fa46c7c66e2f8172c1a499a298319efb9beefff52f694b8b`.
The [1.1 rules](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent choices](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-choice.md)
give 29, 29, 31 and 26 bytes for modes 1, 2, 7 and 8 in the example.
No grammar changed.

In tests/document.cpp, test_plan_uint checks those four costs and compares
forced estimates with emission, including optional features, empty input,
padding, 255 and 256 entries, a full-width outlier and exact and short
limits. It exercises invalid features and modes, cancellation and short
work budgets. Planning 65,536 copies of 128 as fixed took 65,536 work
units and estimated 65,563 bytes with zero charged peak allocation and
output. Encoding under the same zero allowances returned resource_limit.

Run `ctest --test-dir build -R '^(document|inspect)$' --output-on-failure`
after building. Follow the [Release and installed consumer commands](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter procedure](CONTAINER-EXTRACTION.md#reproduction), toggling
OpenSSL, Zstd, Deflate and mapping together. For strict Make use
`make test-document CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`.

Strict Make passed. Each Release configuration passed 20 CTests, seven
installed consumers and 397 independent cases without skips or errors.
Each also passed 19 lazy cases, 19 each mapped and buffered and 35 Blob
checks including large cases at each of one and four workers.

For the installed probe, compile the preamble through check() and
test_plan_uint from tests/document.cpp with a main calling that test.
Use GCC C++20, installed headers, libddm-core.a and pthread, adding zstd,
crypto and z in the enabled build. Both passed. Changing the predicted
bit-packed cost from 26 to 25 failed both at `independent packed-choice costs`.

For a separate byte comparison, decode each hexadecimal block from
packed-choice.md, use byte 17 as the forced mode and pass the example
values to plan_packed_uint with a 32-byte cap. Encode with the selected
length as the limit. Both installed builds matched every byte through EOF
for all four modes, including the four high padding bits of mode 8.
