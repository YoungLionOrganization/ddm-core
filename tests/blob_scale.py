# SPDX-License-Identifier: LGPL-3.0-only
"""Linux DDM-03 benchmark and fault checks, 2026-12-25."""
import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("corpus", type=Path)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("enabled", type=Path)
    parser.add_argument("disabled", type=Path)
    args = parser.parse_args()
    sys.path.insert(0, str(args.corpus / "tools"))
    from blob_cases import sparse
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        if shutil.disk_usage(root).free < 512 << 20:
            raise SystemExit("need 512 MiB free on a sparse volume")
        sparse(root / "raw")
        for mode in ("zstd", "auth"):
            subprocess.run([args.enabled, mode, root / mode, "0"], check=True)
        for binary, workers in [(args.baseline, "1"), (args.enabled, "1"), (args.enabled, "4")]:
            for mode in ("zstd", "auth", "raw"):
                subprocess.run([binary, mode, root / mode, workers], check=True)
        for mode in ("auth", "zstd"):
            path = root / mode
            subprocess.run([args.enabled, "check", path, "4"], check=True)
            subprocess.run([args.disabled, "absent", path, "4"], check=True)
            fault = root / "fault"
            shutil.copyfile(path, fault)
            with fault.open("r+b") as stream:
                stream.truncate(path.stat().st_size - 1)
            subprocess.run([args.enabled, "short", fault, "4"], check=True)
        shutil.copyfile(root / "auth", fault)
        with fault.open("r+b") as stream:
            tag = 86 + 64 * (1048576 + 39) - 16
            stream.seek(tag)
            original = stream.read(1)[0]
            stream.seek(tag)
            stream.write(bytes([original ^ 1]))
        for workers in ("1", "4"):
            subprocess.run([args.enabled, "broken", fault, workers], check=True)


if __name__ == "__main__":
    main()
