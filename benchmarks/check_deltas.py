# SPDX-License-Identifier: LGPL-3.0-only
"""Check packed delta streams with arbitrary precision integers."""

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


def oracle(kind, width, order, predictor, interval):
    mask = (1 << (width * 8)) - 1
    raw = []
    for i in range(67):
        if kind == "noise":
            raw.append(bytes((i * 73 + j * (47 + i)) % 256 for j in range(width)))
        else:
            n = {"constant": 7, "ramp": i, "quadratic": i ** 2, "extremes": mask * (i % 2)}[kind]
            raw.append((n & mask).to_bytes(width, "little"))
    values = [int.from_bytes(x, "little", signed=order == "signed") for x in raw]
    changes = []
    steps = 0
    for start in range(0, len(values), interval):
        block = values[start:start + interval]
        steps += len(block) * (len(block) - 1) // 2
        slope = 0
        for a, b in zip(block, block[1:]):
            changes.append(b - a - slope)
            if predictor == 2:
                slope = b - a
    bits = max([1] + [abs(x).bit_length() for x in changes])
    streams = (b"".join(raw[::interval]), pack([x < 0 for x in changes], 1),
               pack(list(map(abs, changes)), bits))
    return bits, steps, streams


def check(program):
    for args in ([], ["0"], ["-1"], ["21"], ["1x"], ["1", "2"], ["99999999999"]):
        result = subprocess.run([program, *args], capture_output=True, timeout=10)
        require(result.returncode == 1 and not result.stdout and b"usage:" in result.stderr, args)
    data = subprocess.check_output([program, "3"], text=True, timeout=120)
    rows = list(csv.reader(io.StringIO(data)))
    require(len(rows) == 721 and len(rows[0]) == 23, "CSV dimensions")
    expected = set(itertools.product(("1", "2", "3"),
                                    ("constant", "ramp", "quadratic", "extremes", "noise"),
                                    ("1", "8", "17"), ("unsigned", "signed"), ("1", "2"),
                                    ("1", "2", "16", "128")))
    sizes = {}
    for row in rows[1:]:
        require(len(row) == 23 and all(x.isdecimal() for x in row[4:20]), row)
        expected.remove(tuple(row[:6]))
        width, predictor, interval = map(int, (row[2], row[4], row[5]))
        bits, steps, streams = oracle(row[1], width, row[3], predictor, interval)
        require(row[20:] == [s.hex() for s in streams], row[:6])
        lengths = list(map(len, streams))
        require(list(map(int, row[6:11])) == [67 * width, bits, *lengths], row[:11])
        plan, scratch, retained, maximum, replay = map(int, row[11:16])
        require(plan > 0 and sizes.setdefault(predictor, plan) == plan, row[:16])
        require(scratch == predictor * width and retained == plan + sum(lengths), row[:16])
        require(maximum == min(66, interval - 1) and replay == steps, row[:16])
    require(not expected, expected)
    return sorted(row[:16] + row[20:] for row in rows[1:])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("enabled")
    parser.add_argument("disabled")
    programs = parser.parse_args()
    require(check(programs.enabled) == check(programs.disabled), "build metrics differ")
    print("720 matching rows and seven invalid invocations per build")
