# DDM-39 · Ordered transform execution (5.1.7.5)

## In-memory contract

Include ddm/pipeline.hpp. PipelineSpec borrows an ordered stage span.
Revision 1 accepts exactly one of the following starts. Each can be
followed by optional zstd then optional aes_gcm. Unknown stages,
repetition, reordered wrappers and unused parameters fail closed.

| Start | Width | Interval | Inner buffer, in order |
| --- | --- | --- | --- |
| opaque | 0 | 0 | Original bytes, possibly empty |
| frame, bitpack | positive | 0 | Minimum slot, packed unsigned residuals |
| delta, bitpack | positive | positive | Checkpoint slots, sign bits, packed magnitudes |
| dictionary | positive | 0 | Distinct slots, then zero-based references |
| rle | positive | 0 | Maximal run slots, then repeat counts |

Numeric input consists of nonempty fixed-width little-endian UINT
slots. The binary packers fuse prediction and bit packing. Their
[frame](INTEGER-FRAMES.md) and [delta](INTEGER-DELTAS.md) contracts
define ordering and padding. For [1,2,7,4] in one-byte slots, the
frame buffer is 01 88 07 in hex. With interval three the delta buffer
is 01 04 00 29. The wrappers cover every byte, including the base or
checkpoints. Decoding restores the original slot widths.

Call encode_pipeline with input, spec, limits and optional protection.
Retain the resulting PipelineBlock and the trusted spec. Pass both
to decode_pipeline with limits and the same protection context.
The block owns its bytes. Neither call retains a key or borrowed span.
Errors return TransformError without a partial output.

## Trust and ordering

The caller must keep the spec, expected protection policy, shape and
stored length trusted. No plan is serialized. Metadata outside the
protected bytes is not automatically authenticated. When exchanging
data, callers must bind the intended context through trusted external
metadata or agreed associated data. Never select a weaker spec based
on untrusted input. Unprotected transforms provide no authenticity.

Supply a key exactly when aes_gcm is present. Associated data is
allowed only with that stage. Follow the existing AES-256-GCM
provider's key management and usage limits. The provider generates
a new random nonce. Equal inputs need not yield equal ciphertext.
The reader checks the trusted dimensions and wrapper variant, then
authenticates the whole ciphertext before Zstd or numeric decoding.
Zstd must consume one complete frame and restore the exact inner
extent. Missing providers return provider_unavailable. A bad tag or
wrong associated data returns authentication_failed. Malformed stages,
inconsistent shapes and invalid packed data return invalid_input.
Other provider failures propagate.

## Limits

- elements counts fixed-width slots or opaque bytes. logical_bytes bounds
  input and reconstructed output. Both are checked before planning.
- intermediate_bytes bounds each inner or compressed buffer.
  stored_bytes bounds the final byte vector or ciphertext. The fixed
  nonce and tag, object metadata and provider workspace are separate.
  The compressed output is bounded by the smaller byte limit.
- replay_steps bounds total delta steps across all indexed reads.
  A block of m slots costs m(m−1)/2 steps. The implementation divides
  an even factor first and checks products against remaining budget.
  Planning checks the same budget to prevent creating a block that
  cannot be replayed under those limits.
- These are per-buffer limits. At a wrapper transition the old and
  new buffers can coexist. Reconstruction can retain an inner buffer,
  the logical result and one width-sized delta scratch slot. Caller
  input and provider internals remain outside these limits. Exceeded
  budgets and allocation failures return resource_limit.

The implementation in src/pipeline.cpp validates numeric shapes via
[encoding descriptors](ENCODING-DESCRIPTORS.md). Indexed reads
check every reconstructed ordinal before releasing the output.
Numeric work scales with logical bytes plus width times replay steps.
Opaque wrapping preserves existing dictionary and RLE documents
byte-for-byte. See [native dictionary and RLE](REPETITION-STAGES.md) for
5.1.7.6. [WD-013](WIRE-DECISIONS-OPEN.md) remains open for wire rules.

## Evidence and reproduction

Linux x86-64, GCC 14.2, ddm-core
`6c9eeff6409ff2411c67129095cf51a8320dee2fb21e974e2c24157e4b601428`.
The [1.1 specification](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
and [independent dictionary vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-dictionary.md)
and [independent RLE vector](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/packed-rle.md)
provide the existing file context. The independent corpus checks
file compatibility separately from these in-memory tests.

Run make test-pipeline with CXXFLAGS="-O2 -Wall -Wextra -Wconversion
-Werror" and repeat with DDM_WITH_OPENSSL=1 DDM_WITH_ZSTD=1. For the
enabled sanitizer run replace flags with -O1 -g -fsanitize=address,undefined
-fno-omit-frame-pointer. tests/pipeline.cpp also runs through make test
and CTest. It checks exact bytes, limits, invalid stages, provider
absence, wide slots, opaque fixtures and protected numeric pipelines.
The same malformed compressed plaintext yields invalid_input after
successful authentication and authentication_failed with a damaged tag.

Use the [Release and installed consumer procedure](NESTED-SCALAR-STREAMS.md#evidence)
and [adapter checks](CONTAINER-EXTRACTION.md#reproduction) with OpenSSL,
Zstd, Deflate and mapping toggled together.

For the installed C++20 client, initialize Python random.Random(39)
once as r. Iterate widths w of 1, 2, 3, 5, 8, 9, 17, 33 and 65 bytes.
For each use k in [0,1,2,3,7,16,19,31,0,0,0,0], with zero selecting
frames. Compare the unwrapped bytes against expected, then substitute
expected into the block and compare every restored byte to raw(xs).
Repeat with the low bit of the final expected byte flipped and require
a failed comparison.

```python
def pack(xs, bits):
    value = sum(x << (i*bits) for i, x in enumerate(xs))
    return value.to_bytes((len(xs)*bits+7)//8, 'little')

def raw(ns):
    return b''.join(x.to_bytes(w, 'little') for x in ns)

xs = [r.getrandbits(8*w) for _ in range(19)]
xs[4] = xs[3]
if k:
    ds = [x-xs[i-1] for i, x in enumerate(xs) if i % k]
    side = raw(xs[::k]) + pack([x < 0 for x in ds], 1)
else:
    ds = [x-min(xs) for x in xs]
    side = raw([min(xs)])
mags = list(map(abs, ds))
expected = side + pack(mags, max(1, max(mags, default=0).bit_length()))
```

Strict GCC Make pipeline tests passed with providers enabled and
disabled. Both pipeline translation units compiled with strict Clang
warnings and the enabled suite passed ASan and UBSan. Each installed
client matched 108 sequences through 65-byte slots and detected the
altered control. Each Release build passed 21 CTests, seven installed
consumers, 397 independent file cases without skips or errors, 19 lazy
checks, 19 each mapped and buffered and 35 Blob checks including large
cases at each of one and four workers. The disabled build used buffered
fallback for mapped requests.
