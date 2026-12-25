# SPDX-License-Identifier: LGPL-3.0-only
"""Exercise the last 1.0-only Core reader and writer against an installed CLI."""

from pathlib import Path
import subprocess
import sys
import tempfile

LEGACY = "9f97a9464b83036fbf318b346c92454794e3258ccc7fa81506ab0a5531f16e9c"
ROOT = Path(__file__).resolve().parents[1]


def build(directory):
    # Only compile the selected sources. No historical build scripts are run.
    for name in ("include/ddm/document.hpp", "include/ddm/binary.hpp", "include/ddm/writer.hpp",
                 "src/binary.cpp", "src/document.cpp", "src/writer.cpp", "tools/ddm-inspect.cpp"):
        path = directory / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(subprocess.check_output(["git", "cat-file", "blob", f"{LEGACY}:{name}"], cwd=ROOT))
    compiler = ["c++", "-std=c++20", "-Iinclude"]
    subprocess.run([*compiler, "-c", "src/binary.cpp", "src/document.cpp"], cwd=directory, check=True)
    for tool, sources in (("reader", ["tools/ddm-inspect.cpp"]),
                          ("writer", ["src/writer.cpp", ROOT / "tests/legacy_writer.cpp"])):
        subprocess.run([*compiler, *sources, "document.o", "binary.o", "-o", tool], cwd=directory, check=True)


def expect(*args, status=0, stdout=None, stderr=""):
    result = subprocess.run(args, capture_output=True, text=True, timeout=15)
    if result.returncode != status or result.stderr != stderr or (stdout is not None and result.stdout != stdout):
        raise SystemExit(f"unexpected compatibility result: {result}")


def check(current, directory):
    old = directory / "reader"
    source = directory / "legacy.ddm"
    wide = directory / "wide.ddm"
    upgraded = directory / "upgraded.ddm"
    expect(directory / "writer", source)
    expected = bytes.fromhex("44444d00 01000100 01010101 01001500 0101030161 0101012a")
    if source.read_bytes() != expected:
        raise SystemExit("legacy writer differs from the pinned 25-byte UINT control")
    expect(current, "reencode-widths", source, wide, "2", "2", "2", "2", "2")
    if wide.read_bytes() != bytes.fromhex(
            "44444d00 01000100 02020202 02001900 010001000300010061 0100010001002a"):
        raise SystemExit("1.0 width conversion changed the logical fixture")
    for reader in (old, current):
        for path in (source, wide):
            expect(reader, "validate", path)
            expect(reader, "field", path, "1", stdout="UINT 1 bytes 2a\n")
    expect(current, "convert", source, upgraded)
    if upgraded.read_bytes() != expected[:5] + bytes([1]) + expected[6:] or source.read_bytes() != expected:
        raise SystemExit("upgrade must change only the output minor version")
    expect(current, "field", upgraded, "1", stdout="UINT 1 bytes 2a\n")
    expect(old, "validate", upgraded, status=1, stdout="", stderr="unsupported_feature at byte 4\n")
    print(f"StandardDDM version skew passed against Core {LEGACY}")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        build(Path(tmp))
        check(Path(sys.argv[1]).resolve(), Path(tmp))
