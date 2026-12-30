# SPDX-License-Identifier: LGPL-3.0-only
"""Compare capacity benchmark outputs from two builds on the same ABI."""

import argparse
import csv
import io
import subprocess


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def expected_rows():
    edges = [7, 8, 9, 15, 16, 17, 31, 32, 33, 48, 49]
    sizes = {
        "empty": [0] * 97,
        "small": (list(range(9)) * 11)[:97],
        "edges": (edges * 9)[:97],
        "large": list(range(64, 129)) + list(range(64, 96)),
        "outliers": (list(range(7)) * 14)[:97],
    }
    for i in (0, 43, 86):
        sizes["outliers"][i] = 513
    for kind, lengths in sizes.items():
        policies = [("fixed", max(1, max(lengths)), 0), ("whole", 8, 0),
                    ("whole", 32, 0), ("chunked", 8, 16), ("chunked", 32, 16)]
        for policy, width, chunk in policies:
            external = [n for n in lengths if n > width]
            tail = sum(external)
            if chunk:
                tail += sum(-n % chunk for n in external)
            for sample in ("1", "2", "3"):
                yield (sample, kind, policy), (width, chunk, len(external),
                                              sum(lengths), 97 * width, tail)


def check(program):
    for args in ([], ["0"], ["-1"], ["21"], ["1x"], ["1", "2"], ["99999999999"]):
        result = subprocess.run([program, *args], capture_output=True, timeout=10)
        require(result.returncode == 1 and not result.stdout and b"usage:" in result.stderr, args)
    data = subprocess.check_output([program, "3"], text=True, timeout=120)
    rows = list(csv.reader(io.StringIO(data)))
    require(len(rows) == 76 and len(rows[0]) == 19, "CSV dimensions")
    expected = set(expected_rows())
    sizes = set()
    for row in rows[1:]:
        require(len(row) == 19 and all(x.isdecimal() for x in row[3:]), row)
        fields = tuple(map(int, row[3:9]))
        expected.remove((tuple(row[:3]), fields))
        logical, slots, tail = fields[3:]
        records, unused, stored, control = map(int, row[9:13])
        require(records > 0 and records % 97 == 0 and control > 0, row)
        require(unused == slots + tail - logical and stored == records + slots + tail, row)
        sizes.add((records, control))
    require(not expected and len(sizes) == 1, "missing cases or varying metadata")
    return sorted(row[:13] for row in rows[1:])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("enabled")
    parser.add_argument("disabled")
    programs = parser.parse_args()
    require(check(programs.enabled) == check(programs.disabled), "build metrics differ")
    print("75 matching rows and seven invalid invocations per build")
