# DDM-21 · Constructing registered StandardDDM 1.1 field trees

## Using the writer

To preserve additional metadata, use the [ordered sequence](ORDERED-TREE-FEATURES.md).
For a registry alone, pass the required 0x0002 feature returned by `encode_type_registry` as
the fourth member of `StreamedTree`. For example, given a validated
`FeatureEnvelope catalog` defining local type 300 as UINT and streams
`input` and `output`, this writes the next two bytes as one static field.

```cpp
using namespace ddm;
constexpr auto type = static_cast<ValueType>(300);
const std::array fields{FieldDefinition{1, "c", type}};
const std::array nodes{StreamedNode{1, type, 0, &input, 2}};
const StreamedTree tree{fields, nodes, {1, 2, 1, 1, 1}, &catalog};
auto error = write_standard_tree(tree, output, 65535);
```

Check the returned error before using output. The envelope, spans,
names and input streams remain caller-owned and must stay valid and
unchanged by the caller throughout the call. Existing three-member
aggregate initialization defaults to a null pointer. Rebuild consumers
because the by-value structure layout changed.

The declaration carries the static TYPE once. Positional children and
DYNAMIC discriminators carry the local ID. The writer resolves each
node in the validated prefix and plans its base shape or scalar transfer
on a copy. Supply immediate children in preorder. RECORD uses document
field IDs. A UNION has one positional child. Registered MAP values are
allowed. Custom keys and SET members have no supported identity rule.
Optional features, unrelated descriptors, inherited definitions and
external handlers cannot authorize a type.

Use [EOF trees](EOF-TREES.md) for independent streams with zero length
in the request. Preflight applies the base minimum before capture.
Replay checks actual lengths and data. Header and field limits constrain
the catalog, which has a separate conservative live allocation charge.
Node and depth bounds still apply. Input, output and temporary storage
budgets must cover all passes. A sequential sink may retain a prefix
after a late validation or I/O error. Use `publish_standard_tree` or
`publish_standard_eof_tree` for verified create-only installation.
Retry with fresh streams and a fresh context.

## Evidence for 6.1.8.2.11 and 6.1.8.3.11

Assignment 969fe02. Tested on Linux x86-64 with GCC 14.2.

- ddm-core `fc24efa0a578e85f7e97d4b77b52ff514dcd11d0e6f1909c5bd3e4a383a48a0c`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0` (FORMAT-1.1.md, required feature 0x0002)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e` (fixtures/type-registry.md)

The initial writer failed the registered construction assertion on
local ID 300. In tests/nested_stream.cpp, registered_construction now
matches all three independent documents including the padded integer,
the alternate local ID and the changed namespace. registered_shapes
checks literal derivatives for LIST, MAP, RECORD, UNION and DYNAMIC,
then exercises 18 preflight failures without consuming input or writing
a prefix. registered_publication checks invalid UTF-8 and BOOL, missing
UINT input, scratch exhaustion, cleanup, retry and destination conflicts.

Run the [Release, install and scale commands](NESTED-SCALAR-STREAMS.md#evidence)
with ON and OFF and the [adapter procedure](CONTAINER-EXTRACTION.md#reproduction).
Use `make test-nested-stream CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`
and run each Release ddm-test-nested-stream with a fresh directory path
and second argument 8388611. The generated STRING is checked byte by
byte through both file and forward projections under a 131072-byte live
budget with 4096-byte transfers. Peaks are operation charges in bytes,
not process RSS.

| Source | Encoded | Peak live ON / OFF | Peak temporary |
| --- | ---: | ---: | ---: |
| Measured | 8388724 | 6879 / 6863 | 8388724 |
| EOF | 8388724 | 7055 / 7039 | 16777335 |

EOF temporarily holds both the input spool and staged document.
Neither route retains live or temporary charges on return.

Strict Make passed. With OpenSSL, Zstd, Deflate and mapping toggled
together, each configuration passed 20 CTests, seven installed consumers,
397 independent cases (no failures, errors or skips), 19 lazy checks,
19 each mapped and buffered and 35 Blob checks at each of 1 and 4
workers including large cases. In a disposable installed consumer,
replace `output.str()==raw_bytes(*doc)` with `output.str()!=raw_bytes(*doc)`
in tests/nested_stream.cpp and rebuild ddm-nested-stream-consumer.
The altered binary failed with `nested stream check failed: registered construction`.
