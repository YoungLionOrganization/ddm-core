# DDM Core

[![CI](https://github.com/YoungLionOrganization/ddm-core/actions/workflows/ci.yml/badge.svg)](https://github.com/YoungLionOrganization/ddm-core/actions/workflows/ci.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C)](docs/GETTING-STARTED.md)
[![LGPL-3.0-only](https://img.shields.io/badge/license-LGPL--3.0--only-blue)](LICENSE)
[![Releases](https://img.shields.io/github/v/release/YoungLionOrganization/ddm-core?include_prereleases)](https://github.com/YoungLionOrganization/ddm-core/releases)

C++20 reference library for the Dynamic Data Model, a binary format that separates logical types from storage widths. Open and write candidate DDM 1.0 and 1.1 files, read individual values on demand, and validate full documents. The project is preparing its first interoperable release.

## Try the reader

Build with a C++20 compiler and Make. Python 3 runs the command-line integration test and decodes the sample fixture.

```sh
make all test test-inspect
python3 -c 'from pathlib import Path; Path("sample.ddm").write_bytes(bytes.fromhex(Path("tests/fixtures/standard-field.hex").read_text()))'
./ddm-inspect providers
./ddm-inspect analyze sample.ddm
./ddm-inspect field sample.ddm 2
./ddm-inspect validate sample.ddm
```

Field 2 prints `UINT 1 bytes 14`. The payload byte `14` is hexadecimal for 20. The sample follows the draft StandardDDM grammar. [Getting started](docs/GETTING-STARTED.md)

## Supported today

| Capability | Current implementation |
|---|---|
| StandardDDM | Field, list and mixed roots. Readers and writers for the existing draft layouts. |
| SchemaDDM | Fixed and inline records, nullable and optional fields, defaults, indexed tails and bounded overflow. |
| PackedDDM | Fixed, variable and adaptive sequences, fixed record arrays, run-length encoding, dictionaries and bit-packed UINTs. |
| ContainerDDM | Editable bounded directories, local references and optional AES-256-GCM authenticated sections. |
| ImmutableDDM and DeltaDDM | Deduplicated blocks, Merkle manifests, persisted byte edits and verified reconstruction. |
| LazyDDM and MappedDDM | Shared bounded caches and read-ahead, read-only file mapping, and lifetime-safe byte and fixed-value views. |
| BlobDDM | Raw, Zstd, LZ4 and DEFLATE chunks, with bounded streaming in both directions. |
| Logical values | Arbitrary-precision integer and exact decimal arithmetic, canonical built-in scalar and composite values. |
| Tools | JSON analysis, validation, field and record lookup, repacking, UINT layout optimization, snapshots and delta application. |

The [implementation status](docs/IMPLEMENTATION-STATUS.md) tracks limits and evidence for all nine profiles. Build an installable C++20 package with CMake or use Make for CLI development. [Getting started](docs/GETTING-STARTED.md)

## Project documentation

- [Reader API and lifetime](docs/GETTING-STARTED.md)
- [Master architecture and engineering contract](ARCHITECTURE.md) — all 20 profiles, shared systems, wire invariants, implementation requirements and long-term integration boundaries.
- [Granular numbered roadmap](ROADMAP.md) — matching requirement IDs, independently checkable subtasks, and conservative completion evidence.
- [Open wire decisions](docs/WIRE-DECISIONS-OPEN.md) and [COLOR design proposal](docs/COLOR-DESIGN.md)
- [UUID design proposal](docs/UUID-DESIGN.md)
- [GRADIENT design proposal](docs/GRADIENT-DESIGN.md)
- [Format and engineering notes](DESIGN.md) and [release process](docs/RELEASING.md)
- [Contributor workflow](AGENTS.md) and [licensing and distribution](COPYING.md)
- [Format specification](https://github.com/YoungLionOrganization/ddm-spec) and [independent test fixtures](https://github.com/YoungLionOrganization/ddm-conformance)

## License

This revision is licensed under the [GNU Lesser General Public License v3.0 only](LICENSE) (`LGPL-3.0-only`), except where separately noted. The LGPL incorporates the [GNU GPL v3](COPYING). Include both texts when redistributing this project.
