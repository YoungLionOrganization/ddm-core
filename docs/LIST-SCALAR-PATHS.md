# DDM-68 · Read one scalar from a StandardDDM list (6.2.6)

Use `DocumentReader::stream_list_scalar_path` when an item can exceed
the materialization limit for `at()`. With the independent list-registry.md
example, this call selects field 5 in the first record and writes A.

```cpp
#include <ddm/document.hpp>
#include <array>

auto read_name(const ddm::DocumentReader& reader, std::ostream& scratch) {
    const std::array<std::uint64_t, 1> path{5};
    return reader.stream_list_scalar_path(0, path, scratch);
}
```

Check the result before publishing scratch data. A later sibling can
invalidate a value already written to the borrowed stream. On
`DocumentError`, discard the output and inspect the absolute byte offset
and logical index. An empty optional means the item or path was absent.
NULL and empty BYTES both have length zero and retain distinct types.
Success verifies the selected item, including siblings on a missing
nested path. Use `validate_all()` for the entire document.

An empty path selects a scalar item. Each step selects a RECORD field
by ID or a zero-based child of LIST, TUPLE or SET. MAP slots alternate
key and value. UNION has one slot at zero. A DYNAMIC declaration in the
owning registry consumes an actual type within the field extent without
adding a step. Static fields carry only ID, length and payload. The
terminal value must satisfy the existing streaming scalar rules.

## Access and resource limits

The public declaration is in include/ddm/document.hpp. In src/document.cpp
the reader uses the following locators before calling State::walk_field.

| Standalone Standard mode | Source of the item extent |
| --- | --- |
| 0 and 1 | visit_sized_list starts at the nearest available checkpoint or the first frame. Mode 0 reads the item's type. Mode 1 uses the descriptor. |
| 2 | Opening the list checks the count and stride before direct lookup. |
| 3 | block_extent finds the block by its first ordinal and uses its local stride. |
| 4 | offset_extent reads adjacent offsets and the validity bit. A null slot must have equal offsets. |

Earlier frame headers may be needed to find the item. Their contents
are outside the validation guarantee. The reader charges the selected
payload once to the validation byte budget and visits each nested node.
Depth, child work, operation cancellation and output limits still apply.
Scalar transfers obey max_value_bytes. Duplicate detection retains
record IDs and typed MAP keys and SET members under allocation limits.
Identity bytes also count toward the materialization limit. A small
output therefore does not guarantee constant memory for every item.

This operation excludes mixed roots, schema rows, PackedDDM and other
layouts. It changes no wire rules or WD-026 decisions. Mutation and
conversion remain under 6.2.7.

## Reproduction and evidence

- ddm-core `4a619a1db526003c213b83d84a10cd865ded32031e3052a81a97a730f7786395`
- ddm-spec FORMAT-1.1.md `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`

The new client initially failed to compile against the assignment
revision because DocumentReader lacked the method. In tests/nested_stream.cpp,
list_paths compares all 46 bytes of the writer result with the first
fixtures/list-registry.md vector and reads directly from the vector.
Field 9 precedes field 5 on the wire. The two-byte UINT does not alter
the location or type of the following STRING.

The remaining cases are local regression tests. The writer builds two
RECORD items in each mode with a DYNAMIC field containing a UNION.
With checkpoint intervals zero and one, path {7, 0} returns A from
ordinal one. Replacing its actual tag with 27 or 255 fails at that
discriminator while ordinal zero stays readable. list_limits checks
a LIST containing a TUPLE at ten bytes, four nodes, depth two, three
child visits and one output byte. Reducing any one limit fails. Other
cases cover cancellation, a failed sink, a child crossing its parent,
invalid trailing UTF-8 and an unselected duplicate SET member. A
missing MAP slot still requires all three identity bytes. Two fail,
three pass, and both paths release the temporary allocations.

On Linux x86-64, compile src/document.cpp and tests/nested_stream.cpp
with C++20, -Wall -Wextra -Wconversion -Werror and -Iinclude. GCC 14.2
syntax checks and Clang 19.1.7 object builds passed. The
DDM_ENABLE_SANITIZERS build passed the nested executable with ASan and
UBSan at 131075 payload bytes.

Run from the repository for both ON and OFF, with a fresh build and
installation prefix for each configuration.

```sh
cmake -S . -B "$build" -DCMAKE_BUILD_TYPE=Release -DDDM_ENABLE_MMAP="$flag" \
  -DDDM_WITH_ZSTD="$flag" -DDDM_WITH_DEFLATE="$flag" -DDDM_WITH_OPENSSL="$flag"
cmake --build "$build"
ctest --test-dir "$build" --output-on-failure
"$build/ddm-test-nested-stream" "$(mktemp -d)/stream" 8388608
cmake --install "$build" --prefix "$prefix"
cmake -S tests/consumer -B "$consumer" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix"
cmake --build "$consumer"
ctest --test-dir "$consumer" --output-on-failure
```

In list_scale the caller supplied shared memory containing a TUPLE with
one 8388608-byte BYTES child. With max_value_bytes set to 4096, at(0)
returned resource_limit. Projection emitted every byte in writes of at
most 4096 bytes. Both runs materialized 20 bytes and returned live charges
to zero on reader destruction. Peak operation charges were 6076 bytes
with providers and mapping enabled and 6060 disabled. These counters
exclude caller-owned input, fixture construction and process overhead.

For each prefix, build ddm-conformance/tools/adapter with CMAKE_PREFIX_PATH
pointing to the installation. Run tools/run_vectors.py --verify-providers
with --cli pointing to ddm-inspect, --adapter pointing to the built
ddm-conformance-adapter and --implementation-revision set to the core
revision above. Add --zstd --deflate --openssl for the enabled build.
Both reports recorded 397 passes, zero failures, zero errors and zero
untested cases. The separate tools/blob_cases.py --large runs passed
35 cases with one and four workers per configuration. These check
format regressions. The native consumer exercises the new API.

Each configuration passed all 29 CTests and all 15 installed consumer
tests, including installed_nested_stream. GCC also checked the example
above against the public header.
