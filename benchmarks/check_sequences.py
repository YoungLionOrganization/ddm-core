# SPDX-License-Identifier: LGPL-3.0-only
"""Rebuild the complete sequence documents independently."""

import argparse
import csv
import io
import itertools
import subprocess


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def word(n):
    return n.to_bytes(2, "little")


def oracle(kind, profile, mode):
    numbers = [{"zero": 0, "runs": i // 13 * 257, "repeat": i * 7 % 11 * 37,
                "mixed": (i + 1) * 256 ** (i // 3 % 8), "wide": 2**64 - 1 - i}[kind]
               for i in range(67)]
    values = [n.to_bytes(max(1, (n.bit_length() + 7) // 8), "little") for n in numbers]
    logical = sum(map(len, values))
    payload, index = logical, 0
    doc = bytearray(b"DDM\0\1\1") + bytes([profile, 0, 2, 2, 2, 2, 2, 1]) + word(18) + word(0)
    doc += bytes([mode]) + word(len(values))
    if mode:
        doc += word(3)
    if mode in (0, 1):
        for v in values:
            doc += (word(3) if not mode else b"") + word(len(v)) + v
    elif mode == 2:
        width = max(map(len, values))
        doc += word(width) + b"".join(v.ljust(width, b"\0") for v in values)
        payload = width * len(values)
    elif mode in (3, 7):
        groups = [list(g) for _, g in itertools.groupby(values, len if mode == 3 else None)]
        doc += word(len(groups))
        payload = 0
        for group in groups:
            part = group[0] if mode == 7 else b"".join(group)
            doc += word(len(group)) + word(len(group[0])) + part
            payload += len(part)
    elif mode == 4:
        offsets = list(itertools.accumulate(map(len, values), initial=0))
        index = 2 * len(offsets)
        doc += b"\0" + b"".join(map(word, offsets)) + b"".join(values)
    elif mode == 8:
        bits = max(1, max(numbers).bit_length())
        payload = (bits * len(values) + 7) // 8
        stream = sum(n << (i * bits) for i, n in enumerate(numbers))
        doc += bytes([bits]) + stream.to_bytes(payload, "little")
    elif mode == 9:
        entries = list(dict.fromkeys(values))
        payload, index = sum(map(len, entries)), 2 * len(values)
        doc += word(len(entries)) + b"".join(word(len(v)) + v for v in entries)
        doc += b"".join(word(entries.index(v)) for v in values)
    return [logical, payload, index, len(doc) - payload - index, len(doc)], doc.hex()


def check(program):
    for args in ([], ["0"], ["-1"], ["21"], ["1x"], ["1", "2"], ["99999999999"]):
        result = subprocess.run([program, *args], capture_output=True, timeout=10)
        require(result.returncode == 1 and not result.stdout and b"usage:" in result.stderr, args)
    data = subprocess.check_output([program, "3"], text=True, timeout=120)
    rows = list(csv.reader(io.StringIO(data)))
    require(len(rows) == 166 and len(rows[0]) == 15, "CSV dimensions")
    expected = {(sample, kind, profile, mode)
                for sample in ("1", "2", "3")
                for kind in ("zero", "runs", "repeat", "mixed", "wide")
                for profile, modes in (("1", "01234"), ("3", "123789"))
                for mode in modes}
    for row in rows[1:]:
        require(len(row) == 15 and all(x.isdecimal() for x in row[4:14]), row[:14])
        expected.remove(tuple(row[:4]))
        sizes, wire = oracle(row[1], int(row[2]), int(row[3]))
        require(list(map(int, row[4:9])) == sizes, (row[:9], sizes))
        require(row[14] == wire, row[:4])
    require(not expected, expected)
    return sorted(row[:9] + row[14:] for row in rows[1:])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("enabled")
    parser.add_argument("disabled")
    programs = parser.parse_args()
    require(check(programs.enabled) == check(programs.disabled), "build metrics differ")
    print("165 matching rows and seven invalid invocations per build")
