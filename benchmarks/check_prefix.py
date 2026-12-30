# SPDX-License-Identifier: LGPL-3.0-only
"""Check prefix costs using the known shared lengths of the input families."""

import argparse
import csv
import io
import itertools
import subprocess


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def costs(kind, mode, interval):
    logical = suffix = 0
    for i in range(131):
        if kind == "empty" or (kind == "duplicates" and i % 9 == 0):
            continue
        logical += 32
        suffix += 32
        if i % interval == 0:
            continue
        ref = i - 1 if mode == "previous" else i // interval * interval
        if kind == "duplicates" and ref % 9 and ref // 7 == i // 7:
            suffix -= 32
        if kind == "namespace" or (kind == "groups" and ref // 11 == i // 11):
            suffix -= 31
    blocks, rest = divmod(131, interval)
    steps = (blocks * interval * (interval - 1) + rest * (rest - 1)) // 2
    return blocks + bool(rest), min(interval - 1, 130), steps, logical, suffix


def check(program):
    for args in ([], ["0"], ["-1"], ["21"], ["1x"], ["1", "2"], ["99999999999"]):
        result = subprocess.run([program, *args], capture_output=True, timeout=10)
        require(result.returncode == 1 and not result.stdout and b"usage:" in result.stderr, args)
    data = subprocess.check_output([program, "3"], text=True, timeout=120)
    rows = list(csv.reader(io.StringIO(data)))
    require(len(rows) == 121 and len(rows[0]) == 18, "CSV dimensions")
    expected = set(itertools.product(("1", "2", "3"),
                                    ("empty", "duplicates", "namespace", "groups", "noise"),
                                    ("anchor", "previous"), ("1", "8", "32", "256")))
    sizes = set()
    for row in rows[1:]:
        require(len(row) == 18 and all(x.isdecimal() for x in row[3:]), row)
        expected.remove(tuple(row[:4]))
        metrics = costs(row[1], row[2], int(row[3]))
        require(tuple(map(int, row[4:9])) == metrics, row)
        records, control, scratch, retained = map(int, row[9:13])
        require(records > 0 and records % 131 == 0 and control > 0, row)
        require(scratch == (0 if row[1] == "empty" else 32), row)
        require(retained == records + control + metrics[-1], row)
        sizes.add((records, control))
    require(not expected and len(sizes) == 1, "missing cases or varying metadata")
    return sorted(row[:13] for row in rows[1:])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("enabled")
    parser.add_argument("disabled")
    programs = parser.parse_args()
    require(check(programs.enabled) == check(programs.disabled), "build metrics differ")
    print("120 matching rows and seven invalid invocations per build")
