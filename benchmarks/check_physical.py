# SPDX-License-Identifier: LGPL-3.0-only
"""Check physical ranges independently using logical ordering and tile sorting."""

import argparse
import csv
import io
import itertools
import subprocess


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def oracle(family, width, pattern):
    ordinals = range(143)
    logical = 143 * width
    if family == "inline":
        lengths = [(0, width, i % (width + 1), (i % 2) * width)[pattern] for i in ordinals]
        ranges = [(1, i * width, n) for i, n in enumerate(lengths)]
        return sum(lengths), logical, 143, ranges
    if family == "sparse":
        stored = ([], list(range(0, 143, 17)), [i for i in ordinals if i % 26 < 13],
                  list(ordinals))[pattern]
        ranges = [(1, stored.index(i) * width, width) if i in stored else (0, 0, 0)
                  for i in ordinals]
        return logical, len(stored) * width, len(stored), ranges
    h, w = ((1, 1), (3, 5), (6, 2), (32, 32))[pattern]
    order = sorted(ordinals, key=lambda i: (i // 13 // h, i % 13 // w))
    return logical, logical, 0, [(1, order.index(i) * width, width) for i in ordinals]


def check(program):
    for args in ([], ["0"], ["-1"], ["21"], ["1x"], ["1", "2"], ["99999999999"]):
        result = subprocess.run([program, *args], capture_output=True, timeout=10)
        require(result.returncode == 1 and not result.stdout and b"usage:" in result.stderr, args)
    data = subprocess.check_output([program, "3"], text=True, timeout=120)
    rows = list(csv.reader(io.StringIO(data)))
    require(len(rows) == 109 and len(rows[0]) == 13, "CSV dimensions")
    expected = set(itertools.product("123", ("inline", "sparse", "tiled"), ("1", "4", "17"), "0123"))
    descriptors, units = set(), set()
    for row in rows[1:]:
        require(len(row) == 13 and all(x.isdecimal() for x in row[2:12]), row[:12])
        expected.remove(tuple(row[:4]))
        logical, payload, entries, ranges = oracle(row[1], int(row[2]), int(row[3]))
        require(row[12] == "".join(f"{s}:{o}:{n}|" for s, o, n in ranges), row[:4])
        require(list(map(int, row[4:6])) == [logical, payload], row[:6])
        context, descriptor, retained = map(int, row[6:9])
        if entries:
            require(context > 0 and context % entries == 0, row[:9])
            units.add(context // entries)
        else:
            require(context == 0, row[:9])
        require(descriptor > 0 and retained == payload + context + descriptor, row[:9])
        descriptors.add(descriptor)
    require(not expected and len(descriptors) == len(units) == 1, "coverage or ABI inconsistency")
    return sorted(row[:9] + row[12:] for row in rows[1:])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("enabled")
    parser.add_argument("disabled")
    programs = parser.parse_args()
    require(check(programs.enabled) == check(programs.disabled), "build metrics differ")
    print("108 matching rows and seven invalid invocations per build")
