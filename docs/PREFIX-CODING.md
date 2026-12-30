# DDM-36 · Prefix and front coding (5.1.7.3)

## Choosing the context

Use the revision 1 helpers in ddm/binary.hpp for ordered byte strings
held in memory. PrefixMode::anchor compares each entry to the first
entry of its block. PrefixMode::previous implements front coding by
comparing to the immediate predecessor. A positive interval k starts
a new block at each multiple of k. A restart stores its entire value.
Every other entry stores the longest common byte prefix length and
only the remaining bytes. No sorting or Unicode processing occurs.

For k = 3, the entries cat, car and cart produce these records.
Offsets count bytes from the start of the concatenated suffixes.
The two lengths count shared bytes and stored bytes respectively.

| Mode | cat | car | cart | Suffix bytes as ASCII |
| --- | --- | --- | --- | --- |
| anchor | (0,0,3) | (3,2,1) | (4,2,2) | catrrt |
| previous | (0,0,3) | (3,2,1) | (4,3,1) | catrt |

Duplicates can have empty suffixes. Empty values have both lengths
zero. Repeated offsets are valid when the preceding suffix is empty.
An interval of one stores every value in full. An interval larger
than a nonempty table puts all entries in one block.

## Memory and validation

1. Pass a span of read-only byte spans to plan_prefixes with mode and
   interval. PrefixPlan exposes count, max_length, logical_bytes before
   coding and suffix_bytes after sharing. The latter excludes the
   separate array of count PrefixRecord objects.
2. Call pack_prefixes with those inputs and both writable spans. It
   repeats planning and checks capacity and aliasing before writing.
   Keep the returned plan, exact record span and suffix span together
   as a PrefixTable. All views borrow caller storage. Keep the input
   span array and its values stable during packing. The two written
   prefixes must be disjoint from each other and all inputs.
3. Give validate_prefixes an entry limit, a suffix byte limit and
   max_length bytes of scratch. It checks the plan and exact spans
   before enforcing both limits. It checks offsets from zero through
   the end, block resets, prefix bounds, maximality, decoded lengths,
   total and maximum. A nonempty suffix starting with the next available
   context byte would leave a longer prefix unused and is rejected.
4. Give read_prefix_at the ordinal, a replay limit, scratch and a
   destination. The result is either BinaryError or the exact size
   written. The limit must cover ordinal % k steps after the restart.
   Lookup checks global shape and the path from the selected restart
   through the requested value. It trusts the starting offset of a
   later block after checking its bounds and verifies continuity
   within the path. A path reaching the end must exhaust the suffix
   bytes. Only a scan covering the whole table verifies both totals.

Keep the used scratch region separate from the table and the entire
output span. Scratch can change on errors. The written output prefix
must be disjoint from the table. Failure preserves the destination.
Successful writes leave spare capacity untouched. These checks cannot
detect a structurally valid substitution of context or contents.
Callers must supply the intended plan and ensure integrity separately.

| BinaryError | Examples |
| --- | --- |
| invalid_width | Invalid mode, revision, interval, prefix, extra bytes, discontinuity, overlap or inconsistent totals |
| truncated_input | Missing records, incomplete suffix, absent ordinal |
| integer_overflow | Unrepresentable record extent, suffix end or reconstructed total |
| work_limit | Full scan or lookup exceeds its budget |
| insufficient_output | Scratch, records or destination too small |

The helpers are noexcept and allocate no memory. Planning and packing
take linear work in count plus source bytes. The scanner keeps one
scratch entry. Previous mode updates only the suffix in place. Anchor
mode borrows the restart bytes and copies the shared prefix only for
the final entry. Full validation costs O(count + suffix_bytes).
Lookup costs O(1 + steps + visited suffix bytes + result length).
The scan checks extents before taking subspans or updating scratch.

## Evidence and reproduction

Linux x86-64, GCC 14.2, ddm-core
`66a4bc2a7f02239a53781d3c793986dda083634a2b9c9b2138331d51bd571588`.
The [1.1 specification](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent dictionary vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-dictionary.md)
cover existing mode 9. This transform has no persisted representation.
[WD-013](WIRE-DECISIONS-OPEN.md) remains open. File conformance checks
compatibility separately from the local transform tests.

In tests/binary.cpp, test_prefix_tables checks explicit bytes and
records, replay limits and every ordinal against src/binary.cpp.
test_prefix_limits covers forged plans, malformed contexts, extent
arithmetic, independent blocks, overlap and failure atomicity.

Use the [strict Make and binary sanitizer checks](UINT-BIT-PACKING.md#51513-and-5154--evidence),
[Release and installed consumer procedure](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter checks](CONTAINER-EXTRACTION.md#reproduction) with OpenSSL,
Zstd, Deflate and mapping toggled together.

For independent installed C++20 controls use Python random.Random(36)
once as r. In nested order select anchor then previous, intervals k of
1, 2, 3, 7, 16 and 31 and counts n of 0, 1, 2, 3, 4, 8, 15, 19, 32 and 65.

```python
from os.path import commonprefix

values = []
for i in range(n):
    last = values[-1] if values else b''
    x = last[:r.randrange(len(last)+1)] + r.randbytes(r.randrange(70))
    values.append(b'' if i % 11 == 0 else last if i % 7 == 0 else x)
payload = bytearray()
records = []
for i, v in enumerate(values):
    base = values[i-1 if previous else i-i%k] if i % k else b''
    p = len(commonprefix([base, v]))
    records.append((len(payload), p, len(v)-p))
    payload.extend(v[p:])
```

Compare plans against the source dimensions and payload length, then
compare every record and suffix byte. Validate the independent table
with exact budgets and read in reverse ordinal order with i % k steps.
Repeat with bit zero of the last expected payload byte flipped and
require a comparison failure.

Strict GCC Make binary and document tests passed. The binary suite
passed under ASan and UBSan. Both binary translation units compiled
with Clang and -Wall -Wextra -Wconversion -Werror. Each installed
client matched 120 tables and 1,788 entries and detected the altered
control. Each Release configuration passed 20 CTests, seven installed
consumers, 397 independent file cases without skips or errors, 19 lazy
checks, 19 each mapped and buffered, and 35 Blob checks including large
cases at each of one and four workers. With mapping disabled the mapped
request used the buffered fallback.
