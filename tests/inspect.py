# SPDX-License-Identifier: LGPL-3.0-only

"""Exercise the installed command with the independent STD-FIELD-001 vector."""
from pathlib import Path
import hashlib
import json
import subprocess
import sys
import tempfile


def independent_catalog():
    # 13.3.4.2 and 13.3.5.1. Literal container from ddm-conformance fixtures/schema-catalog.md.
    return bytes.fromhex("""
        44 44 4D 00 01 01 14 00 01 01 01 01 01 00 11 00
        00 02 01 01 01 1C 70 02 02 01 8C 19 44 44 4D 00
        01 01 01 00 01 01 01 01 01 00 47 00 04 01 03 06
        73 63 68 65 6D 61 02 03 0F 73 63 68 65 6D 61 5F
        72 65 76 69 73 69 6F 6E 03 03 06 6C 61 79 6F 75
        74 04 03 0F 6C 61 79 6F 75 74 5F 72 65 76 69 73
        69 6F 6E 04 01 08 17 00 00 00 00 00 00 00 02 08
        04 00 00 00 00 00 00 00 03 08 08 00 00 00 00 00
        00 00 04 08 01 00 00 00 00 00 00 00 44 44 4D 00
        01 01 02 00 01 01 01 01 01 01 11 00 00 05 00 17
        04 01 01 03 01
    """)


def custom_registry():
    # First ddm-conformance type-registry.md vector.
    return bytes.fromhex("""
        44 44 4D 00 01 01 01 00 01 02 01 01 01 00 62 00
        01 01 2C 01 01 63 02 00 01 45 00 00 00 01 10 11
        12 13 14 15 16 17 18 19 1A 1B 1C 1D 1E 1F 07 00
        00 00 00 00 00 00 01 00 2C 01 00 01 02 03 04 05
        06 07 08 09 0A 0B 0C 0D 0E 0F 03 00 00 00 00 00
        00 00 03 08 05 6F 72 67 2E 74 65 73 74 43 6F 75
        6E 74 01 01 02 2A 00
    """)


def check_stream_ranges(run, root):
    # 10.2.8.2. Construct the mode 11 directory independently of Core.
    # Eight-byte widths as in snapshot-delta.md, streaming vector.
    base, revised = root / "base.ddm", root / "target.ddm"
    delta, restored = root / "delta.ddm", root / "output.ddm"
    header = bytes.fromhex("44 44 4D 00 01 00 01 00 01 01 01 01 01 00 15 00 01 01 06 01 61 01 01")
    data = bytes(range(200))
    old = header + b"\xc8" + data
    base.write_bytes(old)

    def word(n):
        return n.to_bytes(8, "little")

    def exercise(payload, edits):
        new = header + bytes([len(payload)]) + payload
        revised.write_bytes(new)
        result = run("delta-create", base, revised, delta, "--stream")
        if not json.loads(run("providers").stdout)["openssl"]:
            assert result.returncode == 1 and "provider_unavailable" in result.stderr, result
            assert not delta.exists()
            return
        assert result.returncode == 0, result
        expected = (bytes.fromhex("44 44 4D 00 01 01 0D 00 01 01 08 01 08 01 18 00")
                    + word(0) + b"\x0b" + word(len(edits)) + word(len(old)) + word(len(new))
                    + hashlib.sha256(old).digest() + hashlib.sha256(new).digest())
        for start, remove, insert in edits:
            expected += word(start) + word(remove) + word(len(insert)) + insert
        assert delta.read_bytes() == expected
        assert "destination_exists" in run("delta-create", base, revised, delta, "--stream").stderr
        assert delta.read_bytes() == expected
        wrong = run("delta-apply", revised, delta, restored)
        assert wrong.returncode == 1 and not restored.exists(), wrong
        assert run("delta-apply", base, delta, restored).returncode == 0
        assert restored.read_bytes() == new and base.read_bytes() == old and revised.read_bytes() == new
        restored.unlink()
        delta.unlink()

    exercise(data[:40] + b"\xff\x00\xfe" + data[40:120] + data[123:],
             [(64, 0, b"\xff\x00\xfe"), (144, 3, b"")])
    exercise(data[:40] + b"XYZ" + data[40:150] + b"!" + data[151:],
             [(23, 1, b"\xcb"), (64, 0, b"XYZ"), (174, 1, b"!")])


def check_blob_splice(run, root):
    # 13.3.5.2. Independent 1.1 mode 10 pair and file edits from blob-chunks.md.
    header = bytes.fromhex("44 44 4D 00 01 01 10 00 01 01 01 01 01 01 11 00 00 0A")
    raw = bytes.fromhex("00 09 09 83 92 06 E3") + b"123456789"
    pair = header + bytes([2]) + raw * 2
    source, payload, output = root / "in.ddm", root / "data.bin", root / "new.ddm"
    source.write_bytes(pair)
    payload.write_bytes(b"XYZ")
    result = run("blob-splice", source, "--bytes", 7, 5, "--insert", payload,
                 "--output", output, "--chunk-bytes", 9)
    assert result.returncode == 0 and not result.stderr, result
    assert json.loads(result.stdout) == {
        "operation": "blob-splice", "published": True, "unit": "bytes",
        "first": 7, "removed": 5, "inserted_bytes": 3,
    }
    assert run("blob-range", output, 0, 16).stdout == (
        "BYTES 16 bytes 31 32 33 34 35 36 37 58 59 5a 34 35 36 37 38 39\n")
    extract = subprocess.run([sys.argv[1], "blob-extract", str(output), "0", "16"], capture_output=True)
    assert extract.returncode == 0 and extract.stdout == b"1234567XYZ456789", extract
    assert source.read_bytes() == pair and payload.read_bytes() == b"XYZ"
    # Expected frames use independently calculated little-endian CRC32C.
    xyz = bytes.fromhex("00 03 03 4d fe 51 9b") + b"XYZ"
    assert output.read_bytes() == (
        header + b"\x02" + bytes.fromhex("00 09 09 e7 24 5c 02") + b"1234567XY"
        + bytes.fromhex("00 07 07 5b 31 33 f2") + b"Z456789")
    assert run("validate", output, "--full").returncode == 0
    output.unlink()

    def snapshot():
        return {p.name: p.read_bytes() for p in root.iterdir()}

    def publish(unit, first, remove, expected, *options, delete=False):
        before = snapshot()
        action = ["--delete"] if delete else ["--insert", payload]
        result = run("blob-splice", source, unit, first, remove, *action, "--output", output, *options)
        assert result.returncode == 0 and not result.stderr, result
        assert json.loads(result.stdout) == {
            "operation": "blob-splice", "published": True, "unit": unit[2:],
            "first": first, "removed": remove, "inserted_bytes": 0 if delete else payload.stat().st_size,
        }
        assert snapshot() == {**before, output.name: expected}
        assert run("validate", output, "--full").returncode == 0
        output.unlink()

    def reject(reason, *args):
        before = snapshot()
        result = run("blob-splice", *args)
        assert result.returncode == (2 if reason == "Usage" else 1), result
        assert not result.stdout and reason in result.stderr, result
        assert snapshot() == before, result

    append = (source, "--bytes", 18, 0, "--insert", payload, "--output", output)
    triple = header + b"\x03" + raw * 2 + xyz
    publish("--bytes", 18, 0, triple, "--max-bytes", 61, "--chunk-bytes", 9)
    reject("resource_limit", *append, "--max-bytes", 60)
    reject("resource_limit", source, "--chunks", 0, 2, "--delete", "--output", output, "--max-bytes", 50)
    publish("--bytes", 8, 10, header + bytes.fromhex("01 00 08 08 9a 80 87 60") + b"12345678", delete=True)
    publish("--chunks", 2, 0, triple)
    publish("--chunks", 1, 1, header + b"\x02" + raw + xyz)
    publish("--chunks", 0, 2, header + b"\x00", delete=True)
    payload.write_bytes(b"\x00\xff\n")
    binary = bytes.fromhex("00 02 02 83 24 1c 5c 00 ff 00 01 01 69 7b 9f 39 0a")
    publish("--chunks", 1, 0, header + b"\x04" + raw + binary + raw, "--chunk-bytes", 2)
    payload.write_bytes(b"x" * 254)
    reject("resource_limit", *append, "--chunk-bytes", 1)
    payload.write_bytes(b"")
    reject("invalid_structure", *append)
    with payload.open("wb") as f:
        f.truncate((16 << 20) + 1)
    reject("resource_limit", *append)
    payload.unlink()
    reject("io_error", *append)
    payload.write_bytes(b"XYZ")

    for unit, first, remove in [("--bytes", 19, 0), ("--bytes", 17, 2),
                                ("--chunks", 3, 0), ("--chunks", 1, 2**64 - 1)]:
        reject("invalid_structure", source, unit, first, remove, *append[4:])
    output.write_bytes(b"keep")
    for target in (source, payload, output):
        reject("destination_exists", *append[:-1], target)
    output.unlink()
    reject("io_error", *append[:-1], root / "absent" / "out")
    reject("io_error", *append[:5], root, *append[6:])
    for extra in [("--max-bytes", 0), ("--max-bytes", (64 << 20) + 1),
                  ("--chunk-bytes", 0), ("--chunk-bytes", (16 << 20) + 1),
                  ("--chunk-bytes", 1, "--chunk-bytes", 1), ("--max-bytes",),
                  ("--max-bytes", 51, "--max-bytes", 61), ("--overwrite", 1)]:
        reject("Usage", root / "missing", *append[1:], *extra)
    for args in [(), append[:-2], append[:-1], (*append[:-1], "--delete"),
                 (source, "--chunks", 1, 0, "--delete", "--output", output),
                 (source, "--bytes", 1, 1, "--insert", "", "--output", output),
                 (source, "--unknown", 1, 0, *append[4:])]:
        reject("Usage", *args)
    for invalid in ("-1", "+2", "3x", "", 2**64):
        reject("Usage", source, "--bytes", invalid, 1, *append[4:])
        reject("Usage", source, "--chunks", 0, invalid, *append[4:])

    drop = (source, "--chunks", 1, 1, "--delete", "--output", output)
    source.write_bytes(pair[:-1] + b"\x00")
    reject("integrity_failure", *drop)
    reject("integrity_failure", source, "--bytes", 8, 10, "--delete", "--output", output)
    source.write_bytes(bytes.fromhex((Path(__file__).parent / "fixtures/standard-field.hex").read_text()))
    reject("unsupported_feature", source, "--bytes", 0, 0, *append[4:])
    # ddm-conformance fixtures/blob-authenticated.md, mode 13.
    source.write_bytes(bytes.fromhex("""
        44 44 4D 00 01 01 10 00 01 01 01 01 01 01 11 00
        00 0D 01 00 01 02 03 04 05 06 07 08 09 0A 0B 0C
        0D 0E 0F 09 00 00 00 00 00 00 00 00 05 05 BE 4F
        E9 1A 10 11 12 13 14 15 16 17 18 19 1A 1B 0B 21
        73 93 D3 CC B0 59 EE 0D A6 F2 0C CE 5C 10 E6 93
        77 41 18
    """))
    reject("unsupported_feature", source, "--chunks", 0, 1, "--delete", "--output", output)
    zstd = bytes.fromhex("01 12 09 3B CB 79 0D 28 B5 2F FD 20 09 49 00 00") + b"123456789"
    enabled = json.loads(run("providers").stdout)["zstd"]
    for left, right in [(zstd, raw), (raw, zstd)]:
        source.write_bytes(header + b"\x02" + left + right)
        if enabled:
            publish("--chunks", 1, 1, header + b"\x02" + left + xyz)
        else:
            reject("provider_unavailable", *drop)


def check_map(run, root):
    # 13.3.4.5. Independent StandardDDM 1.1 pair and SET in fixtures/map-set.md.
    sample = bytes.fromhex("""
        44 44 4D 00 01 01 01 00 01 01 01 01 01 00 19 00
        02 01 12 01 6D 02 13 01 73
        02 01 07 01 03 01 01 05 01 41
        02 08 02 03 01 01 03 02 00 01
    """)
    path = root / "pairs.ddm"

    def query(data, *args, source=("--field", 1), exit_code=0, diagnostic=""):
        path.write_bytes(data)
        result = run("map", path, *source, *args)
        assert result.returncode == exit_code, result
        assert list(root.iterdir()) == [path] and path.read_bytes() == data
        if exit_code:
            assert not result.stdout, result
            assert diagnostic in result.stderr if diagnostic else not result.stderr, result
            return None
        assert not result.stderr, result
        return json.loads(result.stdout)

    def item(number, label, payload):
        return dict(type_id=number, type=label, length=len(payload), hex=payload.hex())

    first = dict(index=0, key=item(3, "UINT", b"\x01"))
    pair = dict(first, value=item(5, "STRING", b"A"))
    assert query(sample) == [first]
    assert query(sample, "--at", 0) == pair
    assert query(sample, "--key", "UINT", "0100") == pair
    query(sample, "--key", "INT", "01", exit_code=3)
    query(sample, "--at", 1, exit_code=3)
    query(sample, source=("--field", 3), exit_code=3)
    query(sample, source=("--field", 2), exit_code=1, diagnostic="invalid_structure")

    # STD-VISIT-MAP-PAIR adds a second key. Corrupt the later SET or MAP
    # key to check that neither an early match nor a miss hides duplicates.
    two = sample[:27] + bytes.fromhex("0D 02") + sample[29:35] + bytes.fromhex("03 01 02 05 01 42") + sample[35:]
    second = dict(index=1, key=item(3, "UINT", b"\x02"))
    assert query(two) == [first, second]
    assert query(two, "--key", "UINT", "02") == dict(second, value=item(5, "STRING", b"B"))
    duplicate = two[:27] + bytes.fromhex("0E 02") + two[29:36] + bytes.fromhex("02 01 00") + two[38:]
    for invalid in (duplicate, two[:-2] + b"\x01\x00"):
        for args in ((), ("--at", 0), ("--key", "UINT", "01"), ("--key", "UINT", "ff")):
            query(invalid, *args, exit_code=1, diagnostic="invalid_structure")
    query(sample[:-1], "--at", 0, exit_code=1, diagnostic="truncated_input")

    # Shared-type list roots with two-byte lengths. The keys are deliberately
    # unsorted. Each maps to an empty STRING except NULL, which maps to NULL.
    def size(n):
        return n.to_bytes(2, "little")

    def list_map(entries, profile=1):
        body = bytearray(size(len(entries)))
        for number, _, payload in entries:
            body += bytes([number]) + size(len(payload)) + payload
            body += bytes([5 if number else 0, 0, 0])
        header = bytearray.fromhex("44 44 4D 00 01 01 01 00 01 01 02 01 01 01 12 00 00 00")
        header[6] = profile
        return header + bytes([1, 1, 0, 0x12]) + size(len(body)) + body

    entries = [(6, "BYTES", b"\0\xff"), (1, "BOOL", b"\x01"), (0, "NULL", b""),
               (2, "INT", b"\xff\xff"), (3, "UINT", b"\xff\0"), (8, "TIMESTAMP", b"\xff\xff"),
               (9, "DURATION", b"\xff\xff"), (5, "STRING", b""), (6, "BYTES", b""),
               (5, "STRING", "a\0ç".encode()), (3, "UINT", b"\x01" * 17 + b"\0")]
    expected = [dict(index=i, key=item(*entry)) for i, entry in enumerate(entries)]
    element = ("--element", 0)
    for profile in (1, 3):
        data = list_map(entries, profile)
        assert query(data, source=element) == expected
        for i, (number, label, payload) in enumerate(entries):
            key = payload[:-1] if number in (2, 3, 8, 9) else payload
            value = item(5, "STRING", b"") if number else item(0, "NULL", b"")
            selected = dict(expected[i], value=value)
            assert query(data, "--key", label, key.hex().upper(), source=element) == selected
            assert query(data, "--at", i, source=element) == selected
        query(data, "--key", "STRING", "61", source=element, exit_code=3)
        query(data, source=("--element", 1), exit_code=3)
        query(data, exit_code=1, diagnostic="unsupported_feature")
        assert query(list_map([], profile), source=element) == []
        query(list_map([], profile), "--at", 0, source=element, exit_code=3)

    # Compare past a canonical stream chunk and exercise the exact argument cap.
    large = b"a" * 4095 + b"b"
    data = list_map([(6, "BYTES", b"a" * 4096), (6, "BYTES", large)])
    assert query(data, "--key", "BYTES", large.hex(), source=element)["index"] == 1

    # Keep the independent custom registry and change the root to a MAP
    # with a UINT key and a registered value (local ID 300).
    custom = custom_registry()
    registered = custom[:18] + bytes.fromhex("12 00") + custom[20:98] + bytes.fromhex(
        "01 01 0A 01 03 00 01 01 2C 01 02 2A 00")
    assert query(registered, "--at", 0) == dict(first, value=item(300, "CUSTOM", b"\x2a\x00"))

    for label, payload in (("INT", ""), ("NULL", "00"), ("BOOL", "02")):
        query(sample, "--key", label, payload, exit_code=1, diagnostic="invalid_structure")
    query(sample, "--key", "STRING", "ff", exit_code=1, diagnostic="invalid_utf8")
    query(sample, source=element, exit_code=1, diagnostic="unsupported_feature")
    query(independent_catalog(), exit_code=1, diagnostic="unsupported_feature")

    assert "map FILE (--field ID | --element INDEX) [--at INDEX | --key TYPE HEX]" in run("--help").stdout
    missing = root / "absent.ddm"
    invalid = [(), ("--field",), ("--unknown", 1), ("--element", "-1"), ("--field", 2**64)]
    suffixes = [("--at",), ("--at", "1x"), ("--at", "+1"), ("--at", 2**64), ("--key", "NULL"),
                ("--key", "FLOAT", "00"), ("--key", "UINT", "1"), ("--key", "BYTES", "zz"),
                ("--key", "INT", "-1"), ("--key", "BYTES", "00" * 4097), ("--element", 0)]
    invalid.extend(("--field", 1, *args) for args in suffixes)
    for args in invalid:
        result = run("map", missing, *args)
        assert result.returncode == 2 and not result.stdout and "Usage:" in result.stderr, result


def check_registry(run, root, standard):
    # 13.3.4.4. STD-FIELD-001 and the first ddm-conformance type-registry.md vector.
    path = root / "registry.ddm"

    def query(data, *args, exit_code=0, diagnostic=""):
        path.write_bytes(data)
        result = run("registry", path, *args)
        assert result.returncode == exit_code, result
        assert list(root.iterdir()) == [path] and path.read_bytes() == data
        if exit_code:
            assert not result.stdout, result
            assert diagnostic in result.stderr if diagnostic else not result.stderr, result
            return None
        assert not result.stderr, result
        return json.loads(result.stdout)

    fields = [dict(id=1, name="name", type_id=5, type="STRING"),
              dict(id=2, name="age", type_id=3, type="UINT"),
              dict(id=3, name="scope", type_id=5, type="STRING")]
    assert query(standard) == dict(fields=fields, type_registry=None)
    assert query(standard, "--field", 2) == fields[1]
    assert query(standard, "--name", "scope") == fields[2:]
    query(standard, "--field", 9, exit_code=3)
    query(standard, "--name", "Scope", exit_code=3)
    query(standard, "--type", 3, exit_code=3)

    custom = custom_registry()
    field = dict(id=1, name="c", type_id=300, type="CUSTOM")
    definition = dict(local_id=300, stable_id="000102030405060708090a0b0c0d0e0f", revision=3,
                      namespace="org.test", name="Count", base_id=3, base="UINT")
    registry = dict(id="101112131415161718191a1b1c1d1e1f", revision=7, definitions=[definition])
    assert query(custom) == dict(fields=[field], type_registry=registry)
    assert query(custom, "--field", 1) == field
    assert query(custom, "--type", 300) == registry
    query(custom, "--type", 400, exit_code=3)

    escaped = dict(definition, namespace='org"test', name="C\\u\nt")
    renamed = custom[:85] + (escaped["namespace"] + escaped["name"]).encode() + custom[98:]
    assert query(renamed, "--type", 300) == dict(registry, definitions=[escaped])

    # A second definition has its own stable identity and no root value.
    second = bytes.fromhex("90 01") + bytes(range(32, 48)) + custom[74:93] + b"Total"
    multiple = bytearray(custom[:98] + second + custom[98:])
    multiple[14] += len(second)
    multiple[25] += len(second)
    multiple[54] = 2
    other = dict(definition, local_id=400, stable_id=bytes(range(32, 48)).hex(), name="Total")
    assert query(multiple)["type_registry"] == dict(registry, definitions=[definition, other])
    assert query(multiple, "--type", 400) == dict(registry, definitions=[other])
    query(multiple, "--type", 65536 + 300, exit_code=3)
    multiple[98:100] = multiple[56:58]
    query(multiple, "--type", 300, exit_code=1, diagnostic="invalid_structure")

    # Required list-registry.md vector. The RECORD stores 9 before 5.
    listed = bytes.fromhex("""
        44 44 4D 00 01 01 01 00 01 01 01 01 01 01 22 00 00
        01 00 01 0A 00 00 00 01 02 05 05 01 73 09 03 01 6E
        00 01 10 08 02 09 02 00 01 05 01 41
    """)
    nested = [dict(fields[0], id=5, name="s"), dict(fields[1], id=9, name="n")]
    assert query(listed) == dict(fields=nested, type_registry=None)
    packed = listed[:6] + b"\x03" + listed[7:34] + b"\x01" + listed[35:]
    assert query(packed) == dict(fields=nested, type_registry=None)
    assert query(packed, "--field", 9) == nested[1]
    query(listed[:30] + b"\x05" + listed[31:], exit_code=1, diagnostic="invalid_structure")

    # No body fields. The declarations include repeated names, control
    # bytes, UTF-8, an empty name and the largest unsigned field ID.
    largest = 2**64 - 1
    names = [(largest, "same"), (0, ""), (5, '"\\\0\n\t\x1fç'), (2, "same")]

    def declarations(entries):
        header = bytearray.fromhex("44 44 4D 00 01 00 01 00 08 01 01 01 01 00 00 00")
        header.append(len(entries))
        for field_id, name in entries:
            encoded = name.encode()
            header.extend(field_id.to_bytes(8, "little") + bytes([3, len(encoded)]) + encoded)
        header[14:16] = len(header).to_bytes(2, "little")
        return header + b"\0"

    empty = declarations([])
    assert query(empty) == dict(fields=[], type_registry=None)
    query(empty, "--name", "", exit_code=3)
    declared = declarations(names)
    expected = [dict(fields[1], id=i, name=n) for i, n in names]
    assert query(declared) == dict(fields=expected, type_registry=None)
    assert query(declared, "--field", largest) == expected[0]
    assert query(declared, "--field", 0) == expected[1]
    assert query(declared, "--name", "same") == [expected[0], expected[3]]
    assert query(declared, "--name", "") == [expected[1]]

    # Full validation takes precedence over matching or missing selectors.
    query(standard[:-1], "--field", 1, exit_code=1, diagnostic="truncated_input")
    query(standard[:-1], "--name", "absent", exit_code=1, diagnostic="truncated_input")
    query(standard[:22] + b"\xff" + standard[23:], exit_code=1, diagnostic="invalid_utf8")
    query(standard[:19] + b"\xfe" + standard[20:], exit_code=1, diagnostic="unsupported_feature")
    query(independent_catalog(), exit_code=1, diagnostic="unsupported_feature")

    assert "registry FILE [--field ID | --name NAME | --type LOCAL_ID]" in run("--help").stdout
    missing = root / "absent.ddm"
    assert run("registry").returncode == 2
    assert run("registry", missing).returncode == 1
    invalid = [("--name",), ("--field",), ("--type",), ("--unknown", 1),
               ("--name", "age", "--field", 2), ("--type", 300, "extra")]
    for option in ("--type", "--field"):
        invalid.extend((option, value) for value in ("", "-1", "+1", "1x", largest + 1))
    for args in invalid:
        result = run("registry", missing, *args)
        assert result.returncode == 2 and not result.stdout and "Usage:" in result.stderr, result


def check_sections(run, root, providers):
    # 13.3.4.3. Independent mixed container from fixtures/complete-layouts.md.
    mixed = bytes.fromhex("""
        44 44 4D 00 01 00 14 00 01 01 01 01 01 00 11 00 00
        03 01 01 01 21 19 02 03 01 3A 19 03 FF 00 53 01
        44 44 4D 00 01 00 01 00 01 01 01 01 01 00 15 00 01 01 03 01 61 01 01 01 14
        44 44 4D 00 01 00 03 00 01 01 01 01 01 01 11 00 00 02 02 03 02 01 00 00 01
        AA
    """)
    path = root / "sections.ddm"

    def query(data, *args, exit_code=0, diagnostic=""):
        path.write_bytes(data)
        result = run("sections", path, *args)
        assert result.returncode == exit_code, result
        assert list(root.iterdir()) == [path] and path.read_bytes() == data
        if exit_code:
            assert not result.stdout, result
            assert diagnostic in result.stderr if diagnostic else not result.stderr, result
            return None
        assert not result.stderr, result
        return json.loads(result.stdout)

    directory = [
        dict(id=1, profile=1, required=True, encrypted=False, offset=33, length=25),
        dict(id=2, profile=3, required=True, encrypted=False, offset=58, length=25),
        dict(id=3, profile=255, required=False, encrypted=False, offset=83, length=1),
    ]
    entries = query(mixed)
    assert entries == directory
    assert all(type(e["required"]) is bool and type(e["encrypted"]) is bool for e in entries)
    assert query(mixed, "--id", 3) == directory[2]
    query(mixed, "--id", 4, exit_code=3)
    assert query(mixed, "--dependencies", "--max-references", 0) == []

    # Directory framing is validated eagerly, child contents only on demand.
    for pos, value, error in [(30, 1, "unsupported_feature"), (33, 0, "invalid_magic")]:
        changed = mixed[:pos] + bytes([value]) + mixed[pos + 1:]
        assert query(changed, "--id", 3) == dict(directory[2], required=pos == 30)
        query(changed, "--dependencies", exit_code=1, diagnostic=error)
    for pos, value in [(21, 34), (23, 1), (30, 4)]:
        changed = mixed[:pos] + bytes([value]) + mixed[pos + 1:]
        query(changed, "--id", 4, exit_code=1, diagnostic="invalid_structure")
    query(mixed[:-1], exit_code=1, diagnostic="truncated_input")
    query(mixed[33:58], exit_code=1, diagnostic="unsupported_feature")

    empty = mixed[:17] + bytes([0])
    assert query(empty) == []
    assert query(empty, "--dependencies") == []
    query(empty, "--id", 0, exit_code=3)
    largest = 2**64 - 1
    wide = mixed[:8] + bytes([8]) + mixed[9:17] + bytes([1]) + largest.to_bytes(8, "little")
    wide += bytes([255, 0, 30, 1, 170])
    assert query(wide, "--id", largest) == dict(directory[2], id=largest, offset=30)

    # Independent 1.1 envelope from fixtures/container-encrypted.md.
    encrypted = bytes.fromhex("""
        44 44 4D 00 01 01 14 00 01 01 01 01 01 00 11 00 00 01
        07 01 03 17 36
        09 00 00 00 00 00 00 00
        00 00 00 00 00 00 00 00 00 00 00 00
        A3 55 7F 8E A4 D3 05 28 3E 64 1E 38 E1 D4 C8 14
        8A E3 0D 3D 4C 60 6A 6E 06 4F C4 D2 BB F3 8C 18 72 60
    """)
    envelope = dict(id=7, profile=1, required=True, encrypted=True, offset=23, length=54)
    assert query(encrypted) == [envelope]
    assert query(encrypted, "--id", 7) == envelope
    query(encrypted, "--dependencies", exit_code=1,
          diagnostic="key_unavailable" if providers["openssl"] else "provider_unavailable")

    # Directory order is 9, 7. Two fields in 9 reference 7 and 7 points back to 9.
    links = bytes.fromhex("""
        44 44 4D 00 01 01 14 00 01 01 01 01 01 00 11 00 00
        02 09 01 01 1C 20 07 01 01 3C 19
        44 44 4D 00 01 01 01 00 01 01 01 01 01 00 19 00 02
        01 15 01 61 02 15 01 62 02 01 01 07 02 01 07
        44 44 4D 00 01 01 01 00 01 01 01 01 01 00 15 00 01
        01 15 01 72 01 01 01 09
    """)
    assert [entry["id"] for entry in query(links)] == [9, 7]
    edges = [dict(source=7, target=9), dict(source=9, target=7)]
    assert query(links, "--dependencies") == edges
    assert query(links, "--dependencies", "--max-references", 3) == edges
    for limit in (0, 2):
        query(links, "--dependencies", "--max-references", limit, exit_code=1, diagnostic="resource_limit")
    query(links[:-1] + bytes([8]), "--dependencies", exit_code=1, diagnostic="invalid_structure")
    nested = links[:17] + bytes([1, 8, 20, 1, 23, len(links)]) + links
    assert query(nested, "--dependencies") == []

    assert "sections FILE [--id ID | --dependencies [--max-references N]]" in run("--help").stdout
    missing = root / "absent.ddm"
    assert run("sections").returncode == 2
    assert run("sections", missing).returncode == 1
    invalid = [("--id",), ("--id", 1, "--dependencies"), ("--dependencies", "--id", 1),
               ("--max-references", 1), ("--dependencies", "--max-references"),
               ("--dependencies", "--max-references", 1000001), ("--unknown",)]
    for value in ("", "-1", "+1", "1x", largest + 1):
        invalid.extend([("--id", value), ("--dependencies", "--max-references", value)])
    for options in invalid:
        result = run("sections", missing, *options)
        assert result.returncode == 2 and not result.stdout and "Usage:" in result.stderr, result


def check_batch(run, root):
    # 13.3.4.6. The zero-row descriptor starts at 140 in schema-catalog.md.
    catalog = independent_catalog()
    (root / "schema-23-4-8-1.ddm").write_bytes(catalog)
    empty = root / "empty.ddm"
    empty.write_bytes(catalog[140:])
    fixed = root / "fixed.ddm"
    fixed.write_bytes(catalog[140:158] + b"\x03" + catalog[159:] + b"\x0a\x14\x1e")

    def block(path, layout=8, revision=1):
        return ("--block", path, layout, revision)

    files = block(fixed) + block(empty) + block(fixed)

    def query(first, count, *options, inputs=files, exit_code=0, diagnostic=""):
        before = {p.name: p.read_bytes() for p in root.iterdir()}
        result = run("schema-batch", root, 23, 4, first, count, *options, *inputs)
        assert result.returncode == exit_code, result
        assert before == {p.name: p.read_bytes() for p in root.iterdir()}
        if exit_code:
            assert not result.stdout, result
            assert diagnostic in result.stderr if diagnostic else not result.stderr, result
            return None
        assert not result.stderr, result
        return json.loads(result.stdout)

    key = dict(id=23, revision=4, layout_id=8, layout_revision=1)
    left = dict(key, block_index=0, global_row=1, local_row=1, row_count=2, offset=26, length=2)
    right = dict(key, block_index=2, global_row=3, local_row=0, row_count=1, offset=25, length=1)
    expected = dict(total_rows=6, first=1, count=3, segments=[left, right])
    assert query(1, 3) == expected
    assert query(1, 3, "--hex", "--max-bytes", 3) == dict(
        expected, segments=[dict(left, hex="141e"), dict(right, hex="0a")])
    query(1, 3, "--max-bytes", 2, exit_code=1, diagnostic="resource_limit")
    assert query(6, 0) == dict(total_rows=6, first=6, count=0, segments=[])
    query(6, 1, exit_code=3)

    # Derive a separate Mode 5 layout with an inline variable-width UINT.
    # Both the record and field lengths belong to the stored frame.
    entry = bytearray(catalog)
    entry[122:130] = (12).to_bytes(8, "little")
    entry[132:140] = (2).to_bytes(8, "little")
    entry[-1] = 0
    binding = root / "schema-23-4-12-2.ddm"
    binding.write_bytes(entry)
    variable = root / "variable.ddm"
    frames = [bytes.fromhex("02 01 2a"), bytes.fromhex("03 02 00 01"), bytes.fromhex("02 01 7f")]
    variable.write_bytes(entry[140:158] + b"\x03" + entry[159:] + b"".join(frames))
    mixed = block(fixed) + block(variable, 12, 2) + block(empty) + block(fixed)
    first = dict(left, global_row=2, local_row=2, row_count=1, offset=27, length=1)
    middle = dict(left, layout_id=12, layout_revision=2, block_index=1, global_row=3,
                  local_row=0, row_count=3, offset=25, length=10)
    last = dict(right, block_index=3, global_row=6)
    plan = dict(total_rows=9, first=2, count=5, segments=[first, middle, last])
    assert query(2, 5, "--max-bytes", 12, inputs=mixed) == plan
    slices = [fixed.read_bytes()[27:], b"".join(frames), fixed.read_bytes()[25:26]]
    assert query(2, 5, "--hex", "--max-bytes", 12, inputs=mixed) == dict(
        plan, segments=[dict(r, hex=b.hex()) for r, b in zip(plan["segments"], slices)])
    assert query(4, 1, "--hex", inputs=mixed)["segments"] == [
        dict(middle, global_row=4, local_row=1, row_count=1, offset=28, length=4, hex="03020001")]

    maximum = 2**64 - 1
    for options in ((), ("--hex",)):
        query(2, 5, *options, "--max-bytes", 11, inputs=mixed, exit_code=1, diagnostic="resource_limit")
        query(0, 1, *options, "--max-bytes", 0, exit_code=1, diagnostic="resource_limit")
        assert query(0, 0, *options, "--max-bytes", 0, inputs=block(empty)) == dict(
            total_rows=0, first=0, count=0, segments=[])
        query(0, 1, *options, inputs=block(empty), exit_code=3)
        query(maximum, 1, *options, exit_code=3)
        for start, count in ((5, 2), (1, maximum), (7, 0)):
            query(start, count, *options, exit_code=1, diagnostic="constraint_violation")

    # The unselected final file still needs an exact, valid binding.
    query(0, 1, inputs=block(fixed) + block(fixed, 12, 2), exit_code=1, diagnostic="integrity_failure")
    query(0, 1, inputs=block(fixed) + block(empty, 99), exit_code=1, diagnostic="constraint_violation")
    query(0, 1, inputs=block(fixed) + block(root / "missing.ddm"), exit_code=1, diagnostic="io_error")
    variable.write_bytes(variable.read_bytes()[:-1])
    for options in ((), ("--hex",)):
        for start, count in ((0, 0), (0, 1), (maximum, 1)):
            query(start, count, *options, inputs=mixed, exit_code=1, diagnostic="truncated_input")
    binding.write_bytes(catalog)
    query(0, 1, inputs=mixed, exit_code=1, diagnostic="integrity_failure")

    assert query(191, 1, inputs=block(fixed) * 64)["segments"] == [
        dict(first, global_row=191, block_index=63)]
    assert "schema-batch DIR SCHEMA REVISION FIRST COUNT" in run("--help").stdout
    args = (root / "absent", 23, 4, 0, 1)
    invalid = [(), ("--hex",), ("--max-bytes",), ("--block", fixed, 8),
               block(fixed, 0), block(fixed, 8, 0), block(""), block("--hex"),
               block(fixed) * 65, block(fixed) + ("--hex",), block(fixed) + block(empty, 8, "-1")]
    invalid.extend(opts + block(fixed) for opts in (
        ("--hex", "--hex"), ("--max-bytes", 1, "--hex"), ("--max-bytes", 16777217),
        ("--max-bytes", -1), ("--unknown",)))
    for suffix in invalid:
        result = run("schema-batch", *args, *suffix)
        assert result.returncode == 2 and not result.stdout and "Usage:" in result.stderr, result
    for pos, value in enumerate(("", "1x", "+2", "-3", maximum + 1)):
        result = run("schema-batch", *args[:pos], value, *args[pos+1:], *block(fixed))
        assert result.returncode == 2 and not result.stdout, result


def check_catalog(run, root):
    catalog = independent_catalog()
    (root / "schema-23-4-8-1.ddm").write_bytes(catalog)
    source = root / "sample.ddm"
    source.write_bytes(catalog[140:158] + b"\x01" + catalog[159:] + b"\x2a")

    def query(*args, exit_code=0, diagnostic="", directory=root):
        before = {p.name: p.read_bytes() for p in root.iterdir()}
        result = run("schema-catalog", directory, *args)
        assert result.returncode == exit_code, result
        assert before == {p.name: p.read_bytes() for p in root.iterdir()}
        if exit_code:
            assert not result.stdout, result
            assert diagnostic in result.stderr if diagnostic else not result.stderr, result
            return None
        assert not result.stderr, result
        return json.loads(result.stdout)

    key = dict(id=23, revision=4, layout_id=8, layout_revision=1, mode=5)
    summary = dict(key, field_count=1)
    assert query("list", 23, 4) == [summary]
    assert query("match", source) == [summary]
    descriptor = dict(key, metadata_widths=dict(id=1, type=1, length=1, reference=1, offset=1),
                      fields=[dict(id=1, type_id=3, width=1, flags=0, has_default=False)])
    assert query("show", 23, 4, 8, 1) == descriptor
    assert query("show", 23, 4, 8, "latest") == descriptor

    # Derived aliases retain the independent descriptor. A wider UINT
    # has the same mode and field count but must not match the source.
    def add(layout, revision, width=1):
        entry = bytearray(catalog)
        entry[122:130] = layout.to_bytes(8, "little")
        entry[132:140] = revision.to_bytes(8, "little")
        entry[-1] = width
        path = root / f"schema-23-4-{layout}-{revision}.ddm"
        path.write_bytes(entry)
        return path

    head = add(8, 10)
    older = add(8, 2, 2)
    add(10, 1)
    add(2, 1)
    largest = 2**64 - 1
    add(largest, largest)
    (root / "schema-23-4-8-011.ddm").write_bytes(b"not canonical")
    (root / "unrelated").write_bytes(b"")
    ordered = [dict(summary, layout_id=i, layout_revision=r)
               for i, r in ((2, 1), (8, 1), (8, 2), (8, 10), (10, 1), (largest, largest))]
    inventory = ("list", 23, 4)
    latest = ("show", 23, 4, 8, "latest")
    match = ("match", source)
    bound = len(list(root.iterdir()))
    newest = dict(descriptor, layout_revision=10)
    for args, expected in ((inventory, ordered), (match, ordered[:2] + ordered[3:]), (latest, newest)):
        assert query(*args, "--max-entries", bound) == expected
        query(*args, "--max-entries", bound - 1, exit_code=1, diagnostic="resource_limit")
    assert query("show", 23, 4, largest, largest) == dict(descriptor, layout_id=largest, layout_revision=largest)
    assert query("list", 23, 5) == []
    query(*inventory, exit_code=1, diagnostic="io_error", directory=root / "absent")
    for selection in (3, "latest"):
        query("show", 23, 4, 9, selection, exit_code=3)

    data = source.read_bytes()
    source.write_bytes(data[:24] + bytes([3, 42, 0, 0]))
    assert query(*match) == []
    source.write_bytes(data[:23] + b"\x01" + data[24:])  # Invalid BOOL 42
    query(*match, exit_code=1, diagnostic="invalid_structure")
    source.write_bytes(data)

    # Corrupt an older key. Full inventory validates every candidate,
    # while an explicit latest lookup validates only the numeric head.
    older.write_bytes(catalog)
    for args in (inventory, match, ("show", 23, 4, 8, 2)):
        query(*args, exit_code=1, diagnostic="integrity_failure")
    assert query(*latest) == newest
    head.write_bytes(catalog)
    query(*latest, exit_code=1, diagnostic="integrity_failure")
    assert query("show", 23, 4, 8, 1) == descriptor

    for args in ((), ("unknown", 23), ("match",), ("list", 23), ("list", -1, 4),
                 ("list", 23, "4x"), ("show", 23, 4, 0, 1), ("show", 23, 4, 8, 0),
                 ("show", 23, 4, 8, largest + 1), ("show", 23, 4, 8, 1, "--max-entries", 5),
                 (*latest, "--max-entries", 10001), (*inventory, "--max-entries", -1),
                 (*match, "--unknown", 1), (*inventory, "--max-entries", 2, "--max-entries", 3)):
        query(*args, exit_code=2, diagnostic="Usage:", directory=root / "absent")


def check_migration(run, root, defaults):
    catalog = independent_catalog()
    entry = root / "schema-23-4-8-1.ddm"
    entry.write_bytes(catalog)
    source = root / "revision 3.ddm"
    target = root / "revision 4.ddm"
    # Populate the independent descriptor with one UINT and change the source revision.
    expected = catalog[140:158] + b"\x01" + catalog[159:] + b"\x2a"
    original = expected[:20] + b"\x03" + expected[21:]
    source.write_bytes(original)
    command = ("schema-migrate", source, root, 23, 4, 8, 1)

    def snapshot():
        return {file.name: file.read_bytes() for file in root.iterdir()}

    before = snapshot()
    preview = run(*command, "--dry-run")
    assert preview.returncode == 0 and not preview.stderr, preview
    report = {
        "published": False, "source": {"id": 23, "revision": 3, "mode": 5},
        "target": {"id": 23, "revision": 4, "mode": 5, "layout_id": 8, "layout_revision": 1},
        "metadata_widths_changed": False, "rows": 1, "source_bytes": 26, "target_bytes": 26,
        "retained_fields": 1, "added_fields": 0, "missing_cells": 0,
        "missing_with_default": 0, "explicit_nulls": 0,
    }
    assert json.loads(preview.stdout) == report and snapshot() == before
    result = run(*command, "--output", target, "--max-bytes", 4096)
    assert result.returncode == 0 and not result.stderr, result
    assert json.loads(result.stdout) == dict(report, published=True)
    assert snapshot() == {**before, target.name: expected}
    assert run("record", target, 0, 1).stdout == "UINT 1 bytes 2a\n"

    # Both input files and the full directory must survive every failed call.
    def reject(args, code, diagnostic):
        prior = snapshot()
        failed = run(*args)
        assert failed.returncode == code and not failed.stdout and diagnostic in failed.stderr, failed
        assert snapshot() == prior

    for collision in (target, source, entry):
        reject((*command, "--output", collision), 1, "destination_exists")
    fresh = root / "fresh.ddm"
    publish = (*command, "--output", fresh)
    reject((*publish, "--max-bytes", 1), 1, "resource_limit")
    reject((*command, "--dry-run", "--max-bytes", 1), 1, "resource_limit")
    reject((*command[:-1], 2, "--output", fresh), 1, "constraint_violation")
    wrong = root / "schema-23-4-8-2.ddm"
    wrong.write_bytes(catalog)
    reject((*command[:-1], 2, "--output", fresh), 1, "integrity_failure")
    reject(("schema-migrate", target, *publish[2:]), 1, "unsupported_feature")

    # A successful preview cannot authorize a stale source or a replaced entry.
    source.write_bytes(original[:23] + b"\x01" + original[24:])  # invalid BOOL 42
    reject(publish, 1, "invalid_structure at byte 25 in field 1")
    source.write_bytes(original)
    entry.write_bytes(catalog[:112] + b"\x03" + catalog[113:])
    reject(publish, 1, "integrity_failure")
    entry.write_bytes(catalog)
    assert json.loads(run(*command, "--dry-run", "--max-bytes", 2**26).stdout) == report

    # Reject syntax before opening the nonexistent input.
    invalid = ("schema-migrate", root / "absent", *command[2:])
    for suffix in ((), ("--commit",), ("--output",), ("--output", ""), ("--output", "--dry-run"),
                   ("--dry-run", "--output", fresh), ("--dry-run", "--dry-run"),
                   ("--output", fresh, "--output", target), ("--dry-run", "--max-bytes"),
                   ("--dry-run", "--max-bytes", 0), ("--dry-run", "--max-bytes", 2**26+1),
                   ("--output", fresh, "--max-bytes", "4x")):
        reject((*invalid, *suffix), 2, "Usage:")
    for position, value in ((4, -1), (5, "4x"), (6, 0), (7, 0), (7, 2**64)):
        reject((*invalid[:position], value, *invalid[position+1:], "--dry-run"), 2, "Usage:")

    # Independent schema-defaults.md source. Derive a revision 3 catalog
    # with one-byte widths and a second optional field, BOOL 9.
    source.write_bytes(defaults)
    descriptor = bytes.fromhex(
        "44 44 4d 00 01 01 02 00 01 01 01 01 01 01 11 00 00"
        " 07 00 01 03 02 07 03 01 07 01 2a 09 01 01 01")
    header = bytearray(catalog[:140])
    header[27] = len(descriptor)
    header[102], header[112] = 1, 3
    (root / "schema-1-3-8-1.ddm").write_bytes(header + descriptor)
    inspected = run("schema-catalog", root, "show", 1, 3, 8, 1)
    assert inspected.returncode == 0 and not inspected.stderr, inspected
    assert json.loads(inspected.stdout)["fields"] == [
        dict(id=7, type_id=3, width=1, flags=7, has_default=True),
        dict(id=9, type_id=1, width=1, flags=1, has_default=False)]
    upgrade = ("schema-migrate", source, root, 1, 3, 8, 1)
    converted = descriptor[:18] + b"\x02" + descriptor[19:] + bytes.fromhex("02 00 00 02 01 00")
    before = snapshot()
    preview = run(*upgrade, "--dry-run")
    assert preview.returncode == 0 and not preview.stderr and snapshot() == before, preview
    changes = json.loads(preview.stdout)
    assert changes == {
        "published": False, "source": {"id": 1, "revision": 2, "mode": 7},
        "target": {"id": 1, "revision": 3, "mode": 7, "layout_id": 8, "layout_revision": 1},
        "metadata_widths_changed": True, "rows": 2,
        "source_bytes": len(defaults), "target_bytes": len(converted),
        "retained_fields": 1, "added_fields": 1, "missing_cells": 3,
        "missing_with_default": 1, "explicit_nulls": 1,
    }, changes
    written = run(*upgrade, "--output", fresh)
    assert written.returncode == 0 and json.loads(written.stdout) == dict(changes, published=True), written
    assert snapshot() == {**before, fresh.name: converted}
    assert run("record", fresh, 0, 7).returncode == 3
    assert run("record", fresh, 0, 7, "--resolved").stdout == "UINT 1 bytes 2a\n"
    assert run("record", fresh, 1, 7, "--resolved").stdout == "NULL 0 bytes\n"
    for row in (0, 1):
        assert run("record", fresh, row, 9).returncode == 3


def main():
    fixture = Path(__file__).parent / "fixtures" / "standard-field.hex"
    data = bytes.fromhex(fixture.read_text())
    assert hashlib.sha256(data).hexdigest() == (
        "d54a8ea1de85d91fef4804d33976f8bd24c282dc85f999c29ead806919eafce7"
    )
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "sample.ddm"
        path.write_bytes(data)

        def run(*args):
            return subprocess.run([sys.argv[1], *map(str, args)], capture_output=True, encoding="utf-8")

        with tempfile.TemporaryDirectory() as ranges:
            check_stream_ranges(run, Path(ranges))
        with tempfile.TemporaryDirectory() as splices:
            check_blob_splice(run, Path(splices))
        with tempfile.TemporaryDirectory() as maps:
            check_map(run, Path(maps))
        with tempfile.TemporaryDirectory() as registry:
            check_registry(run, Path(registry), data)

        capabilities = run("providers")
        assert capabilities.returncode == 0 and not capabilities.stderr, capabilities
        providers = json.loads(capabilities.stdout)
        assert set(providers) == {"openssl", "zstd", "lz4", "deflate"}
        assert all(isinstance(value, bool) for value in providers.values())
        assert run("providers", path).returncode == 2

        valid = run("validate", path)
        assert valid.returncode == 0 and valid.stdout == "Valid StandardDDM field root\n", valid
        analyzed = run("analyze", path)
        assert analyzed.returncode == 0 and "File bytes: 61" in analyzed.stdout, analyzed
        assert "Header bytes: 42" in analyzed.stdout and "Body bytes: 19" in analyzed.stdout, analyzed
        assert "Root entries: 3" in analyzed.stdout
        info = json.loads(run("analyze", path, "--json").stdout)
        assert info["version"] == {"major": 1, "minor": 0}
        assert info["profile"] == "StandardDDM" and info["file_bytes"] == 61
        assert info["metadata_widths"]["offset"] == 2
        assert run("validate", path, "--full").returncode == 0
        field = run("field", path, 2)
        assert field.returncode == 0 and field.stdout == "UINT 1 bytes 14\n", field
        assert run("field", path, 4).returncode == 3
        assert run("field", path, -1).returncode == 2
        target = path.with_name("upgraded.ddm")
        upgraded = run("convert", path, target)
        assert upgraded.returncode == 0, upgraded
        assert target.read_bytes() == data[:5] + b"\x01" + data[6:]
        assert run("validate", target).returncode == 0
        assert "Version: 1.1" in run("analyze", target).stdout
        widened = path.with_name("widened.ddm")
        original = path.read_bytes()
        result = run("reencode-widths", path, widened, 2, 2, 2, 1, 1)
        assert result.returncode == 0 and widened.exists(), result
        assert path.read_bytes() == original
        widened_info = json.loads(run("analyze", widened, "--json").stdout)
        assert widened_info["metadata_widths"] == {"id": 2, "type": 2, "length": 2, "reference": 1, "offset": 1}
        denied = run("reencode-widths", path, widened, 1, 1, 1, 1, 1)
        assert denied.returncode == 1 and "destination_exists" in denied.stderr, denied

        path.write_bytes(data[:-1])
        assert run("field", path, 1).returncode == 0
        assert run("analyze", path).returncode == 0
        broken = run("validate", path)
        assert broken.returncode == 1 and "truncated_input at byte 57" in broken.stderr, broken

        invalid_upgrade = run("convert", path, target)
        assert invalid_upgrade.returncode == 1 and "truncated_input" in invalid_upgrade.stderr
        assert target.read_bytes() == data[:5] + b"\x01" + data[6:]


        cases = (
            ("00 02 00 03 01 00 01 05 01 00 41", "STRING 1 bytes 41\n"),
            ("01 02 00 03 01 00 FF 02 00 00 01", "UINT 2 bytes 00 01\n"),
            ("02 02 00 03 03 00 FF 00 00 00 00 01", "UINT 3 bytes 00 00 01\n"),
        )
        prefix = "44 44 4D 00 01 00 01 00 01 01 02 01 02 01 12 00 00 00"
        for body, expected in cases:
            data = bytes.fromhex(prefix + " " + body)
            path.write_bytes(data)
            valid = run("validate", path)
            assert valid.returncode == 0 and valid.stdout == "Valid StandardDDM list root\n", valid
            element = run("element", path, 1)
            assert element.returncode == 0 and element.stdout == expected, element
            assert run("element", path, 2).returncode == 3
            assert run("field", path, 1).returncode == 1
            path.write_bytes(data[:-1])
            broken = run("validate", path)
            assert broken.returncode == 1 and "truncated_input" in broken.stderr, broken


        # Three strings with offsets 0, 0, 0, 1 and the middle value null.
        indexed = bytes.fromhex(prefix + " 04 03 00 05 01 05 00 00 00 00 00 00 01 00 41")
        path.write_bytes(indexed)
        assert run("validate", path).returncode == 0
        assert run("element", path, 0).stdout == "STRING 0 bytes\n"
        assert run("element", path, 1).stdout == "NULL 0 bytes\n"
        assert run("element", path, 2).stdout == "STRING 1 bytes 41\n"
        damaged = bytearray(indexed)
        damaged[26] = 1
        path.write_bytes(damaged)
        assert "invalid_structure" in run("validate", path).stderr

        packed_header = "44 44 4D 00 01 00 03 00 01 01 02 01 02 01 12 00 00 00"
        for body, width in (
            ("01 02 00 03 01 00 FF 03 00 00 00 01", 3),
            ("02 02 00 03 03 00 FF 00 00 00 00 01", 3),
            ("03 03 00 03 02 00 02 00 01 00 0A FF 01 00 03 00 00 00 01", 3),
        ):
            data = bytes.fromhex(packed_header + " " + body)
            path.write_bytes(data)
            valid = run("validate", path)
            assert valid.returncode == 0 and valid.stdout == "Valid PackedDDM list root\n", valid
            index = 2 if body.startswith("03") else 1
            element = run("element", path, index)
            assert element.returncode == 0 and element.stdout == f"UINT {width} bytes 00 00 01\n", element
            path.write_bytes(data[:-1])
            broken = run("validate", path)
            assert broken.returncode == 1 and "truncated_input" in broken.stderr, broken


        standard = bytes.fromhex(fixture.read_text())
        schema = bytes.fromhex(prefix.replace("01 00 01 00", "01 00 02 00", 1)
                               + " 05 01 00 01 01 00 01 00 07 03 01 00 14")
        packed = bytes.fromhex(packed_header + " 02 01 00 03 03 00 00 01 00")
        children = (standard, schema, packed, b"opaque")
        container = bytearray.fromhex("44 44 4D 00 01 00 14 00 01 01 02 01 02 00 12 00 00 00 04 00")
        offset = len(container) + 7 * len(children)
        for index, child in enumerate(children, 1):
            container.extend((index, index if index < 4 else 0xff, int(index < 4)))
            container.extend(offset.to_bytes(2, "little"))
            container.extend(len(child).to_bytes(2, "little"))
            offset += len(child)
        for child in children:
            container.extend(child)
        path.write_bytes(container)
        valid = run("validate", path)
        assert valid.returncode == 0 and valid.stdout == "Valid ContainerDDM section root\n", valid
        container[43] = 1
        path.write_bytes(container)
        unknown = run("validate", path)
        assert unknown.returncode == 1 and "unsupported_feature" in unknown.stderr, unknown


        # Change the scalar schema field into a section reference to PackedDDM.
        container[43] = 0
        schema_offset = 48 + len(standard)
        container[schema_offset + 27] = 0x15
        container[schema_offset + 30] = 3
        path.write_bytes(container)
        assert run("validate", path).returncode == 0
        container[schema_offset + 30] = 9
        path.write_bytes(container)
        dangling = run("validate", path)
        assert dangling.returncode == 1 and "invalid_structure" in dangling.stderr, dangling


        standard_list = bytes.fromhex(prefix + " 02 01 00 03 01 00 2A")
        mixed = bytearray.fromhex("44 44 4D 00 01 00 01 00 01 01 02 01 02 02 12 00 00 00 02 00")
        mixed.extend(bytes((0, 1, 1, 34, 0, len(standard), 0)))
        mixed.extend(bytes((1, 1, 1, 34 + len(standard), 0, len(standard_list), 0)))
        mixed.extend(standard)
        mixed.extend(standard_list)
        path.write_bytes(mixed)
        assert run("field", path, 2).stdout == "UINT 1 bytes 14\n"
        assert run("element", path, 0).stdout == "UINT 1 bytes 2a\n"
        assert run("validate", path).stdout == "Valid StandardDDM mixed root\n"
        assert run("sections", path).returncode == 1
        assert run("registry", path).returncode == 1
        mixed[34 + len(standard) + 13] = 0
        path.write_bytes(mixed)
        assert run("validate", path).returncode == 1


        rle = bytearray.fromhex("44 44 4D 00 01 01 03 00 01 01 02 01 02 01 12 00 00 00"
                                " 07 05 00 03 02 00 03 00 01 00 2A 02 00 02 00 00 01")
        path.write_bytes(rle)
        assert run("element", path, 2).stdout == "UINT 1 bytes 2a\n"
        assert run("element", path, 3).stdout == "UINT 2 bytes 00 01\n"
        assert run("validate", path).returncode == 0
        rle[24] = 0
        path.write_bytes(rle)
        assert "invalid_structure" in run("validate", path).stderr
        rle[24] = 3
        path.write_bytes(rle[:-1])
        assert "truncated_input" in run("validate", path).stderr


        bits = bytearray.fromhex("44 44 4D 00 01 01 03 00 01 01 02 01 02 01 12 00 00 00"
                                 " 08 04 00 03 03 D1 09")
        path.write_bytes(bits)
        assert run("validate", path).returncode == 0
        assert run("element", path, 2).stdout == "UINT 1 bytes 07\n"
        assert run("element", path, 3).stdout == "UINT 1 bytes 04\n"
        plain = path.with_name("uint-variable.ddm")
        packed = path.with_name("uint-bits.ddm")
        assert run("repack", path, plain, "standard", "variable").returncode == 0
        assert run("repack", plain, packed, "packed", "bit-packed").returncode == 0
        assert packed.read_bytes() == bits
        bits[-1] |= 0x80
        path.write_bytes(bits)
        assert "invalid_structure" in run("validate", path).stderr
        path.write_bytes(bits[:-1])
        assert "truncated_input" in run("validate", path).stderr


        dictionary = bytearray.fromhex(
            "44 44 4D 00 01 01 03 00 01 01 02 01 02 01 12 00 00 00"
            " 09 03 00 05 02 00 01 00 41 02 00 42 43 01 00 01"
        )
        path.write_bytes(dictionary)
        assert run("validate", path).returncode == 0
        assert run("element", path, 0).stdout == "STRING 2 bytes 42 43\n"
        assert run("element", path, 1).stdout == "STRING 1 bytes 41\n"
        dictionary[-1] = 2
        path.write_bytes(dictionary)
        assert run("element", path, 0).returncode == 0
        assert "invalid_structure at byte 33" in run("validate", path).stderr


        path.write_bytes(bytes(dictionary[:-1] + b"\x01"))
        target = path.with_name("repacked.ddm")
        repacked = run("repack", path, target, "standard", "offsets")
        assert repacked.returncode == 0, repacked
        assert "StandardDDM" in run("validate", target).stdout
        assert run("element", target, 2).stdout == "STRING 2 bytes 42 43\n"
        path.write_bytes(dictionary)
        failed = run("repack", path, target, "standard", "offsets")
        assert failed.returncode == 1 and "invalid_structure" in failed.stderr, failed
        assert run("element", target, 2).stdout == "STRING 2 bytes 42 43\n"


        schema = bytes.fromhex("44 44 4D 00 01 01 02 00 01 01 02 01 02 01 12 00 00 00"
                               " 07 02 00 01 02 00 01 00 07 03 01 00 07 01 00 2A"
                               " 02 00 00 00 02 00 01 00")
        with tempfile.TemporaryDirectory() as sections:
            check_sections(run, Path(sections), providers)
        with tempfile.TemporaryDirectory() as batch:
            check_batch(run, Path(batch))
        with tempfile.TemporaryDirectory() as catalog:
            check_catalog(run, Path(catalog))
        with tempfile.TemporaryDirectory() as migration:
            check_migration(run, Path(migration), schema)
        path.write_bytes(schema)
        info = json.loads(run("analyze", path, "--json").stdout)
        assert info["schema"] == {"id": 1, "revision": 2}
        # 13.3.4.1. Independent ddm-conformance fixtures/schema-defaults.md.
        description = run("schema", path)
        assert description.returncode == 0 and not description.stderr, description
        field_info = {"id": 7, "type_id": 3, "width": 1, "flags": 7, "has_default": True}
        assert json.loads(description.stdout) == {
            "id": 1, "revision": 2, "mode": 7, "rows": 2, "fields": [field_info]}
        for index, state in enumerate(("missing", "null")):
            row = json.loads(run("schema", path, "--row", index).stdout)
            assert row["row"] == index and row["fields"] == [dict(field_info, storage=state)]
        absent = run("schema", path, "--row", 2)
        assert absent.returncode == 3 and not absent.stdout and not absent.stderr
        assert path.read_bytes() == schema
        assert run("record", path, 0, 7).returncode == 3
        assert run("record", path, 0, 7, "--resolved").stdout == "UINT 1 bytes 2a\n"
        assert run("record", path, 1, 7, "--resolved").stdout == "NULL 0 bytes\n"


        # Independent schema-capacity.md, two overflow targets per row.
        capacity = bytes.fromhex(
            "44 44 4d 00 01 01 02 00 01 01 01 01 01 01 11 00"
            " 00 09 02 01 01 02 01 05 02 01 02 05 02 01"
            " 11 01 03 00 00 00 01 04 03 00 00 41 42 43 44 45 46 47"
            " 11 01 03 00 00 00 01 04 03 00 00 78 79 7a 31 32 33 34")
        path.write_bytes(capacity)
        descriptors = [dict(id=i, type_id=5, width=2, flags=1, has_default=False) for i in (1, 2)]
        for index, offsets in enumerate(((41, 44), (59, 62))):
            row = json.loads(run("schema", path, "--row", index).stdout)
            assert row["fields"] == [
                dict(field, storage="payload", offset=offsets[i], length=3+i)
                for i, field in enumerate(descriptors)]
        growth = run("schema", path, "--growth", 4, 6)
        assert growth.returncode == 0 and not growth.stderr, growth
        assert json.loads(growth.stdout) == {
            "id": 1, "revision": 1, "mode": 9, "rows": 2,
            "added_slot_bytes": 6, "removed_tail_bytes": 14, "projected_bytes": 58,
            "fields": [dict(field, proposed_capacity=3+i, overflow_count=2, tail_bytes=6+2*i)
                       for i, field in enumerate(descriptors)]}
        for cap, slots, offender in ((3, 6, 2), (4, 5, 2), (4, 0, 1)):
            failed = run("schema", path, "--growth", cap, slots)
            assert failed.returncode == 1 and not failed.stdout, failed
            assert "constraint_violation" in failed.stderr and f"field {offender}" in failed.stderr
        assert path.read_bytes() == capacity

        broken = bytearray(capacity)
        broken[62] = 255  # Invalid UTF-8 in row 1 must also prevent row 0 output.
        path.write_bytes(broken)
        for args in ((), ("--row", 0), ("--row", 2), ("--growth", 4, 6)):
            failed = run("schema", path, *args)
            assert failed.returncode == 1 and failed.stderr and not failed.stdout, failed
        assert path.read_bytes() == broken

        # Derived single empty inline STRING, with two padding bytes.
        path.write_bytes(capacity[:18] + bytes.fromhex("01 01 01 01 01 05 02 01 05 00 00 00 00 00"))
        empty = json.loads(run("schema", path, "--row", 0).stdout)
        assert empty["fields"] == [dict(descriptors[0], storage="payload", offset=30, length=0)]
        path.write_bytes(data)
        unsupported = run("schema", path)
        assert unsupported.returncode == 1 and "unsupported_feature" in unsupported.stderr
        assert not unsupported.stdout and path.read_bytes() == data
        missing_path = path.with_name("absent.ddm")
        for args in (("--row",), ("--row", -1), ("--row", "2x"), ("--row", 2**64),
                     ("--growth", 4), ("--growth", 4, -1), ("--growth", 2**64, 1),
                     ("--row", 0, "--growth", 4, 6), ("--unknown", 1)):
            invalid = run("schema", missing_path, *args)
            assert invalid.returncode == 2 and "Usage:" in invalid.stderr and not invalid.stdout, invalid
        assert not missing_path.exists()

        variable = bytes.fromhex("44 44 4D 00 01 01 03 00 01 01 02 01 02 01 12 00 00 00"
                                 " 01 02 00 05 01 00 41 02 00 42 43")
        path.write_bytes(variable + b"\x00")
        failed = run("repack", path, target, "standard", "offsets")
        assert failed.returncode == 1 and "invalid_structure" in failed.stderr, failed
        assert run("element", target, 2).stdout == "STRING 2 bytes 42 43\n"
        path.write_bytes(variable)
        assert run("repack", path, target, "standard", "offsets").returncode == 0
        assert run("element", target, 1).stdout == "STRING 2 bytes 42 43\n"


        path.write_bytes(bytes.fromhex("44 44 4D 00 01 01 03 00 01 01 02 01 02 01 12 00 00 00"
                                       " 08 04 00 03 03 D1 09"))
        explanation = run("optimize", path, "--dry-run")
        assert explanation.returncode == 0 and "Selected layout: bit-packed" in explanation.stdout, explanation
        bit_input = path.read_bytes()
        # One outlier forces eight-byte fixed values and a 64-bit stream.
        sparse = bit_input[:10] + bytes.fromhex("01 01 01 01 11 00 00 01 05 03"
                                               " 01 01 01 02 01 03 01 04 08") + b"\xff" * 8
        path.write_bytes(sparse)
        winner = path.with_name("variable-winner.ddm")
        for option in ("--dry-run", "--explain", winner):
            report = run("optimize", path, option)
            assert report.returncode == 0 and report.stdout.splitlines() == [
                "Selected layout: variable", "Fixed bytes: 61", "RLE bytes: 43",
                "Bit-packed bytes: 61", "Variable bytes: 37", "Encoded bytes: 37"], report
            assert path.read_bytes() == sparse
            if option != winner:
                assert not winner.exists()
        assert winner.read_bytes() == sparse

        # One run of 99,999 values in a 34-byte document.
        compact = bytes.fromhex("44 44 4d 00 01 01 03 00 01 01 03 01 01 01 13 00 00 00 00"
                                " 07 9f 86 01 03 01 00 00 9f 86 01 01 00 00 2a")
        path.write_bytes(compact)
        output = path.with_name("one-run.ddm")
        for option in ("--dry-run", "--explain", output):
            report = run("optimize", path, option)
            assert report.returncode == 0 and report.stdout.splitlines() == [
                "Selected layout: rle", "Fixed bytes: 100026", "RLE bytes: 34",
                "Bit-packed bytes: 75025", "Variable bytes: 400020", "Encoded bytes: 34"], report
            assert path.read_bytes() == compact
        assert output.read_bytes() == compact
        for existing in (winner, path):
            refused = run("optimize", path, existing)
            assert refused.returncode == 1 and "destination_exists" in refused.stderr, refused
            assert winner.read_bytes() == sparse and path.read_bytes() == compact

        prefix = bit_input[:18]
        for suffix in ("07 04 00 03 04 00 01 00 01 00 01 01 00 01 00 02"
                       " 01 00 01 00 07 01 00 01 00 04",
                       "09 04 00 03 04 00 01 00 04 01 00 07 01 00 02 01 00 01 03 02 01 00"):
            path.write_bytes(prefix + bytes.fromhex(suffix))
            explain = run("optimize", path, "--explain")
            assert explain.returncode == 0 and explain.stdout == explanation.stdout, explain
            destination = path.with_name("optimized-" + suffix[:2] + ".ddm")
            written = run("optimize", path, destination)
            assert written.returncode == 0 and written.stdout == explanation.stdout, written
            assert destination.read_bytes() == bytes.fromhex(
                "44 44 4D 00 01 01 03 00 01 01 01 01 01 01 11 00 00 08 04 03 03 D1 09")
            assert path.read_bytes() == prefix + bytes.fromhex(suffix)
        # The second UINT is empty and unreferenced. Optimization must validate it.
        path.write_bytes(prefix + bytes.fromhex("09 01 00 03 02 00 01 00 01 00 00 00"))
        for flag in ("--explain", "--dry-run"):
            assert run("optimize", path, flag).returncode == 1
        rejected = path.with_name("invalid-dict.ddm")
        assert run("optimize", path, rejected).returncode == 1 and not rejected.exists()
        path.write_bytes(bit_input)
        target = path.with_name("optimized.ddm")
        assert run("optimize", path, target).returncode == 0
        assert run("element", target, 2).stdout == "UINT 1 bytes 07\n"
        path.write_bytes(variable)
        assert run("optimize", path, target).returncode == 1
        assert run("element", target, 2).stdout == "UINT 1 bytes 07\n"


        header = bytes.fromhex("44 44 4D 00 01 01 01 00 01 01 01 01 01 01 11 00 00")
        for suffix in ("01 00 05", "00 00"):
            path.write_bytes(header + bytes.fromhex(suffix))
            failed = run("optimize", path, target)
            assert failed.returncode == 1 and "unsupported_feature" in failed.stderr, failed
            assert run("element", target, 2).stdout == "UINT 1 bytes 07\n"
        path.write_bytes(header + bytes.fromhex("01 00 03"))
        assert run("optimize", path, "--dry-run").returncode == 0
        path.write_bytes(variable)

        snapshot = path.with_name("snapshot.ddm")
        result = run("snapshot", path, snapshot)
        assert result.returncode == 0, result
        assert path.read_bytes() == snapshot.read_bytes()
        assert "destination_exists" in run("snapshot", target, snapshot).stderr
        delta = path.with_name("change.ddm")
        restored = path.with_name("restored.ddm")
        result = run("delta-create", path, target, delta)
        streamed = path.with_name("streamed.ddm")
        stream_result = run("delta-create", path, target, streamed, "--stream")
        if "provider_unavailable" in result.stderr:
            assert result.returncode == 1 and not delta.exists(), result
            assert "provider_unavailable" in stream_result.stderr and not streamed.exists(), stream_result
        else:
            assert result.returncode == 0, result
            assert stream_result.returncode == 0, stream_result
            stream_output = path.with_name("stream-output.ddm")
            stream_apply = run("delta-apply", path, streamed, stream_output)
            assert stream_apply.returncode == 0, stream_apply
            assert stream_output.read_bytes() == target.read_bytes()
            assert "DeltaDDM" in run("validate", delta).stdout
            applied = run("delta-apply", path, delta, restored)
            assert applied.returncode == 0, applied
            assert restored.read_bytes() == target.read_bytes()
            reverse = path.with_name("reverse.ddm")
            compacted = path.with_name("compacted.ddm")
            result = run("delta-create", target, path, reverse)
            assert result.returncode == 0, result
            result = run("delta-compact", path, compacted, delta, reverse)
            assert result.returncode == 0, result
            assert compacted.read_bytes() == path.read_bytes()


        blob = bytes.fromhex("44 44 4D 00 01 01 10 00 01 01 01 01 01 01 11 00 00 0A 01"
                             " 00 09 09 83 92 06 E3 31 32 33 34 35 36 37 38 39")
        path.write_bytes(blob)
        assert run("blob-range", path, 1, 3).stdout == "BYTES 3 bytes 32 33 34\n"
        extract = subprocess.run([sys.argv[1], "blob-extract", str(path), "1", "8"], capture_output=True)
        assert extract.returncode == 0 and extract.stdout == b"23456789", extract
        corrupt = bytearray(blob)
        corrupt[-1] ^= 1
        path.write_bytes(corrupt)
        damaged_range = run("blob-range", path, 1, 3)
        assert damaged_range.returncode == 1 and not damaged_range.stdout and "integrity_failure" in damaged_range.stderr
        failure = run("blob-extract", path, 1, 8)
        assert failure.returncode == 1 and failure.stdout == "" and "integrity_failure" in failure.stderr


if __name__ == "__main__":
    main()
