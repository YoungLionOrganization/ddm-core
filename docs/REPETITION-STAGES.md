# DDM-40 · Dictionary and run-length composition (5.1.7.6)

## Fixed-width slots

Use ddm/pipeline.hpp and the [ordered pipeline matrix](ORDERED-PIPELINE.md).
Start with PipelineStage::dictionary or PipelineStage::rle, give the
positive width in bytes and leave interval zero. Optional zstd then
optional aes_gcm can follow either start. A second inner stage, bitpack
after either start, reversed wrappers and duplicate stages are rejected.
The input must contain at least one complete slot and no partial tail.
Equality compares every byte. There is no numeric conversion.

Keep the stage, width, count, number of entries and stored length
trusted as described in the pipeline contract. RepetitionShape holds
the first four fields. The PipelineShape variant has an additional
alternative. Rebuild clients that exchange these C++ objects and
update exhaustive visitors. [WD-013](WIRE-DECISIONS-OPEN.md) stays
open. These native buffers have no DDM file identifier.

## Inner bytes

For n slots of width w and m entries, the first m × w bytes contain
one slot per entry. Codes follow contiguously in little-endian order.
All codes use a common positive byte width.

| Start | Entries | Codes | Width sufficient for |
| --- | --- | --- | --- |
| dictionary | Unique values in first-use order | n references | m − 1 |
| rle | One value per maximal run | m counts | n |

Use the minimum byte width for the indicated bound. A dictionary
with 256 entries still uses one byte per index. A sequence of 256
slots uses two bytes per run count even for short runs.

For input 07 07 00 07 07 at width one, dictionary produces
07 00 followed by 00 00 01 00 00. RLE produces 07 00 07 followed
by 02 01 02. Decoding checks every reference, permits a new entry
only at the next unused index and requires every entry to be used.
Distinct indices cannot introduce the same value. Each run count
must fit the remaining slots and be positive. Adjacent runs must
differ. The final count must exhaust the output exactly.

## Bounds and ownership

src/pipeline.cpp checks the element and logical limits before
enumeration. The planning pass counts entries. Checked products and
addition determine the full inner extent before buffer allocation.
Both value and code regions go through the same wrappers, including
authentication before any decompression or expansion. Decoding checks
the supplied shape against the selected start and width. A late error
discards the private result. The existing TransformError contract applies.

The dictionary index is an ordered map borrowing slots during each
pass. At most m nodes are live, bounded by the element limit. Map
overhead is implementation-dependent and separate from per-buffer
byte limits. Allow O(n × w × log(m+1)) comparison work. RLE needs
constant auxiliary space and O(n × w) work. Neither uses delta replay.

## Evidence and reproduction

Linux x86-64, GCC 14.2, ddm-core
`df1d4aadd7d5aa433658568862183a8f70d5360fcfc5af290746a143356b6c00`.
The [1.1 specification](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent dictionary vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-dictionary.md)
and [independent RLE vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-rle.md)
supply file-level regression controls. The native buffers are checked
separately. Run the [pipeline test procedure](ORDERED-PIPELINE.md#evidence-and-reproduction).
In tests/pipeline.cpp, test_repetition and test_repetition_limits cover
exact bytes, transitions, bad references and counts, shapes and budgets.
test_providers checks protected reconstruction, unavailable providers,
modified ciphertext, wrong AAD and malformed compressed bytes.

For installed C++20 clients initialize Python random.Random(40) once
as r. In order use widths w of 1, 2, 3, 8, 9, 17, 33 and 65 and counts
n of 1, 2, 3, 7, 16, 31, 255, 256 and 257. Generate one sequence per
pair and use it for both starts.

```python
from itertools import groupby
xs = [r.randbytes(w) for _ in range(n)]
for i in range(1, n):
    if i % 5 == 0:
        xs[i] = xs[0]
    elif i % 3 == 0:
        xs[i] = xs[i-1]
for runs in (False, True):
    if runs:
        vs, codes = zip(*[(v, len(list(g))) for v, g in groupby(xs)])
        bound = n
    else:
        vs = list(dict.fromkeys(xs))
        codes = [vs.index(x) for x in xs]
        bound = len(vs)-1
    b = max(1, (bound.bit_length()+7)//8)
    expected = b''.join(vs) + b''.join(x.to_bytes(b, 'little') for x in codes)
```

Compare entry count and exact bytes with wrappers off. Decode expected
with exact limits, compare every slot, then set the last byte to ff
and require invalid_input for these controls. Separately flip bit zero
of the final expected byte and require a failed comparison.

Strict GCC Make tests passed with providers on and off. Both pipeline
translation units compiled with strict Clang warnings. The enabled
ASan and UBSan suite passed. Each installed client matched 144 sequences,
rejected 144 malformed buffers and detected the altered comparison.
Each Release build passed 21 CTests, seven installed consumers, 397
independent file cases with no skips or errors, 19 lazy checks, 19
each mapped and buffered and 35 Blob checks at both one and four workers
including large cases. Disabled mapping used buffered fallback.

For 5.1.7, both builds reran tests/binary.cpp for the operation matrix,
VARINT and ZigZag, prefix and front coding and physical layouts.
tests/pipeline.cpp exercised the stage matrix, exact reconstruction,
intermediate limits and rejection of unsupported orders across the
existing and new starts.
