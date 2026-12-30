# SPDX-License-Identifier: LGPL-3.0-only
"""Check the ordered pipeline benchmark with both providers on or both off."""

import argparse
import csv
import io
import itertools
import subprocess


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program")
    parser.add_argument("providers", choices=["ON", "OFF"])
    args = parser.parse_args()
    for invalid in ([], ["0"], ["-1"], ["21"], ["1x"], ["1", "2"], ["99999999999"]):
        result = subprocess.run([args.program, *invalid], capture_output=True, timeout=10)
        require(result.returncode == 1 and not result.stdout and b"usage:" in result.stderr, invalid)

    data = subprocess.check_output([args.program, "3"], text=True, timeout=120)
    rows = list(csv.reader(io.StringIO(data)))
    require(len(rows) == 301 and len(rows[0]) == 14, "unexpected CSV dimensions")
    expected = set(itertools.product(
        ("1", "2", "3"), ("constant", "runs", "scattered", "increasing", "noise"),
        ("opaque", "frame_bitpack", "delta_bitpack", "dictionary", "rle"),
        ("plain", "zstd", "aes_gcm", "zstd_aes_gcm")))
    inner_sizes = {}
    for row in rows[1:]:
        require(len(row) == 14, row)
        expected.remove(tuple(row[:4]))
        _, distribution, start, wrapper, status, *metrics = row
        if args.providers == "OFF" and wrapper != "plain":
            require(status == "unavailable" and not any(metrics), row)
            continue
        require(status == "ok" and all(x.isdecimal() for x in metrics), row)
        logical, inner, stored, control, slack, retained, *_ = map(int, metrics)
        require(logical == 8216 and min(inner, stored, control) > 0, row)
        require(retained == stored + slack + control, row)
        require(inner_sizes.setdefault((distribution, start), inner) == inner, row)
        if "zstd" not in wrapper:
            require(inner == stored, row)
        if start == "opaque":
            require(inner == logical, row)
        if distribution == "constant" and start == "rle":
            require(inner == 8 + 2, row)  # one slot and a two-byte repeat count
    require(not expected, expected)
    print("300 combinations and seven invalid invocations checked")


if __name__ == "__main__":
    main()
