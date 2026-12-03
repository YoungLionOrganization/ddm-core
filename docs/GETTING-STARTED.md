# Getting started with DDM Core

Run `make all` to build `ddm-inspect` and `make test test-inspect` to test the library and CLI. Compile consumers with C++20, include `include/`, and link the objects built from `src/binary.cpp` and `src/document.cpp`.

## Read one field

```cpp
#include "ddm/document.hpp"
#include <iostream>

int main() {
    auto result = ddm::DocumentReader::open_file("sample.ddm");
    if (const auto* error = std::get_if<ddm::DocumentError>(&result)) {
        std::cerr << "Cannot open document at byte " << error->offset << '\n';
        return 1;
    }
    const auto& reader = std::get<ddm::DocumentReader>(result);
    auto lookup = reader.field(2);
    if (const auto* error = std::get_if<ddm::DocumentError>(&lookup)) {
        std::cerr << "Cannot read field at byte " << error->offset << '\n';
        return 1;
    }
    const auto& field = std::get<std::optional<ddm::FieldValue>>(lookup);
    if (!field) {
        return 3;
    }
    std::cout << field->bytes.size() << " payload bytes\n";
}
```

`open_memory` borrows a buffer. Keep it alive and unchanged while copies of the reader exist. `open_file` opens its own stream and requires stable file contents. Returned fields own their payloads. Integer payloads are little-endian and arbitrary-width. Use the logical type to distinguish signed two's complement, unsigned magnitude and raw bytes.

A lookup scans earlier entry framing and skips those payloads. A successful lookup can precede a malformed later entry. Use `validate_all()` for exact file consumption and validation of every field. Its empty optional means success. `ReadLimits` sets header, field-count and per-value limits. Its defaults are 64 KiB, 100,000 fields and 16 MiB respectively.

## CLI exit codes

| Code | Meaning |
|---:|---|
| 0 | Successful validation or field lookup |
| 1 | I/O or document error |
| 2 | Invalid command line or field ID |
| 3 | Requested field or element is absent |

The field command prints the logical type, byte count and payload as hexadecimal. Diagnostics include absolute byte offsets and available field context.

Use `ddm-inspect element FILE INDEX` for a zero-based list index. The C++ equivalent is `reader.at(index)`. A fixed-width list checks its entire extent at open and reads the selected element directly. Heterogeneous and variable-width lists traverse earlier framing to locate the requested element.
