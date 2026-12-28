# DDM-08 · Authenticated section relocation

## 4.3.6.4.1 · Contract

A ContainerDDM 1.1 section can move to a different byte offset while
retaining its original authenticated identity. The versioned rule in
ddm-spec FORMAT-1.1.md binds the domain marker DDM1SECT, section ID,
child profile, complete flags byte and key ID. Directory positions and
parent width slots are outside those 26 bytes. This operation copies the
entire stored extent, including key ID, nonce, tag and ciphertext. It
does not create a second encryption or authorize any change of identity.

Default [extraction](CONTAINER-EXTRACTION.md) and [merge](CONTAINER-MERGE.md)
reject encrypted direct sections before looking up keys. Set relocation
to preserve_authenticated and supply a trusted section_key resolver
through ReadLimits for scoped access. The same option covers planning,
memory output and create-only publication.

```cpp
#include <ddm/extraction.hpp>
#include <ddm/merge.hpp>

ddm::DocumentResult<ddm::ExtractionPlan> export_section(
    std::span<const std::byte> source, const std::filesystem::path& destination,
    const ddm::ReadLimits& limits) {
    const std::uint64_t ids[] = {7};
    ddm::ExtractionOptions options;
    options.limits = limits;
    options.relocation = ddm::SectionRelocationPolicy::preserve_authenticated;
    return ddm::publish_container_extraction(destination, source, ids, options);
}

ddm::DocumentResult<ddm::ContainerMerge> combine(
    std::span<const std::byte> base, std::span<const std::byte> incoming,
    const ddm::ReadLimits& limits) {
    ddm::MergeOptions options;
    options.limits = limits;
    options.relocation = ddm::SectionRelocationPolicy::preserve_authenticated;
    return ddm::merge_containers(base, incoming, options);
}
```

Keep input buffers immutable throughout a call. The resolver receives
a key ID from untrusted input. Return a key only for authorized IDs,
return an empty optional for denial and keep the callback nonthrowing.
Use a stable resolver for the entire call. It may run repeatedly for
input discovery, validation, output checking and staged reopening.
The same resolver covers nested section reads within its scope. Only
supply it for inputs allowed to share that key namespace. Blob key
handling remains separate.

### Bounds and refusal behavior

- The reader authenticates known encrypted children before decoding their
  values. Discovery includes sections omitted by the extraction request.
  Unknown encrypted direct profiles fail even when optional. Inner
  directories retain their existing reader and validation rules.
- In merge either directory containing an encrypted direct entry requires
  disjoint section ID sets. A collision causes conflict before key lookup,
  even for a pair of plaintext entries in those directories. There is no
  implicit key rotation, tag replacement or encrypted ID remapping.
- Provider absence gives provider_unavailable. An absent or declining
  resolver gives key_unavailable when the provider is present. Failed
  authentication gives integrity_failure at the stored envelope offset.
  Structural errors, policy checks and resource limits can reject earlier.
- The old and new stored offsets are available in the existing plans.
  Extraction checks the contracted directory and merge verifies the
  output entries against staged sections, including the encrypted flag.
  Both reopen the output, check the complete graph and compare payloads.
  Plans expose directory and dependency metadata. Treat this metadata as
  potentially sensitive even though it contains no keys or plaintext values.
- Preview builds the full candidate. Every execution reads current inputs.
  Bound plaintext size with max_value_bytes and limit graph and output
  growth through the options. Pass one OperationContext to track cumulative
  work and live allocations. Include space for staging in publication.
  Library counters exclude provider internals, OS caches and caller storage.
  [DDM-04](PUBLICATION.md) documents fresh-path visibility and durability.
  Failed staged verification cannot replace a destination.

WD-007, WD-008 and WD-029 remain open. This contract does not define
authenticated object rewrites, key rotation or Blob chunk reuse.

## Reproduction

Assignment c913f70, tested core
`550646882409dda21d472180d08a2db0286fbe2af63a66a575a199f0ad5339d0`.
The governing rule is ddm-spec
`104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`.
Independent files container-encrypted.md and standard-field.md come from
ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`.

[tests/relocation.cpp](../tests/relocation.cpp) pins the 77-byte input,
a 54-byte envelope at offset 23 and the extra 61-byte plaintext child.
A hand-built 143-byte directory moves the envelope to offset 89. The
reverse order places the encrypted child at 28 and plaintext at 82.
The fixed known-answer key and nonce are fixture data only. Generated
cases use the existing encryption provider with fresh nonces.

Run on Linux x86-64 GCC 14.2 in separate directories for ON and OFF.
Run the large case with ON.

```sh
flag=ON
d=$(mktemp -d)
cmake -S . -B "$d/core" -DCMAKE_BUILD_TYPE=Release \
  -DDDM_WITH_OPENSSL=$flag -DDDM_WITH_ZSTD=$flag -DDDM_WITH_DEFLATE=$flag -DDDM_ENABLE_MMAP=$flag
cmake --build "$d/core" -j4
ctest --test-dir "$d/core" --output-on-failure
cmake --install "$d/core" --prefix "$d/pkg"
cmake -S tests/consumer -B "$d/client" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$d/pkg"
cmake --build "$d/client" -j3
ctest --test-dir "$d/client" --output-on-failure
"$d/core/ddm-test-relocation" "$d/scale" 4096
make test-relocation DDM_WITH_OPENSSL=1 CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
```

Both configurations passed 18/18 CTests and 5/5 installed consumers.
The OFF build checked provider absence and refusal to publish. The strict
Make run with OpenSSL enabled exercised 32 encrypted sections. In a
disposable installed test copy changing the reverse directory expectation
from `9,1,1,82,61` to `9,1,0,82,61` modified only one flag. The consumer
failed at `encrypted base preserved` before creating the scratch directory.

The two-key chain 7 → 9 → 10 survived extraction and a disjoint merge
with two larger IDs. The last offset became 297 and the resolved UINT
remained 20. The independent negatives covered omitted damaged children,
unavailable keys, changed flags, ID and profile, and corrupted envelopes.
A staged key denial and cancellation left no output. Retrying with the
resolver restored produced the exact independent files. Duplicate writes
preserved both destinations.

In the larger enabled run 4,096 encrypted children were retained, moving
from a 434,266-byte input to a 434,196-byte result. The shared context
charged 238,673 work units and 4,618,119 peak live bytes under a 16 MiB
cap. Live charges returned to zero.

For each install use the adapter procedure and commands in
[DDM-06 reproduction](CONTAINER-EXTRACTION.md#reproduction) with the
DDM-08 core and corpus revisions above. Each passed 397 scenarios with
no skips, 19 lazy checks, 19 observations per mapped and buffered mode
and 35 large Blob checks at each of one and four workers. OFF exercises
buffered fallback. The relocation checks are local additions. No corpus
or independent profile approval changed.
