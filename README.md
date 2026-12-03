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

The first C++20 implementation is available on [feat/binary-primitives](https://github.com/YoungLionOrganization/ddm-core/tree/feat/binary-primitives). On that branch, run the following command with Make and a C++20 compiler.

```sh
make test
```

The API in `ddm/binary.hpp` reads and writes bounded memory buffers, including little-endian unsigned values of one through eight bytes. Failed operations preserve cursor position and output. Borrowed read views require the original input buffer to stay alive. Arbitrary-precision payloads, complete file headers and profile readers are subsequent milestones.
