# DDM-91 · Ordered field transactions (10.2.8.1)

Use `apply_ordered_field_delta` when one edit depends on the result of
another. For example, a transaction can increase a registered UINT from
20 to 256 and then subtract one only if the first step produced 256.

```cpp
#include <ddm/semantic_delta.hpp>
#include <array>

ddm::DocumentResult<std::vector<std::byte>> update(std::span<const std::byte> source) {
    using B = std::byte;
    constexpr std::array before{B{20}};
    constexpr std::array amount{B{236}};
    constexpr std::array after{B{0}, B{1}};
    constexpr std::array one{B{1}};
    const std::array changes{
        ddm::FieldDelta{2, ddm::FieldDeltaKind::add, amount, ddm::FieldExpectation::equal, before},
        ddm::FieldDelta{2, ddm::FieldDeltaKind::subtract, one, ddm::FieldExpectation::equal, after},
    };
    return ddm::apply_ordered_field_delta(source, changes);
}
```

## What commits

The call returns either one fully validated StandardDDM field-root
document or a DocumentError. It never writes to the original buffer or
publishes a file. Keep the input and all payload spans stable for the
call. On a step error, `path.logical_index` identifies the failing edit
starting at zero. Existing field and byte diagnostics describe the
private state for that step. Batch checks such as an excessive operation
count or a final digest mismatch have no step index.

The span determines execution order. Each SET, REMOVE, ADD or SUBTRACT
reads the result of its predecessors. Equality uses the existing typed
canonical comparison. The missing guard only matches absence. REMOVE
leaves the declaration in place, so a later SET can append a present
empty value. The existing writer preserves the source version, widths,
registry and supported optional envelopes. Each state must be valid
even if the next step would replace it. An empty sequence makes one
validated copy. For distinct fields with guards against a single
snapshot, `apply_field_delta` still rejects duplicate IDs.

Set `OrderedFieldDeltaOptions::expected_base` or `expected_target` to
check SHA-256 over the complete stored input or final output respectively.
A mismatch returns `integrity_failure`. Without OpenSSL a requested
digest returns `provider_unavailable` when reached. Without digest guards
these operations work in both provider configurations.

## Cost and limits

- The defaults allow 1024 operations and 64 MiB of cumulative staged
  bytes. Use `max_operations` and `max_staged_bytes` to change these
  limits. Each encoded document including the final one consumes its
  full size. An empty sequence still consumes the size of its copy.
- Each step reuses the existing field mutation path and validates the
  encoded state under the supplied ReadLimits. The writer holds the
  previous document while building the next. It discards superseded
  states. Repeatedly editing a large document therefore costs a full
  rewrite and validation per step. Prefer the single-snapshot API for
  independent operations on large inputs.
- With a shared OperationContext, intermediate snapshots count against
  output bytes and their retained capacities count against retained
  bytes between steps. Work and allocation charges are cumulative.
  Failure releases scratch and retained leases. It does not refund
  work or previously charged output. Canonical comparisons can need
  more space than the raw payload alone.

This API adds no persisted operation IDs or semantic patch encoding.
[WD-012](WIRE-DECISIONS-OPEN.md) remains open. For mixed root and RECORD
edits with create-only publication see [DDM-92](FIELD-TRANSACTION-ROLLBACK.md).

## Evidence

Core `497be40d60637740ee20a7154d580a51fe486a66540cb6cdd268d96fafbf4359`
includes the declaration in include/ddm/semantic_delta.hpp and execution
in src/semantic_delta.cpp. The applicable
[1.0 field rules](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/BOOTSTRAP-DRAFT.md)
and [1.1 envelopes](https://github.com/YoungLionOrganization/ddm-spec/blob/104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0/FORMAT-1.1.md)
are unchanged.

Before implementation, the interleaved four-edit case in tests/numeric.cpp
failed against the snapshot API. It now verifies both duplicate rejection
and byte-exact restoration with the ordered API. tests/ordered_delta.cpp
also runs as an installed consumer. It uses independent inputs with local
transaction assertions.

- [STD-FIELD-001](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/standard-field.md)
  matched the literal expected bytes at 256 and 255. Reordering failed at
  step 0, a stale guard failed at step 1 and UINT underflow failed at
  step 2. The tests also cover invalid UTF-8 before a later overwrite,
  unknown fields, digest mismatch and unavailable providers.
- [Standard 1.1 BYTES fields](https://github.com/YoungLionOrganization/ddm-conformance/blob/8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e/fixtures/standard-bytes-fields.md)
  yielded 40, 42 and 43 bytes after removal, empty reinsertion and SET.
  The exact 125-byte limit passed. A 124-byte limit rejected step 2.
  The tests check original bytes, optional envelope preservation, invalid
  guards, operation and value limits, cancellation and lease release.

### Reproduction

On Linux x86-64, GCC 14 syntax checks and Clang 19 object compilation
passed for src/semantic_delta.cpp, tests/ordered_delta.cpp and
tests/numeric.cpp with -std=c++20 -Wall -Wextra -Wconversion -Werror
-Iinclude. The example above produced the exact expected document on
STD-FIELD-001 against both installed libraries.

The Make test passed from a clean archive. Both focused tests passed
under ASan/UBSan with DDM_ENABLE_SANITIZERS and DDM_WITH_OPENSSL enabled.

```sh
make test-ordered-delta DDM_WITH_OPENSSL=1 CXX=g++ CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'
ctest --test-dir "$sanitized" -R '^(numeric|ordered-delta)$' --output-on-failure
```

Repeat the [Release and corpus procedure](SCHEMA-BLOCK-FIT.md#evidence)
at the Core revision above. With mapping, OpenSSL, Deflate and Zstd
enabled together and disabled together, each build passed 30 CTests
and 16 installed consumer tests including installed_ordered_delta.
Each independent regression run passed 397 cases with zero failures,
errors or untested cases. Large Blob checks passed 35 cases with one
and four workers per configuration. The independent corpus checks
existing format behavior. The ordered API checks are local tests.
