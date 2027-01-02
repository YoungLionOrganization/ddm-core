# DDM-92 · Publish ordered field transactions (10.2.8.3)

Use `publish_field_transaction` for a new local StandardDDM snapshot.
For example, in the [RECORD and UNION fixture](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/nested-values.md#nested-record-and-union-vector)
the following call sets the active BOOL to false and changes UINT 9
to 256 inside RECORD 1.

```cpp
#include <ddm/semantic_delta.hpp>
#include <array>

std::optional<ddm::DocumentError> update(std::span<const std::byte> source,
                                         const std::filesystem::path& target) {
    using B = std::byte;
    constexpr std::array off{B{1}, B{1}, B{0}};
    constexpr std::array<std::uint64_t, 2> path{1, 2};
    constexpr std::array value{B{0}, B{1}};
    const std::array<ddm::FieldTransactionStep, 2> steps{
        ddm::FieldDelta{3, ddm::FieldDeltaKind::set, off},
        ddm::RecordFieldReplacement{path, value}};
    return ddm::publish_field_transaction(source, steps, target);
}
```

Keep the source, steps, paths and payloads stable until return. Supply a
fresh name in a trusted directory on a filesystem supporting create-only
publication. Success returns an empty optional. An existing destination
returns `destination_exists` at publication. The caller owns the input.
An empty sequence publishes a validated copy.

## Conflict checks and visibility

- `src/semantic_delta.cpp` shares the [ordered engine](ORDERED-FIELD-DELTA.md)
  with the memory API. Root guards observe earlier steps. For a RECORD
  replacement, supply registered IDs from root to existing leaf and the
  leaf payload in its original context. `replace_standard_record_field`
  in `src/writer.cpp` checks the path and recomputes enclosing lengths.
  It rejects missing members, non-RECORD parents and width overflow.
  Step errors carry a zero-based `path.logical_index`.
- Optional `expected_base` and `expected_target` compare SHA-256 over the
  complete stored bytes before processing and before file staging,
  respectively. A mismatch returns `integrity_failure`. A requested
  digest without OpenSSL returns `provider_unavailable` when reached.
- After validation, `publish_snapshot` in `src/storage.cpp` writes a
  temporary file in the destination directory, closes and validates it,
  then creates the final name once. Earlier states stay in memory.
  Publication errors have no step index. This API makes no power-loss
  durability guarantee. Cleanup after visibility cannot undo a commit.

Each step rewrites and validates the document. Time scales with the
sum of the document sizes plus guard and path work. Budget for the
previous and next buffers, validation and writer scratch. The default
caps are 1024 operations and 64 MiB of cumulative encoded results.
ReadLimits also bounds file and value sizes and nesting. RECORD paths
allow at most 256 edges and respect tighter caller limits. The shared
context charges output for each result and again for file publication.
It accounts for retained capacity between steps and through publication,
and temporary storage for the staged file. Failed calls release leases
but do not refund cumulative work or output.

This leaves the [1.1 value grammar](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
unchanged. General collection paths (10.2.6) and persisted semantic
patches ([WD-012](WIRE-DECISIONS-OPEN.md)) remain open.

## Evidence

Core `abd430c73e4c9fd540ffd3934a6725995f0b75c8a6f2a7dfeca0e58c8e4aa044`
includes the implementation in `12e9757`. The new public consumer failed
to compile with the preceding installation because FieldTransactionStep
and RecordFieldReplacement were absent. The transaction assertions are
local tests using independent fixture bytes.

- `tests/ordered_delta.cpp` checks the example above byte for byte.
  Keep bytes 0 through 30 of the 41-byte fixture and append
  `05 01 02 02 00 01 03 03 01 01 00`. Python hashlib gives SHA-256
  `ee48a84c1d2b9cb88dc81d5e78412b99dc56a4b17a1ac8187f6ffc92d0d3f1fc`
  for the source and
  `2bce907ccba4bc22dbe683ac52204d6d9c6ac452742e1f4bf1ab39324448629a`
  for the 42-byte result. A third step conditioned on the old RECORD
  failed at index 2. The updated guard allowed removal. The suite checks
  bad digests, provider absence, optional envelopes, empty sequences,
  destination collisions, invalid paths, a missing root, invalid UINT
  and cancellation.
- A 252-byte leaf gave a 255-byte RECORD. One additional byte failed
  at index 1 with `invalid_width`. The example used 83 staged bytes
  (41 + 42), 125 output bytes and 42 temporary bytes. Reducing any
  one allowance by a byte prevented publication. Failure checks compare
  the original input, directory contents and outstanding leases.
- On Linux `tests/publication.cpp` uses the [25-byte 1.0 base](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/snapshot-delta.md).
  After two additions, linker wrappers injected ENOSPC after one byte
  and a separate final link failure. Both returned `io_error`. The
  existing file and input were intact, with no new file or leaked stage.

### Reproduction and regression coverage

On Linux x86-64, GCC 14 syntax checking and Clang 19 object compilation
passed for src/semantic_delta.cpp, tests/ordered_delta.cpp and
tests/publication.cpp using `-std=c++20 -Wall -Wextra -Wconversion -Werror -Iinclude`.
The initial optimized Make build failed on GCC 14 with a
maybe-uninitialized diagnostic in nested error translation. Core now
translates exceptions once per public call. The following invocation
passed from a clean archive of the corrected revision.

```sh
make test-ordered-delta DDM_WITH_OPENSSL=1 CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
```

With DDM_ENABLE_SANITIZERS and DDM_WITH_OPENSSL enabled, all four
focused ASan/UBSan tests passed.

```sh
ctest --test-dir "$sanitized" -R '^(numeric|ordered-delta|publication|revisions)$' --output-on-failure
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
at the Core revision above. With mapping, OpenSSL, Deflate and Zstd
enabled together and disabled together, each configuration passed
30 CTests, 16 installed consumer tests including installed_ordered_delta,
and 397 independent cases with zero failures, errors or untested cases.
Large Blob checks passed 35 cases with one and four workers in each
configuration. The example compiled against both installations and
produced exactly the expected 42 bytes.

This also rechecked the other parts of 10.2.8. The numeric and ordered
tests exercised repeated edits and ordering for [10.2.8.1](ORDERED-FIELD-DELTA.md).
For [10.2.8.2](STREAMING-DELTA.md), the provider-enabled revisions test
checked two distant edits, the 163-byte patch and byte-exact recovery.
The inspect tests include shifted ranges and provider availability.
