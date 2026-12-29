# DDM-13 · Constructing nested StandardDDM field roots

## C++20 example

The following writes the 34-byte LIST/TUPLE example to a binary stream.
The unsigned integer 42 and the string A share an input. The final
exclamation mark remains unread.

```cpp
#include <ddm/writer.hpp>
#include <ddm/storage.hpp>
#include <array>
#include <sstream>

std::optional<ddm::DocumentError> example(std::ostream& output) {
    using namespace ddm;
    const std::array registry{FieldDefinition{1,"x",ValueType::list}};
    std::istringstream data("*A!");
    const std::array nodes{
        StreamedNode{1,ValueType::list,2},
        StreamedNode{{},ValueType::unsigned_integer,0,&data,1},
        StreamedNode{{},ValueType::tuple,1},
        StreamedNode{{},ValueType::string,0,&data,1}};
    const StreamedTree tree{registry,nodes,{1,1,1,1,1}};
    return write_standard_tree(tree,output,34);
}
```

For a fresh file use `publish_standard_tree(path,tree,34)` with fresh
input. Both operations borrow names, descriptions and streams for the
duration of the call. Keep the metadata stable. Supply explicit ID,
TYPE, length, reference and offset widths between one and eight bytes.
The default output ceiling is 64 MiB.

## Structure and behavior

List nodes in preorder. A composite specifies the number of immediate
children. After the last child, the next node belongs to the nearest
unfinished ancestor or begins another root field. Root and RECORD
children require a registered field ID, unique within their own scope.
A declaration may appear only in nested records or be absent from all
values. LIST and TUPLE elements use no ID. UNION takes one positional
child and omits the count on disk. Composite input and byte length must
be empty. For a DYNAMIC field supply the concrete node type. The writer
includes that discriminator in LEN. A static field omits the type tag.

Scalar nodes have no children. Pass the exact payload length and a
binary input pointer for nonempty payloads. NULL and empty STRING and
BYTES may omit the input. INT and UINT retain all stored bytes. BOOL
requires a single zero or one. STRING uses the same incremental UTF-8
validation as [direct streams](SCALAR-STREAMS.md).

Use [numeric streams](NUMERIC-STREAMS.md) for raw 1.1 values. DECIMAL
component counts must use the supplied length width.

[OPAQUE and DYNAMIC](OPAQUE-STREAMS.md) shows how to mix a dynamic
scalar with a static extension field without adding a second type tag.

The planner measures each subtree and checks registry agreement,
counts, width fit and total bytes before writing or consuming payloads.
Insufficient widths fail without automatic growth. Short input, invalid
scalar content, cancellation or failed output can leave an external
prefix. Discard it and retry with fresh sources. Neither endpoint needs
to seek. For unknown lengths use [EOF trees](EOF-TREES.md). See [MAP and SET](STREAMED-COLLECTIONS.md)
for collection nodes. See [registered trees](REGISTERED-TREES.md) for custom types.

## Budgets and publication

The final ReadLimits parameter supplies the shared OperationContext.
Allow metadata proportional to nodes and declarations. The plan charges
one frame per node and reserves 128 bytes per possible duplicate entry
and per registry index entry. Input and output are reserved before the
first payload transfer. max_fields bounds each scope, max_validation_nodes
bounds the description, and max_value_depth is capped at 256. Transfer
chunks are bounded by max_value_bytes, max_reader_allocation_bytes and
64 KiB. Cumulative operation charges can survive rejection.

Use a stable directory under the caller's control. File publication
reserves the complete measured file size in temporary storage. It
finishes staging, reopens the file and applies [full nested validation](NESTED-FIELD-IMPORT.md)
before creating an unused destination. Allow input and node budgets
for verification as well as construction. Publication charges output
once. The existing fresh-file durability conditions apply.

## Verification

Linux x86-64 with GCC 14.2. Tested ddm-core
`a5296ab94b1299c92ef0d34ad68f91a2438e6a7dd536156a584cbc58f3b93b16`,
ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
(FORMAT-1.1.md nested and dynamic fields) and ddm-conformance
`8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e`
(nested-values.md). Repeat the [DDM-11 commands](NESTED-SCALAR-STREAMS.md#evidence)
with this core revision, both flag settings, strict Make and the
8,388,611-byte size. Run the [adapter procedure](CONTAINER-EXTRACTION.md#reproduction)
against both installs.

tests/nested_stream.cpp compares the non-seeking writer with both
independent files, including a nested-only declaration in RECORD/UNION.
A local 31-byte DYNAMIC LIST matches a separate literal and yields the
three-byte euro sign through the path reader with one-byte transfers.
A 250-byte scalar fits one length byte but its enclosing LIST requires
more. Planning rejects it without consuming input. Tests also cover
overflow, wrong IDs, invalid arity, short input, bad BOOL, truncated
UTF-8, sink failure and cancellation during verification. Temporary and
output caps of 33 reject the 34-byte file before input. Exact caps
succeed. A second publication preserves the first file.

Both builds passed 20/20 CTests, 7/7 installed consumers and 397/397
independent cases with no skips. Each also passed 19 lazy checks,
19 observations per mapped and buffered mode and 35 large Blob checks
each at one and four workers. OFF exercised buffered fallback. The
strict Make target passed. In a disposable copy of tests/consumer and
its sibling test sources, change the last byte of the expected LIST
from 65 to 66 in nested_stream.cpp. The installed consumer failed at
`exact streamed list`. The independent corpus remains unchanged.

The scale case writes a LIST containing NULL, an empty list, empty
BYTES, empty STRING and a TUPLE with a generated 8,388,611-byte STRING.
The complete file and peak temporary extent were 8,388,689 bytes.
The selected leaf was checked byte by byte. Both source and sink
transfers peaked at 4,096 bytes. The shared context charged 25,165,860
work units and 6,373 peak live bytes enabled or 6,357 disabled under a
128 KiB limit. Live and temporary charges returned to zero. These are
library counters, excluding process RSS and caller-owned storage.
