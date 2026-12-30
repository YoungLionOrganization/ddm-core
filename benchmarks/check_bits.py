# SPDX-License-Identifier: LGPL-3.0-only
"""Check packed integers and frame residuals with arbitrary precision integers."""

import argparse
import csv
import io
import itertools
import subprocess


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def pack(values, bits):
    stream = sum(value << (i * bits) for i, value in enumerate(values))
    return stream.to_bytes((len(values) * bits + 7) // 8, "little")


def oracle(kind, bits, mode):
    width = (bits + 7) // 8
    mask = (1 << bits) - 1
    values = []
    for i in range(67):
        if kind == "noise":
            raw = bytes((i * 73 + j * (47 + i)) % 256 for j in range(width))
        elif kind == "extremes":
            raw = bytes([255 * (i % 2)]) * width
        else:
            low = 85 if kind == "constant" else 80 + i % 13
            raw = bytes([low]) + bytes([85]) * (width - 1)
        value = int.from_bytes(raw, "little") & mask
        if mode == "signed" and value >= 1 << (8 * width - 1):
            value -= 1 << (8 * width)
        values.append(value)
    base = present = valid = b""
    if mode == "masked":
        present = pack([i % 7 != 0 for i in range(67)], 1)
        valid = pack([i % 7 >= 2 for i in range(67)], 1)
        values = [v if i % 7 >= 3 else 0 for i, v in enumerate(values)]
    if mode in ("signed", "unsigned"):
        low = min(values)
        base = low.to_bytes(width, "little", signed=mode == "signed")
        values = [v - low for v in values]
        bits = max(1, max(values).bit_length())
    return bits, (base, present, valid, pack(values, bits))


def check(program):
    for args in ([], ["0"], ["-1"], ["21"], ["1x"], ["1", "2"], ["99999999999"]):
        result = subprocess.run([program, *args], capture_output=True, timeout=10)
        require(result.returncode == 1 and not result.stdout and b"usage:" in result.stderr, args)
    data = subprocess.check_output([program, "3"], text=True, timeout=120)
    rows = list(csv.reader(io.StringIO(data)))
    require(len(rows) == 433 and len(rows[0]) == 20, "CSV dimensions")
    expected = set(itertools.product(("1", "2", "3"),
                                    ("constant", "cluster", "extremes", "noise"),
                                    "1 7 8 9 63 64 65 129 136".split(),
                                    ("direct", "masked", "unsigned", "signed")))
    controls = {}
    for row in rows[1:]:
        require(len(row) == 20 and all(x.isdecimal() for x in row[4:16]), row[:16])
        expected.remove(tuple(row[:4]))
        bits, mode = int(row[2]), row[3]
        packed_bits, streams = oracle(row[1], bits, mode)
        require(row[16:] == [s.hex() for s in streams], row[:4])
        base, present, valid, data = map(len, streams)
        require(list(map(int, row[4:9])) == [67 * ((bits + 7) // 8), packed_bits,
                                             data, base, present + valid], row[:9])
        control, retained = map(int, row[9:11])
        require(control > 0 and controls.setdefault(mode, control) == control, row[:11])
        require(retained == control + data + base + present + valid, row[:11])
    require(not expected and controls["signed"] == controls["unsigned"], expected)
    return sorted(row[:11] + row[16:] for row in rows[1:])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("enabled")
    parser.add_argument("disabled")
    programs = parser.parse_args()
    require(check(programs.enabled) == check(programs.disabled), "build metrics differ")
    print("432 matching rows and seven invalid invocations per build")
