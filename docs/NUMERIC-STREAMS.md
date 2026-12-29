# DDM-18 · StandardDDM 1.1 numeric field streams

## Choosing an API

Use [direct scalar reads](SCALAR-STREAMS.md), [nested paths](NESTED-SCALAR-STREAMS.md)
or [full validation and import](NESTED-FIELD-IMPORT.md) for FLOAT, DECIMAL,
TIMESTAMP and DURATION in 1.1 field roots. A successful projection checks
the selected payload and surrounding framing. Full validation also checks
skipped values. Discard the entire sink on any error, even after a prefix
has been emitted. The BYTES-only call still requires a BYTES field.

| Wire type | Payload | Writer |
| --- | --- | --- |
| FLOAT | Exactly four or eight little-endian bytes | Direct or tree |
| TIMESTAMP | Nonempty signed nanoseconds from the POSIX epoch | Direct or tree |
| DURATION | Nonempty signed nanoseconds | Direct or tree |
| DECIMAL | Two counted, nonempty signed integers, coefficient then exponent | Explicit-width tree |

Both measured and EOF sources are supported. The temporal integers
retain arbitrary widths and sign extension. FLOAT bytes pass through
without arithmetic, including signed zero and NaN payloads. FLOAT and
DECIMAL remain invalid MAP keys and SET members.

The direct writer chooses metadata widths automatically and rejects raw
DECIMAL before consuming inputs. Its embedded counts need to match the
document LENGTH_WIDTH. For example, to write 12345 × 10⁻³ using
one-byte counts and preserve its scale, use this C++20 function.

```cpp
#include <ddm/writer.hpp>
#include <array>
#include <sstream>

auto write_decimal(std::ostream& sink) {
    using T = ddm::ValueType;
    std::istringstream raw(std::string("\x02\x39\x30\x01\xfd",5));
    const std::array defs{ddm::FieldDefinition{1,"d",T::decimal}};
    const std::array nodes{ddm::StreamedNode{1,T::decimal,0,&raw,5}};
    return ddm::write_standard_tree({defs,nodes,{1,1,1,1,1}},sink,29);
}
```

For [EOF sources](EOF-TREES.md) set the supplied length to zero and
use separate streams. Minimum DECIMAL size is twice the sum of LENGTH_WIDTH
and one, allowing a byte for each signed integer. For fresh files use publish_standard_tree or
publish_standard_eof_tree. A malformed exponent can surface during
replay. Staging protects the destination. Retry with fresh input.

## Validation and costs

The shared validator in src/scalar_stream.hpp reads each count across
chunk boundaries, rejects zero or an extent exceeding the remaining
payload and skips that many integer bytes before the next count. It
requires exactly two components and rejects trailing data. The state
is fixed size. Transfer buffers and I/O, work, output and staging costs
still apply. The outer LEN and projected byte count include both inner
counts. Stored bytes never undergo canonicalization.

## Evidence for 6.1.8.2.8 and 6.1.8.3.8

Assignment 2e264ec. Linux x86-64, GCC 14.2.

- ddm-core `9893bc180edd2113063bbf7ebec4e444518b06821bdab4bd09677e9689843b85`
- ddm-spec `104b8e5a82408d93ae3fb1a284bf5ebbf1ba3f5559035a189fd2dae6f57f33b0`
  (FORMAT-1.1.md, Additional scalar values)
- ddm-conformance `8821845dbca87f16e33603fca06f262119860a929c8903d42ef7c3dd5196913e` (fixtures/scalar-values.md)

Follow the [Release, install, Make and scale commands](NESTED-SCALAR-STREAMS.md#evidence)
for ON and OFF and the [adapter procedure](CONTAINER-EXTRACTION.md#reproduction)
at these revisions. Also run
`make test-scalar-stream CXXFLAGS='-O2 -Wall -Wextra -Wconversion -Werror'`.

The independent 53-byte fixture initially failed full streaming
validation. Local tests in tests/nested_stream.cpp now reproduce its
exact bytes via measured and EOF publication and import. One-byte
reads cover memory with both index settings and forward input.
An empty exponent fails at 46 in field 2 in ordinary and bounded
validation. All three storage paths reject it, release scratch space,
allow fresh retry and protect an occupied destination. Three FLOAT
bytes fail at 36. Additional literal tests exercise split count widths
1 through 8, oversized counts, a missing exponent header, trailing
bytes, nonminimal temporal encodings and nested dynamic dispatch.

Each configuration passed 20/20 CTests, 7/7 installed consumers,
397/397 independent cases, 19 lazy checks, 19 observations each for
mapped and buffered paths and 35 large Blob checks each at one and
four workers. OFF exercises buffered fallback. Both strict Make targets
passed. The C++20 example compiled and produced 29 bytes. Changing
the expected DECIMAL start in numeric_fields from 42 to 43 in a
disposable consumer copy and rebuilding ddm-nested-stream-consumer
against the enabled install failed at `independent nested payload`
before scratch creation.

The scale test generated an 8,388,611-byte coefficient, two four-byte
counts and a one-byte negative exponent. It published an 8,388,656-byte
document, validated it and compared each projected payload byte with
the source. The live cap was 128 KiB and the materialization cap 128
bytes. Largest source and sink transfers were 4,096 bytes.

| Source | Peak temporary bytes | Peak live ON | Peak live OFF |
| --- | ---: | ---: | ---: |
| Measured | 8,388,656 | 6,373 | 6,357 |
| EOF | 16,777,276 | 6,549 | 6,533 |

Counters measure library charges across publication, validation and
projection. They exclude RSS, OS caches and the test fixture file.
All live and temporary leases returned to zero.
