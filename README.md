# DDM reference core

This repository owns the C++ reader and writer, type and registry handling, physical encodings, storage access and file tools. The common data model and wire rules are maintained in [ddm-spec](https://github.com/YoungLionOrganization/ddm-spec).

The first reader release must support StandardDDM, SchemaDDM and PackedDDM, including every physical layout listed for them in the brief. The implementation proceeds in smaller testable increments. A working integer primitive is one such increment. A complete reader also needs bootstrap framing, registry interpretation, nested bounds, profile dispatch and conformance evidence.

| Document | Purpose |
|---|---|
| [Component design](DESIGN.md) | Wire examples, decoding contracts and storage boundaries |
| [Core roadmap](ROADMAP.md) | Delivery sequence, dependencies and acceptance cases |
| [Contribution rules](AGENTS.md) | Change control and evidence required for a format change |
| [Program roadmap](https://github.com/YoungLionOrganization/ddm-spec/blob/main/ROADMAP-PROGRAM.md) | Coordination with the database, runtime and conformance projects |

## Current implementation

The C++20 binary primitives are available on the main branch. From the repository root, run the following command with Make and a C++20 compiler.

```sh
make test
```

The API in `ddm/binary.hpp` reads and writes bounded memory buffers, including little-endian unsigned values of one through eight bytes. Failed operations preserve cursor position and output. Borrowed read views require the original input buffer to stay alive. Arbitrary-precision payloads, complete file headers and profile readers are subsequent milestones.

## Candidate StandardDDM field-root reader

Include `ddm/document.hpp` and compile `src/document.cpp` alongside
`src/binary.cpp`. For a file source, keep the file unchanged while the
reader is active. For a memory source, keep the input buffer alive and
unchanged. A returned field value owns its payload bytes.

```cpp
auto opened = ddm::DocumentReader::open_file("record.ddm");
if (auto* reader = std::get_if<ddm::DocumentReader>(&opened)) {
    auto age = reader->field(2);
    auto validation_error = reader->validate_all();
}
```

A field result contains a typed value, an empty optional for an absent ID,
or a structured error. Lookup checks preceding field metadata and reads
only the requested value's bytes. Full validation reads each payload to
check its content and enforces exact file consumption. Integer payloads
retain their complete little-endian representation, including values wider
than 64 bits.

This implementation follows the [draft bootstrap and field-root grammar](https://github.com/YoungLionOrganization/ddm-spec/blob/docs/v0.1.0-reader-bootstrap/BOOTSTRAP-DRAFT.md).
Three-profile conformance remains the v0.1.0 release criterion.
