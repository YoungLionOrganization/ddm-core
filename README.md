# DDM Core

[![CI](https://github.com/YoungLionOrganization/ddm-core/actions/workflows/ci.yml/badge.svg)](https://github.com/YoungLionOrganization/ddm-core/actions/workflows/ci.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C)](docs/GETTING-STARTED.md)
[![GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue)](LICENSE)
[![Releases](https://img.shields.io/github/v/release/YoungLionOrganization/ddm-core?include_prereleases)](https://github.com/YoungLionOrganization/ddm-core/releases)

C++20 reference library for the Dynamic Data Model, a binary format that separates logical types from storage widths. The current reader opens candidate StandardDDM, SchemaDDM, PackedDDM and ContainerDDM files. It reads selected values on demand and validates complete documents on request.

## Try the reader

Build with a C++20 compiler and Make. Python 3 runs the command-line integration test and decodes the sample fixture.

```sh
make all test test-inspect
python3 -c 'from pathlib import Path; Path("sample.ddm").write_bytes(bytes.fromhex(Path("tests/fixtures/standard-field.hex").read_text()))'
./ddm-inspect analyze sample.ddm
./ddm-inspect field sample.ddm 2
./ddm-inspect validate sample.ddm
```

Field 2 prints `UINT 1 bytes 14`. The payload byte `14` is hexadecimal for 20. The sample follows the draft StandardDDM grammar. [Getting started](docs/GETTING-STARTED.md)

## Supported today

| Capability | Current implementation |
|---|---|
| Binary primitives | Bounded byte spans and unsigned little-endian metadata of one through eight bytes |
| Candidate StandardDDM roots | Field, list and mixed roots, with heterogeneous, homogeneous variable-width and homogeneous fixed-width and nullable offset-indexed list roots |
| SchemaDDM | Fixed, inline variable-width, optional and nullable records |
| PackedDDM | Fixed, variable, block-adaptive sequences and fixed record arrays |
| ContainerDDM | Bounded mixed-profile sections and section-root references |
| Payloads | NULL, BOOL, INT, UINT, UTF-8 STRING, BYTES and section references. Integers retain their complete stored representation. |
| StandardDDM writer | Emit a bounded field-root file with runtime-selected metadata widths |
| Storage and codecs | Read-only mapping, verified BlobDDM ranges, immutable snapshots and checked delta application. Optional Zstd and AES-256-GCM providers. |
| Inspection | Report header and body sizes, validate a complete candidate file or select a field by numeric ID or a list element by index |

The v0.1.0 milestone requires all mandatory StandardDDM, SchemaDDM and PackedDDM layouts, including mixed files. The [roadmap](ROADMAP.md) tracks that coverage. The [release guide](docs/RELEASING.md) describes the conformance gate.

## Project documentation

- [Reader API and lifetime](docs/GETTING-STARTED.md)
- [Format and engineering notes](DESIGN.md)
- [Contributor workflow](AGENTS.md) and [licensing and distribution](COPYING.md)
- [Format specification](https://github.com/YoungLionOrganization/ddm-spec) and [independent test fixtures](https://github.com/YoungLionOrganization/ddm-conformance)
