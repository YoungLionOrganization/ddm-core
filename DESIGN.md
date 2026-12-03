# ddm-core design requirements and engineering notes

The worked guidance below expands the architecture brief for this component. The numbered sections that follow preserve its requirements, examples and draft alternatives. Consult the [decision report](https://github.com/YoungLionOrganization/ddm-spec/blob/main/DECISIONS.md) before treating a proposed allocation or encoding as stable.

## Worked reader and writer cases

### Decode the 61-byte StandardDDM example

Section 9 illustrates one candidate grammar. Slice the file at byte 42, the header length stored as little-endian `2A 00`. The 16-byte prefix leaves 26 bytes of registry data, including the two-byte count. At offset 42 the two-byte count introduces three fields. The first entry at offset 44 occupies six bytes: field ID 1, payload length 3 and UTF-8 bytes for “Ali”. The second entry starts at 50 and ends at 54. Look up ID 2 as UINT and decode `14` as 20. The final entry starts at 54 and ends at 61. Resolve ID 3 in this example's own registry and decode “read”. A reader that consumes a type byte after each field ID loses alignment on the very first entry.

For a negative case, increase the last length from four to five and leave the file unchanged. The reader must detect the missing byte inside the record boundary. An implementation that reports the record as complete has accepted a truncated payload. For an embedding test, place valid adjacent data after the declared section and repeat: bytes in a neighboring section cannot satisfy the missing byte.

### Resolve a nullable variable-width collection

Take three logical elements: an empty string, a null and the string “A”. For an offset-table layout with empty physical spans for the first two positions, the payload can be one byte and the four offsets can be 0, 0, 0 and 1. Consult validity independently before decoding an element. Equal offsets yield an empty byte range, and the validity information determines which empty range represents null. Derive lengths only after checking the order and bounds of both offsets. Specify the offset origin and the validity bit order in the layout grammar.

### Grow a fixed-width value

In a packed block of one-byte UINTs, replacing 255 by 256 requires two bytes for the new value. Consult the block's declared width policy before touching the old payload. For a widening policy, size the replacement block and its metadata with checked arithmetic, preserve all existing logical values, then publish its descriptor. For a reject policy, return a range error with the prior block readable. For overflow storage, verify both the slot marker and target extent. Growing the payload may push a section offset past its metadata width even when every element now fits.

### Ownership and error boundaries

Direct access returns a view into a validated, live buffer. A mapped region needs a lifetime covering each view. A decompressed, decrypted or relocated value may require newly owned storage. Document lifetime and allocation behavior on each API that can return either representation. Enforce configured byte, element and nesting budgets before allocation and preserve enough error context to identify the profile, structure and byte offset.

### File tools

An analyzer should report occupied bytes by header, registry, directory and payload, so a user can reproduce a space claim. A validator should distinguish bounded structural checks from a full semantic traversal. Before publishing a conversion, establish whether the target preserves logical types, identities, schemas, nullability and opaque extensions. An optimizer should report the input distribution, chosen layout and measured size or access cost alongside the output. Evidence for a size improvement must include all required metadata.

---

# 5. Universal DDM Type System
Develop a shared Type Registry for standard and custom DDM data types.

A Type ID must identify the meaning of a data type independently of its physical size.

## 5.1. Type ID groups

Preserve the following classification.

```text
0x0*  Basic types
0x1*  Dynamic / composite types
0x2*  Additional dynamic types, if required
Remaining IDs: Custom and extension types
```

Keep the basic type groups separate.

Confirm the precise numeric ID assignments when drafting the specification.

Consider the following initial assignments.

| Type ID | Name | Description |
|---|---|---|
| 0x00 | NULL | Absence of a value |
| 0x01 | BOOL | Boolean |
| 0x02 | INT | Signed arbitrary-precision integer |
| 0x03 | UINT | Unsigned arbitrary-precision integer |
| 0x04 | FLOAT | Floating-point |
| 0x05 | STRING | Encoded character sequence |
| 0x06 | BYTES | Raw binary |
| 0x07 | DECIMAL | Exact decimal number |
| 0x08 | TIMESTAMP | Temporal instant |
| 0x09 | DURATION | Temporal duration |
| 0x0A–0x0F | RESERVED | Future basic types |
| 0x10 | RECORD | Object keyed by Field ID |
| 0x11 | LIST | Ordered collection |
| 0x12 | MAP | Key-value collection |
| 0x13 | SET | Collection of unique elements |
| 0x14 | TUPLE | Positional composite data |
| 0x15 | REFERENCE | Object reference |
| 0x16 | FUNCTION_REF | Function reference |
| 0x17 | FUNCTION | Function definition |
| 0x18 | TENSOR | Multidimensional data |
| 0x19 | UNION | One of several alternative types |
| 0x1A | EXTENSION | Extensible data definition |

These assignments are an initial proposal.

Document the following for each new type.

- Logical meaning.
- Valid VALUE encodings.
- Minimum and maximum valid lengths.
- Nullability.
- Canonical representation.
- Equality semantics.
- Ordering semantics.
- Hash semantics.
- Whether it contains references or nested data.
- Compatibility with each profile.

## 5.2. INT encoding

Evaluate two's complement binary encoding for INT and define the chosen encoding precisely in the reference specification.

Little-endian is the proposed initial byte order.

```text
Value       LENGTH       Binary

0           1            00
127         1            7F
128         2            80 00
255         2            FF 00
-1          1            FF
-128        1            80
-129        2            7F FF
-256        2            00 FF
```

Dynamic and canonical encodings must remove redundant sign-extension bytes.

A fixed-width encoding must sign-extend the value to the physical width specified by the schema.

Signed integer comparison must account for numeric order. Ordinary byte sequence comparison is insufficient.

## 5.3. UINT encoding

Store UINT as an unsigned binary integer.

Examples

```text
0       -> 00
255     -> FF
256     -> 00 01
65536   -> 00 00 01
```

The value 18,446,744,073,709,551,616 has this encoding.

```text
00 00 00 00 00 00 00 00 01
```

Its LENGTH is 9 bytes.

Canonical encoding must remove redundant high-order zero bytes.

Define the canonical representation of zero explicitly. The initial proposal is a single `00` byte.

Converting a negative INT to UINT must never happen silently.

## 5.4. FLOAT encoding

Keep a single logical FLOAT Type ID across physical widths.

Use metadata to express the width, as in these examples.

```text
TYPE = FLOAT
ENCODING = IEEE754
BYTE_LENGTH = 4
```

Another width uses the same type.

```text
TYPE = FLOAT
ENCODING = IEEE754
BYTE_LENGTH = 8
```

The length of a FLOAT alone may be insufficient to determine all floating-point semantics.

Define each of the following explicitly.

- Exponent and mantissa layout.
- IEEE 754 conformance.
- NaN.
- Infinity.
- Signed zero.
- Subnormal values.
- Precision.
- Rounding policy.
- Canonical NaN policy.
- Alternative high-precision floating-point encodings.

Dynamic FLOAT widths do not guarantee an automatic, lossless increase in precision at every operation. Define an arithmetic precision policy separately.

## 5.5. DECIMAL encoding

Use DECIMAL particularly in systems that require exact decimal arithmetic.

One possible logical representation is

```text
VALUE = COEFFICIENT × 10^EXPONENT
```

Example

```text
12.345
COEFFICIENT = 12345
EXPONENT = -3
```

Both the coefficient and the exponent must support arbitrary-precision INT.

Specify the following.

- Scale.
- Precision.
- Canonical trailing-zero policy.
- Exact equality.
- Representation-preserving equality.
- Rounding mode.
- Overflow and resource limits.

DECIMAL and FLOAT are distinct logical types.

## 5.6. STRING encoding

Evaluate UTF-8 as the default text encoding for STRING and establish the default in the specification.

LENGTH must count encoded bytes, independently of the number of Unicode characters.

Examples

```text
Ali       = 3 bytes
YoungLion = 9 bytes
Çağ       = 5 bytes
🦁        = 4 bytes
```

A STRING may contain a `00` byte. General DDM storage must support strings independently of null termination.

Reject invalid UTF-8 explicitly or apply a separate validation policy defined in the specification.

Unicode normalization must never silently alter data.

Define STRING equality and collation rules separately at the database layer.

## 5.7. NULL, MISSING, and EMPTY

The following states must remain distinct.

```text
NULL
MISSING
EMPTY_STRING
EMPTY_LIST
EMPTY_MAP
ZERO
FALSE
```

Example

```text
NULL               -> TYPE NULL, LEN 0
Empty STRING       -> TYPE STRING, LEN 0
UINT zero          -> TYPE UINT, LEN 1, VALUE 00
```

Distinguish an absent schema field from a present field whose value is NULL.

Use a presence bitmap and a validity bitmap together when necessary.

---

# 6. Universal DDM File Header
Every DDM file must begin with a common bootstrap header so that a reader can recognize the format without prior knowledge of the file.

The header must provide the following information.

```text
Magic
Specification version
Profile ID
Profile version
Feature flags
Root mode
Byte order
ID width
TYPE width
LENGTH width
REFERENCE width
OFFSET width
Header length
Section directory information
Registry descriptors
Required feature information
Optional extensions
```

Require only the metadata a given file needs. Small files should support a minimal header, and more complex files should support an extensible header.

## 6.1. Bootstrap header

The decoder must know the necessary widths before reading variable-width metadata.

Certain fields in the initial header must therefore have fixed, predefined layouts.

An initial draft layout follows.

```text
Offset  Size  Field

0       4     Magic
4       1     Major version
5       1     Minor version
6       1     Profile ID
7       1     Base flags
8       1     ID_WIDTH
9       1     TYPE_WIDTH
10      1     LENGTH_WIDTH
11      1     REF_WIDTH
12      1     OFFSET_WIDTH
13      1     Root / options
14      2     Header length
```

The initial header occupies 16 bytes in total.

Example

```text
44 44 4D 00
01 00
01
00
01 01 02 01 02
00
10 00
```

This bootstrap layout is a draft. Consider the following when preparing the final specification.

- Support for extended Profile IDs.
- Profile version.
- Support for large headers.
- Header checksum.
- A distinction between required and optional features.
- Registry offsets.
- Section directory offset.
- Metadata namespaces.
- Header extension framing.

Headers may exceed 16 bytes. Keep header overhead to the amount needed.

## 6.2. Metadata widths

The following widths must be independent of one another.

```text
ID_WIDTH
TYPE_WIDTH
LENGTH_WIDTH
REF_WIDTH
OFFSET_WIDTH
```

Define additional width categories as needed.

```text
COUNT_WIDTH
SCHEMA_ID_WIDTH
PROFILE_ID_WIDTH
FUNCTION_ID_WIDTH
PAGE_ID_WIDTH
TRANSACTION_ID_WIDTH
SEQUENCE_WIDTH
```

Give a metadata category a separate width only when needed. Categories may share a width where appropriate and safe.

Metadata widths may be 1, 2, 3, 4, 5, 6, 8, or any other valid number of bytes.

Example

```text
ID_WIDTH = 1
TYPE_WIDTH = 1
LENGTH_WIDTH = 3
REF_WIDTH = 5
OFFSET_WIDTH = 6
```

TYPE_WIDTH describes the width of the type identifier. The VALUE has its own width.

LENGTH_WIDTH and the actual LENGTH are likewise independent.

## 6.3. Section-specific metadata

In ContainerDDM and segment-based DDM files, each section must be able to specify its own metadata widths.

Example

```text
Global Header
    Default ID_WIDTH = 2
    Default LENGTH_WIDTH = 4

Section 01
    Profile = STANDARD
    ID_WIDTH = 1
    LENGTH_WIDTH = 2

Section 02
    Profile = COLUMNAR
    ID_WIDTH = 2
    LENGTH_WIDTH = 3

Section 03
    Profile = BLOB
    OFFSET_WIDTH = 8
    LENGTH_WIDTH = 6
```

Section overrides must preserve the validity and unambiguous meaning of the global header.

Define metadata inheritance rules explicitly.

---

# 7. Registry System
Create a registry system to avoid storing the same DDM metadata repeatedly.

Consider the following registry categories.

```text
Field Registry
Type Registry
Schema Registry
Object Registry
Reference Registry
Function Registry
Dependency Registry
Encoding Registry
Profile Registry
Codec Registry
Resource Registry
```

Small, simple files need only a subset of the registries.

Include only the registries in use.

## 7.1. Field Registry

The Field Registry associates a field ID with its name and type.

Example

```text
ID  NAME        TYPE

01  name        STRING
02  age         UINT
03  scope       LIST
04  permissions LIST
05  account     RECORD
```

The Field Registry must also support the following optional metadata.

```text
Nullable
Optional
Default value
Logical constraints
Child schema reference
Container mode
Common element type
Allowed types
Preferred encoding
Field aliases
Version metadata
```

Individual fields may omit metadata that does not apply to them.

When the Field Registry maps a field ID to a known type, omit TYPE from the body.

Define a registry scoping mechanism that supports the following.

- A file-wide field registry.
- Section-local registry.
- Schema-local registry.
- Nested record context.
- Registry inheritance and overrides.

For example, ID 01 can identify different fields in two record schemas. The decoder must resolve the ID from its context.

Check for registry collisions, invalid IDs, and duplicate field definitions.

## 7.2. Type Registry

Custom types must have their own logical definitions.

Example

```text
Custom type: Color

Fields:
    red   UINT
    green UINT
    blue  UINT
    alpha UINT
```

The physical widths in this example are

```text
red:   1 byte
green: 1 byte
blue:  1 byte
alpha: 1 byte
```

Each component of Color uses the same standard UINT type.

A custom type must support definitions for the following.

- Stable type identity.
- Type namespace.
- Type version.
- Base representation.
- Schema.
- Constraints.
- Validation.
- Canonical representation.
- Serialization behavior.
- Optional function references.
- Optional dependency metadata.

The header must support the physical widths of custom type IDs.

Prevent collisions between global built-in IDs and file-local custom IDs.

## 7.3. Schema Registry

The Schema Registry defines reusable record and collection structures.

A schema may contain the following information.

```text
SCHEMA_ID
SCHEMA_VERSION
FIELD_COUNT

For each field:
    FIELD_ID
    LOGICAL_TYPE or FIELD_REGISTRY_REF
    REQUIRED / OPTIONAL
    NULLABLE
    DEFAULT_VALUE
    ENCODING
    WIDTH
    WIDTH_POLICY
    CONSTRAINTS
```

The schema may omit TYPE when the Field Registry already determines it unambiguously.

Support separate schemas for the logical data and its physical layout.

## 7.4. Object and Reference Registry

The reference system must work without native memory pointers.

References may be resolved using any of the following.

- Object ID.
- Section ID + Object ID.
- Page ID + Slot ID.
- Content hash.
- Relative offset.
- External resource identity.

A physical offset and a logical Object ID serve distinct purposes.

Logical references must remain valid when objects move.

Handle dangling references, invalid references, duplicate object IDs, and cyclic references as distinct cases.

---

# 8. StandardDDM root modes
StandardDDM must support roots beyond key-value records.

Support all three root modes described below.

## 8.1. Field root

The root consists entirely of fields.

```text
ROOT_MODE = FIELD

BODY:
    FIELD_COUNT

    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
```

Read TYPE from the header.

## 8.2. List root

The root may itself be a list.

```text
ROOT_MODE = LIST

BODY:
    LIST_DESCRIPTOR
    LIST_PAYLOAD
```

A list may be heterogeneous or homogeneous.

Heterogeneous list:

```text
TYPE | LENGTH | VALUE
TYPE | LENGTH | VALUE
TYPE | LENGTH | VALUE
```

Homogeneous variable-width list:

```text
COMMON_TYPE
COUNT

LENGTH | VALUE
LENGTH | VALUE
LENGTH | VALUE
```

Homogeneous fixed-width list:

```text
COMMON_TYPE
COMMON_WIDTH
COUNT

VALUE
VALUE
VALUE
```

Elements must omit any TYPE and LENGTH already supplied by the shared descriptor.

## 8.3. Mixed root

The root must be able to contain both fields and list content.

```text
ROOT_MODE = MIXED

FIELD_SECTION
LIST_SECTION
```

Each section must provide its own count, length, and required descriptor information.

Consider a separate ordered mixed layout when the relative order of fields and list items is meaningful.

An ordered mixed layout must define exactly how to distinguish a field from a list item.

The decoder must be able to parse input unambiguously.

## 8.4. Nested containers

DDM must support nested structures such as the following.

```text
RECORD
    LIST
        UINT
        STRING
        LIST
            BOOL
            MAP
            TUPLE
        RECORD
            REFERENCE
```

Each nested container must define its boundaries and supply the required type context.

A field in a RECORD may obtain its TYPE from the registry.

An element in a LIST may obtain its TYPE from a common element descriptor or from per-item metadata in a heterogeneous list.

Within a MAP, keys and values may each independently be homogeneous or heterogeneous in type.

A TUPLE may omit repeated TYPE information when the schema determines the type at each position.

---

# 9. Complete StandardDDM binary example
Consider the following binary example as a baseline test vector.

Logical data

```text
name  = "Ali"
age   = 20
scope = "read"
```

Registry:

```text
01 = name,  STRING
02 = age,   UINT
03 = scope, STRING
```

This example uses the following settings.

```text
ID_WIDTH = 1
TYPE_WIDTH = 1
LENGTH_WIDTH = 2
REF_WIDTH = 1
OFFSET_WIDTH = 2
BYTE_ORDER = LITTLE_ENDIAN
```

Minimal registry entry layout

```text
FIELD_ID | TYPE_ID | NAME_LENGTH | NAME_BYTES
```

Registry binary:

```text
03 00

01 05 04 00 6E 61 6D 65
02 03 03 00 61 67 65
03 05 05 00 73 63 6F 70 65
```

The registry occupies 26 bytes including the entry count.

Including the example's 16-byte bootstrap header, the header size is

```text
16 + 26 = 42 bytes
```

Header length:

```text
2A 00
```

Body:

```text
03 00

01 03 00 41 6C 69
02 01 00 14
03 04 00 72 65 61 64
```

All fields omit TYPE in the body.

The body occupies 19 bytes.

The complete minimal example file occupies

```text
42 + 19 = 61 bytes
```

Complete example

```text
44 44 4D 00 01 00 01 00
01 01 02 01 02 00 2A 00

03 00

01 05 04 00 6E 61 6D 65
02 03 03 00 61 67 65
03 05 05 00 73 63 6F 70 65

03 00

01 03 00 41 6C 69
02 01 00 14
03 04 00 72 65 61 64
```

This example applies to the selected minimal header and registry grammar.

Regenerate the test vectors if the final specification changes the header framing.

---

# 10. List encodings in detail
The logical LIST type must have a single Type ID.

The following physical list layouts must all use that same LIST Type ID.

```text
HETEROGENEOUS
HOMOGENEOUS_VARIABLE
HOMOGENEOUS_FIXED
HOMOGENEOUS_OFFSET
HOMOGENEOUS_BLOCK_ADAPTIVE
SCHEMA_RECORD_SEQUENCE
```

These modes are LIST layout or encoding metadata.

## 10.1. Heterogeneous list

Logical data

```text
[UINT(255), STRING("Ali"), INT(-129)]
```

Item payload:

```text
03 01 00 FF
05 03 00 41 6C 69
02 02 00 7F FF
```

TYPE is necessary because each item may have a different type.

The container descriptor must supply the item count and indicate heterogeneous mode.

## 10.2. Homogeneous variable-width list

Logical data

```text
[255, 256, 65536]
```

Descriptor:

```text
ELEMENT_TYPE = UINT
MODE = HOMOGENEOUS_VARIABLE
COUNT = 3
```

Payload:

```text
01 00 FF
02 00 00 01
03 00 00 00 01
```

Elements omit TYPE because they share the same type.

## 10.3. Homogeneous fixed-width list

Descriptor:

```text
ELEMENT_TYPE = UINT
ELEMENT_WIDTH = 3
COUNT = 3
```

Payload:

```text
FF 00 00
00 01 00
00 00 01
```

Each item omits both TYPE and LENGTH.

## 10.4. Homogeneous offset list

Logical data

```text
["Ali", "YoungLion", "Çağ"]
```

Descriptor:

```text
ELEMENT_TYPE = STRING
COUNT = 3
OFFSET_WIDTH = 2
```

Offset table:

```text
00 00
03 00
0C 00
11 00
```

Payload:

```text
41 6C 69
59 6F 75 6E 67 4C 69 6F 6E
C3 87 61 C4 9F
```

Compute the LENGTH of an element as follows.

```text
OFFSET[i + 1] - OFFSET[i]
```

The offset table must contain N+1 entries.

Two equal consecutive offsets can represent an empty STRING.

NULL requires a separate validity bitmap.

## 10.5. MAP and TUPLE optimizations

A MAP descriptor must be able to specify the following properties independently.

```text
KEY_TYPE_MODE
COMMON_KEY_TYPE
KEY_WIDTH_POLICY

VALUE_TYPE_MODE
COMMON_VALUE_TYPE
VALUE_WIDTH_POLICY
```

For example, if all keys are STRING and all values are UINT, TYPE can be omitted from individual entries.

The type at each TUPLE position can be predetermined.

```text
Position 0: STRING
Position 1: UINT, WIDTH = 3
Position 2: BOOL
```

In this case, individual elements omit TYPE.

The specification must define equality, hashing, and uniqueness rules for SET.

---

# 11. DDM Schema System
The schema system must define data types and physical storage rules independently.

Example schema

```yaml
schema_id: 1
version: 1

fields:
  - id: 1
    name: user_id
    type: UINT
    encoding: FIXED_WIDTH
    byte_length: 3
    width_policy: GROW

  - id: 2
    name: age
    type: UINT
    encoding: FIXED_WIDTH
    byte_length: 1

  - id: 3
    name: name
    type: STRING
    encoding: INLINE_LENGTH
    length_width: 2

  - id: 4
    name: balance
    type: INT
    encoding: VARIABLE_WIDTH
```

The schema system must support the following features.

- Required fields.
- Optional fields.
- Nullable fields.
- Default values.
- Logical type constraints.
- Minimum and maximum values.
- Minimum and maximum encoded lengths.
- Fixed-width policy.
- Variable-width policy.
- Dynamic growth policy.
- Custom constraints.
- Nested schemas.
- Union types.
- Schema inheritance when needed.
- Field aliases.
- Field addition.
- Field removal.
- Field renaming.
- Schema migration.
- Schema versioning.
- Backward compatibility.
- Forward compatibility.
- Physical layout migration.

Preserve field IDs across schema migrations wherever possible.

Immediately reusing a deleted field's ID for a different logical field is hazardous. Define ID reuse rules explicitly.

## 11.1. Logical schema and physical schema

Example

```text
Logical:
    id = UINT
    name = STRING

Physical Layout Version 1:
    id WIDTH = 2
    name INLINE_LENGTH

Physical Layout Version 2:
    id WIDTH = 3
    name OFFSET_TABLE
```

The physical layout may evolve while the logical schema stays the same.

A physical optimization must therefore be possible without incrementing the logical schema version.

## 11.2. Width overflow policy

Support the following policies.

```text
STRICT
VALUE_GROW
BLOCK_GROW
SCHEMA_GROW
OVERFLOW_REF
RELOCATE
NEW_SEGMENT
```

When a value exceeds the current width, both decoder and writer must prevent silent truncation.

For example, writing 16,777,216 to a 3-byte UINT field requires 4 bytes.

The policy determines which action to take.

- Reject the operation with an explicit error.
- Create a new physical schema.
- Create a new block.
- Relocate the record.
- Use overflow storage.
- Convert the field to a variable-width encoding.

Older records must remain readable using their own layout metadata.

---

# 12. Variable-length data storage
Develop reusable encoding methods for STRING, BYTES, dynamic INT and UINT, nested RECORD, LIST, and other variable-length values.

## 12.1. Inline Length

```text
LENGTH | VALUE
```

Omit TYPE when the context already determines it.

This layout is simple.

Without an offset index, random access may require scanning preceding records.

## 12.2. Offset Table

```text
OFFSET[0]
OFFSET[1]
...
OFFSET[N]

VALUE_PAYLOAD
```

The length of a VALUE is the difference between its two bounding offsets.

Offsets must be nondecreasing and stay within the payload boundaries.

## 12.3. Width Table

```text
WIDTH[0]
WIDTH[1]
...
WIDTH[N-1]

VALUE_PAYLOAD
```

Store the lengths separately from the payload.

A prefix sum, checkpoint, or auxiliary offset index can support random access.

## 12.4. Fixed Capacity

```text
ACTUAL_LENGTH
RESERVED_CAPACITY_BYTES
```

Example

```text
Capacity = 8
Actual length = 3
Value = Ali
```

Binary:

```text
03 00 | 41 6C 69 00 00 00 00 00
```

Distinguish padding from actual data.

## 12.5. Dictionary Encoding

Store each distinct repeated value only once in the dictionary.

```text
00 -> admin
01 -> user
02 -> moderator
```

Payload:

```text
00 01 01 02 01 00 01 01
```

The context can determine the TYPE and LENGTH of a dictionary entry.

The dictionary index width is independent of the data's Type ID.

## 12.6. Overflow Reference

Values that exceed a given capacity may reside in a separate overflow block.

The inline descriptor must explicitly distinguish an inline VALUE from a reference to an external block.

```text
MODE_INLINE
MODE_OVERFLOW_REF
```

Overflow storage is especially important for RowPageDDM, KeyValueDDM, and DDM DB.

## 12.7. Chunked Value

A large VALUE can use the following structure.

```text
TOTAL_LOGICAL_LENGTH
CHUNK_COUNT
CHUNK_DIRECTORY
CHUNK_PAYLOADS
```

Each chunk must allow independent access and, when required, independent compression.

## 12.8. Small Value Optimization

Small values may fit directly in a descriptor, avoiding a separate allocation or external block.

Specify the inline capacity and the actual LENGTH explicitly.

---

# 13. DDM Encoding Registry
Encoding IDs and Type IDs must remain distinct.

Evaluate the following methods and develop a reusable encoding library.

| Encoding | Purpose |
|---|---|
| RAW | Basic binary representation |
| FIXED_WIDTH | Fixed element width |
| VARIABLE_WIDTH | Dynamic element width |
| INLINE_LENGTH | LENGTH immediately before the VALUE |
| OFFSET_TABLE | Table of offsets |
| WIDTH_TABLE | Table of lengths |
| DICTIONARY | Repeated values |
| RLE | Run-length encoding |
| DELTA | Differences between values |
| DELTA_OF_DELTA | Differences between successive differences |
| BITPACK | Bit-level encoding |
| BITMAP | Presence and validity |
| SPARSE | Sparse data |
| PREFIX | Shared prefix |
| FRONT_CODING | Optimization for sorted strings |
| ZIGZAG | Signed integer transformation |
| VARINT | Variable-length numeric encoding |
| BLOCK_ADAPTIVE | Block-specific width |
| FIXED_CAPACITY | Slot with room for growth |
| OVERFLOW_REF | External value reference |
| CHUNKED | Chunk-based storage |
| SMALL_INLINE | Inline small value |
| TILED | Tile-based storage |
| FRAME_OF_REFERENCE | Common numeric base |
| CANONICAL | Deterministic representation |

These methods include encodings, layout strategies, metadata techniques, and transformations.

Classify each method appropriately in the final registry.

Encodings may be combined.

Example

```text
UINT
    -> FRAME_OF_REFERENCE
    -> BITPACK
    -> COMPRESSION
```

Another possible combination uses STRING.

```text
STRING
    -> DICTIONARY
    -> RLE
    -> COMPRESSION
```

The decoding order must be precise and verifiable.

Global Encoding IDs and profile-local encoding IDs must be free of collisions.

---

# 15. StandardDDM
StandardDDM is the general-purpose DDM architecture designed for maximum flexibility.

Its basic binary field layout follows.

```text
HEADER:
    Field Registry
    Type Registry, if needed
    Root descriptor

BODY:
    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
```

Omit TYPE from the body if the Field Registry determines it.

For a dynamic or union field, store a runtime type discriminator only if necessary.

Example

```text
Field 01 = name, STRING

01 03 00 41 6C 69
```

```text
Field 02 = age, UINT

02 01 00 14
```

The width of a VALUE in StandardDDM may vary by record.

When a new field definition is needed, update the registry or create a registry extension segment.

StandardDDM must support the following.

- Heterogeneous records.
- Nested records.
- Homogeneous lists.
- Heterogeneous lists.
- Maps.
- Sets.
- Tuples.
- Custom types.
- References.
- Optional schema validation.
- Unknown optional field preservation.
- Field lookup.
- Streaming decode.
- Optional index.

StandardDDM can support mutations without guaranteeing an in-place update for every operation.

Options include rewriting the file, appending a segment, or relocating data.

---

# 16. SchemaDDM
SchemaDDM stores recurring data structures using a shared schema.

Example

```text
Schema 01:
    Field 01: UINT, WIDTH = 3
    Field 02: UINT, WIDTH = 1
    Field 03: STRING, INLINE_LENGTH
```

Record:

```text
00 01 00 | 14 | 03 00 | 41 6C 69
```

The record decodes to

```text
Field 01 = 256
Field 02 = 20
Field 03 = Ali
```

Individual records omit the Field ID and TYPE.

Fixed fields also omit LENGTH because the schema supplies it.

Variable fields may use INLINE_LENGTH, OFFSET_TABLE, FIXED_CAPACITY, or OVERFLOW_REF.

SchemaDDM must support different record layouts.

- Fixed-width record.
- Variable-width record.
- Fixed prefix + variable tail.
- Offset-indexed record.
- Nullable record.
- Sparse optional record.
- Hybrid dynamic fields.
- Versioned record.

In particular, evaluate a layout with a fixed prefix and a variable tail.

Example

```text
RECORD HEADER
FIXED FIELDS
VARIABLE FIELD DIRECTORY
VARIABLE DATA
```

Readers can access fixed fields directly by offset.

Readers can locate variable fields through the directory.

---

# 17. PackedDDM
PackedDDM aims to maximize binary density and minimize repeated metadata.

## 17.1. Fixed-width sequence

```text
ELEMENT_TYPE = UINT
ELEMENT_WIDTH = 3
COUNT = 4
```

Payload:

```text
0A 00 00
14 00 00
00 01 00
00 00 01
```

The shared descriptor supplies TYPE and LENGTH for every element.

Random access:

```text
offset = payload_start + index * element_width
```

## 17.2. Variable-width sequence

```text
ELEMENT_TYPE = UINT
COUNT = 4
```

Payload:

```text
01 00 0A
01 00 14
02 00 00 01
03 00 00 00 01
```

## 17.3. Block-adaptive sequence

Divide a collection into multiple blocks.

```text
BLOCK 0:
    TYPE = UINT
    WIDTH = 1
    COUNT = 1000

BLOCK 1:
    TYPE = UINT
    WIDTH = 2
    COUNT = 1000

BLOCK 2:
    TYPE = UINT
    WIDTH = 3
    COUNT = 1000
```

If collection-wide metadata supplies TYPE, omit it from the individual blocks.

One large VALUE must never force the entire collection to adopt a wider representation.

## 17.4. FixedRecordArray

Records with the same fixed-width schema must be storable as one contiguous binary array.

```text
RECORD_WIDTH = 12
RECORD_COUNT = N

RECORD_0
RECORD_1
RECORD_2
...
```

Schema offsets give access to the fields within a record.

Investigate PackedDDM optimizations for SIMD, cache locality, sequential scanning, and memory mapping.

Develop safe decoding algorithms for non-native widths such as 3 or 5 bytes.

---

# 26. ImmutableDDM
ImmutableDDM must provide immutable data blocks and a snapshot architecture.

Updating a VALUE leaves its previous value intact.

```text
ROOT VERSION 1
    REF A
    REF B

ROOT VERSION 2
    REF C
    REF B
```

Both versions may share the unchanged block B.

ImmutableDDM may support:

```text
COPY_ON_WRITE
CONTENT_ADDRESSING
MERKLE_TREE
SNAPSHOTS
DEDUPLICATION
VERSIONED_ROOTS
```

Canonical encoding is particularly important here.

The same logical UINT value may have different physical widths.

When calculating a logical content hash, normalize these encodings to the same canonical representation.

Distinguish the hash of the physical bytes from the logical content hash.

Explicitly specify the cryptographic hash algorithm ID and the digest length.

A hash alone provides neither a digital signature nor proof of authenticity.

Garbage collection must preserve active snapshots and references.

---

# 27. DeltaDDM
DeltaDDM must store only data that has changed.

Example:

```text
BASE:
    health = 100
    gold = 255
    name = Ali

DELTA:
    gold = 256
    name = YoungLion
```

Patch operations:

```text
SET
REMOVE
INSERT
REPLACE
ADD
SUBTRACT
MERGE
MOVE
```

When the Field Registry provides TYPE, omit it from the SET operation.

Example:

```text
01 02 02 00 00 01
01 03 09 00 59 6F 75 6E 67 4C 69 6F 6E
```

Entry:

```text
OPERATION | FIELD_ID | LENGTH | VALUE
```

DeltaDDM must distinguish the following cases:

```text
SET NULL
REMOVE FIELD
UNCHANGED
SET EMPTY
```

When applying a patch, verify the base identity or base hash.

Never apply a delta to the wrong base.

Implement delta chain limits, snapshot generation, conflict detection, and atomic patch application.

---

# 28. LazyDDM
Design LazyDDM to load data on demand.

Distinguish the following concepts:

```text
LAZY_STORAGE
LAZY_COMPUTATION
```

Lazy storage reads an existing VALUE from disk when needed.

Lazy computation evaluates a function or expression to produce a VALUE when needed.

Example descriptor:

```text
FIELD_ID
MODE
LOCATION or FUNCTION_REFERENCE
```

Mode:

```text
INLINE
OFFSET_AND_LENGTH
OBJECT_REFERENCE
COMPUTED_FUNCTION_REFERENCE
CHUNKED_REFERENCE
```

When the registry provides the field type, omit TYPE from the descriptor.

The following profiles must support lazy loading:

```text
StandardDDM
SchemaDDM
ColumnarDDM
PackedDDM
GraphDDM
BlobDDM
ContainerDDM
```

Opening a LazyDDM file must be possible without loading every VALUE into RAM.

Implement memory budgeting, cache eviction, prefetching, and dependency-aware cache invalidation.

Executing computed fields requires explicit permission.

---

# 29. MappedDDM
MappedDDM represents binary layouts suitable for memory-mapped file access.

Never store native memory pointers in the file.

Use the following fields instead:

```text
RELATIVE_OFFSET
LENGTH
ALIGNMENT
```

Memory mapping must be compatible with the following physical layouts:

- Fixed-width sequences.
- FixedRecordArray.
- Column blocks.
- Offset-indexed STRING.
- Tensor blocks.
- Immutable objects.
- Read-only pages.

Never cast non-native widths, such as a three-byte integer, directly to a native integer pointer.

Distinguish zero-copy byte access from zero-copy native typed access.

Define:

- Mapping lifetime.
- Read-only and writable mappings.
- File truncation behavior.
- Page alignment.
- Endianness conversion.
- Safe bounds.
- Concurrent file modification.
- Reference invalidation.
- Platform abstraction.
- Buffer ownership.

Direct typed access may be unavailable for compressed or encrypted blocks.

It must be possible to combine memory mapping as an access policy with other DDM profiles.

---

# 30. BlobDDM
Optimize BlobDDM for large BYTES, STRING, or encoded resource payloads.

Architecture:

```text
BLOB_DESCRIPTOR
CHUNK_DIRECTORY
CHUNK_PAYLOADS
```

Blob descriptor:

```text
LOGICAL_TYPE
TOTAL_LOGICAL_LENGTH
CHUNK_COUNT
CHUNK_SIZE_POLICY
CODEC
CONTENT_METADATA
```

Example of an eight-byte blob:

```text
DE AD BE EF AA BB CC DD
```

Chunk directory:

```text
00 00 | 03 00
03 00 | 03 00
06 00 | 02 00
```

Payload:

```text
DE AD BE
EF AA BB
CC DD
```

Each chunk may carry:

```text
OFFSET
STORED_LENGTH
LOGICAL_LENGTH
OPTIONAL_CHECKSUM
CODEC_REFERENCE
```

Distinguish the stored length from the logical length.

Evaluate the following features for BlobDDM:

- Streaming read.
- Streaming write.
- Partial read.
- Random access.
- Independent chunk compression.
- Optional authenticated encryption.
- Content hashing.
- Deduplication.
- External resource reference.
- Large file support.

---

# 34. ContainerDDM
ContainerDDM must combine all DDM architectures within a single file.

```text
UNIVERSAL HEADER
SECTION DIRECTORY
REGISTRIES

SECTION 01 -> StandardDDM
SECTION 02 -> SchemaDDM
SECTION 03 -> PackedDDM
SECTION 04 -> ColumnarDDM
SECTION 05 -> BlobDDM
SECTION 06 -> IndexDDM
SECTION 07 -> GraphDDM
SECTION 08 -> JournalDDM
```

A section descriptor may include:

```text
SECTION_ID
PROFILE_ID
PROFILE_VERSION
FLAGS
OFFSET
STORED_LENGTH
LOGICAL_LENGTH
WIDTH_CONFIGURATION
ENCODING_REFERENCE
CODEC_REFERENCE
REGISTRY_REFERENCE
CHECKSUM
```

Small sections must be able to use a minimal descriptor.

Simplified example with two sections:

```text
SECTION_COUNT:
02 00

DIRECTORY:
01 01 0E 00 06 00
02 03 14 00 08 00
```

Section 01 StandardDDM payload:

```text
01 00
01 01 00 14
```

The payload occupies 6 bytes. The registry identifies field 01 as UINT.

Section 02 PackedDDM payload:

```text
03
01 00
03 00
01 02 03
```

The payload occupies 8 bytes.

Directory offsets are relative to the start of the container payload.

Total size of the container payload:

```text
2 + 12 + 6 + 8 = 28 bytes
```

ContainerDDM must support:

- Independent section access.
- Section-local width configuration.
- Section-local registries.
- Shared registries.
- Cross-section references.
- Section replacement.
- Section append.
- Section compression.
- Section encryption.
- Section checksum.
- Nested containers within safe limits.
- Unknown optional section skipping.
- Required section validation.
- Lazy access.
- Streaming.
- Directory placement at the front or in the footer.
- Crash-safe root publication.

Cross-section references must remain valid after section relocation.

---

# 36. Managing metadata and VALUE overflow
DDM has two distinct growth problems.

## 36.1. VALUE width overflow

Example:

```text
UINT WIDTH = 1
VALUE = 255

ADD 1

REQUIRED WIDTH = 2
VALUE = 256
```

The profile and width policy must determine how to handle the overflow.

## 36.2. Metadata width overflow

Example:

```text
LENGTH_WIDTH = 1
Maximum representable length = 255
```

A one-byte LENGTH_WIDTH cannot represent the length of a 256-byte STRING.

In this case, consider:

- Header migration.
- Section-specific width override.
- New segment.
- Chunking.
- Explicit alternative metadata encoding.

Never silently change the width in the global header.

Existing binary data must remain readable using its original width.

## 36.3. Arithmetic safety

Avoid the following unsafe check in the decoder:

```cpp
if (offset + length > file_size) {
    return ERROR;
}
```

After verifying host type conversions, use subtraction-based bounds checks or checked arithmetic instead.

```cpp
if (offset > file_size ||
    length > file_size - offset) {
    return ERROR;
}
```

Check all of the following operations:

```text
OFFSET + LENGTH
COUNT * WIDTH
HEADER_SIZE + BODY_SIZE
INDEX * STRIDE
SHAPE PRODUCT
ALLOCATION SIZE
DECOMPRESSION SIZE
```

The format may support arbitrary-precision values without requiring a decoder to allocate unlimited RAM.

Treat resource limits and format capacity as separate concepts.

---

# 39. DDM Compression, Encryption, and Integrity
Compression, encryption, and integrity operations must be independent of the logical Type ID.

Example:

```text
TYPE = STRING
ENCODING = DICTIONARY
COMPRESSION = ZSTD
ENCRYPTION = NONE
```

Create a codec registry.

Evaluate suitable compression algorithms:

```text
NONE
LZ4
ZSTD
DEFLATE
```

These algorithms need not all be mandatory runtime dependencies.

The basic DDM Core must work without compression.

Each compressed block must carry:

```text
STORED_LENGTH
LOGICAL_LENGTH
COMPRESSION_CODEC
CODEC_PARAMETERS
```

Encrypted blocks must use authenticated encryption.

Key management must have security policies independent of the file format.

Ensure nonce uniqueness and verify authentication tags.

Distinguish checksums from cryptographic authentication.

Possible integrity mechanisms include:

```text
CRC32C
Cryptographic hash
Authenticated encryption
Digital signature
Merkle root
```

A checksum can detect corruption. It cannot guarantee authenticity against an attacker.

---

# 40. Canonical Encoding
DDM must be able to map the same logical VALUE to a deterministic representation.

Canonical encoding is used for:

```text
Content hash
Deduplication
Unique index
Digital signature
Deterministic serialization
Cross-platform equality
```

Canonical rules:

- Minimal integer representation.
- Signed integer sign-extension policy.
- Deterministic field order in order-insensitive records.
- Map key ordering.
- Set element ordering.
- NaN canonicalization policy.
- Signed zero policy.
- DECIMAL trailing-zero policy.
- String normalization policy.
- Registry identity.
- Custom type identity.

Canonical hashing of cyclic graphs containing references requires a separate design.

Do not assume an ordinary recursive hash can safely hash every graph.

Keep the canonical logical hash separate from the physical binary hash.

---

# 41. DDM Optimizer
The DDM Optimizer must be able to choose the profile, encoding, and physical width appropriate to the data's intended use.

Properties to analyze:

```text
Dataset size
Field count
Schema stability
Type distribution
Integer magnitude distribution
String repetition
String length distribution
Null density
Default density
Read/write ratio
Random access requirement
Sequential scan requirement
Available memory
Disk characteristics
Mutation frequency
Reference density
Compression potential
```

Optimization targets:

```text
MINIMUM_SIZE
MAXIMUM_READ_SPEED
MAXIMUM_WRITE_SPEED
LOW_MEMORY
LOW_LATENCY
FAST_RANDOM_ACCESS
FAST_SEQUENTIAL_SCAN
BALANCED
```

The optimizer must vary its profile recommendations according to the data.

Example:

```text
Repeated structured records:
    SchemaDDM

Large analytical dataset:
    ColumnarDDM

Write-heavy key-value data:
    SortedRunDDM

Large homogeneous numbers:
    PackedDDM

Mostly empty values:
    SparseDDM

Large binary payload:
    BlobDDM
```

A deterministic option must make the optimizer's choice reproducible.

The optimizer report must include:

```text
Selected profile
Selected encoding
Estimated physical size
Metadata cost
Expected access characteristics
Compatibility restrictions
Conversion warnings
```

The optimizer must avoid lossy conversions by default.

If a conversion to a profile is impossible, return an explicit error or use a lossy conversion explicitly selected by the user.

---

# 42. DDM Analyzer, Validator, and Converter
Develop independent tools for DDM.

The analyzer must be able to display:

```text
File header
Format version
Profile
Root mode
Registry contents
Section list
Physical offsets
Logical values
Metadata size
Payload size
Compression ratio
Type distribution
Schema distribution
Reference graph
```

The validator must perform the following checks:

```text
Magic validation
Version validation
Header validation
Width validation
Registry validation
Section bounds
Field consistency
Type validation
Length validation
Schema validation
Reference validation
Checksum validation
Encoding validation
Resource limits
```

The converter must consider the following conversions:

```text
Standard -> Schema
Schema -> Packed
RowPage -> Columnar
Columnar -> Standard
Packed -> Sparse
Sparse -> Packed
Graph -> Reference-preserving standard representation
Container -> Individual sections
```

Each conversion may apply to only a subset of datasets.

Validate conversions for logical type preservation, references, NULL/MISSING, collection ordering, and custom types.

---

# 60. Security and safe binary parsing
The DDM parser must be able to open untrusted files.

Provide safeguards against the following risks.

```text
Integer overflow
Buffer overflow
Out-of-bounds read
Out-of-bounds write
Use-after-free
Malformed header
Invalid widths
Corrupt lengths
Invalid offsets
Overlapping sections
Invalid UTF-8
Invalid type IDs
Duplicate registry IDs
Recursive nesting attacks
Cyclic reference attacks
Decompression bombs
Excessive allocation
Hash collision denial of service
Malformed bytecode
Untrusted function execution
```

Every parser must check lengths and resource limits before allocating memory.

Cycles are valid in a reference graph. Traversal and materialization algorithms must handle them safely.

The following default limits must be configurable.

```text
Maximum file size
Maximum logical value length
Maximum allocation
Maximum nesting depth
Maximum registry entries
Maximum decoded elements
Maximum decompression ratio
Maximum runtime instructions
Maximum function recursion
```

Return a clear, structured error when a limit is exceeded.

---

# 61. Error model
DDM must use a structured error system.

Example categories

```text
INVALID_MAGIC
UNSUPPORTED_VERSION
UNSUPPORTED_PROFILE
UNSUPPORTED_ENCODING
INVALID_HEADER
INVALID_WIDTH
INVALID_LENGTH
TRUNCATED_INPUT
INVALID_OFFSET
TYPE_MISMATCH
SCHEMA_VIOLATION
WIDTH_OVERFLOW
REFERENCE_ERROR
CHECKSUM_MISMATCH
RESOURCE_LIMIT
UNSUPPORTED_FEATURE
EXECUTION_DENIED
TRANSACTION_CONFLICT
DATABASE_CORRUPTION
```

Where possible, error metadata must include the following information.

```text
Error code
File offset
Section ID
Field ID
Schema ID
Expected value
Actual value
Context
```

Malformed data must never cause undefined behavior.

Distinguish parser errors, recoverable database errors, and fatal corruption errors.

---

# 65. CLI tools
Create a standalone CLI for inspecting DDM files.

Example commands

```bash
ddm inspect file.ddm

ddm validate file.ddm

ddm dump file.ddm --hex

ddm dump file.ddm --logical

ddm info file.ddm --sections

ddm analyze file.ddm

ddm optimize input.ddm output.ddm

ddm convert input.ddm output.ddm --profile columnar

ddm extract container.ddm --section 03

ddm benchmark
```

Database CLI

```bash
ddmdb create database.ddmdb

ddmdb inspect database.ddmdb

ddmdb query database.ddmdb

ddmdb verify database.ddmdb

ddmdb recover database.ddmdb

ddmdb backup database.ddmdb backup.ddm
```

These commands are proposals.

The CLI must support stable exit codes, machine-readable output, and a verbose diagnostic mode.

---
