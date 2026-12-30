# SPDX-License-Identifier: LGPL-3.0-only
"""Check VARINT lengths with arbitrary precision integers."""

import argparse
import csv
import io
import itertools
import subprocess


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def encoded_size(kind, width, order):
    bits = width * 8
    total = 0
    powers = list(range(7, bits, 7))
    if powers[-1] != bits - 1:
        powers.append(bits - 1)
    # The generator rounds the number of groups up, repeating the sign
    # boundary when the last group has only one bit.
    if bits % 7 == 1:
        powers.append(bits - 1)
    for i in range(257):
        if kind == "small":
            value = i % 128
        elif kind == "near_zero":
            value = i // 2 % 128
            if i % 2:
                value = ~value
        elif kind == "edges":
            value = (1 << powers[i // 2 % len(powers)]) - i % 2
        else:
            raw = bytes((i * 73 + j * (47 + i)) % 256 for j in range(width))
            value = int.from_bytes(raw, "little")
        value %= 1 << bits
        if order == "zigzag":
            value = 2 * value if value < 1 << (bits - 1) else 2 * ((1 << bits) - value) - 1
        total += max(1, (value.bit_length() + 6) // 7)
    return total


def check(program):
    for args in ([], ["0"], ["-1"], ["21"], ["1x"], ["1", "2"], ["99999999999"]):
        result = subprocess.run([program, *args], capture_output=True, timeout=10)
        require(result.returncode == 1 and not result.stdout and b"usage:" in result.stderr, args)
    data = subprocess.check_output([program, "3"], text=True, timeout=120)
    rows = list(csv.reader(io.StringIO(data)))
    require(len(rows) == 217 and len(rows[0]) == 18, "CSV dimensions")
    expected = set(itertools.product(("1", "2", "3"), ("small", "near_zero", "edges", "noise"),
                                    ("1", "8", "17"), ("unsigned", "zigzag"), ("1", "16", "512")))
    sizes = set()
    for row in rows[1:]:
        require(len(row) == 18 and all(x.isdecimal() for x in row[4:]), row)
        expected.remove(tuple(row[:5]))
        width, stride = int(row[2]), int(row[4])
        logical, encoded, plan, index, retained, maximum, skipped = map(int, row[5:12])
        require(logical == 257 * width and encoded == encoded_size(row[1], width, row[3]), row)
        offsets = len(range(0, 257, stride))
        require(index > 0 and index % offsets == 0 and plan > 0, row)
        sizes.add((plan, index // offsets))
        require(retained == encoded + plan + index, row)
        blocks, rest = divmod(257, stride)
        require(maximum == min(256, stride - 1), row)
        require(skipped * 2 == blocks * stride * (stride - 1) + rest * (rest - 1), row)
    require(not expected and len(sizes) == 1, "missing cases or varying metadata")
    return sorted(row[:12] for row in rows[1:])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("enabled")
    parser.add_argument("disabled")
    programs = parser.parse_args()
    require(check(programs.enabled) == check(programs.disabled), "build metrics differ")
    print("216 matching rows and seven invalid invocations per build")
