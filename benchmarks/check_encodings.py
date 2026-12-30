# SPDX-License-Identifier: LGPL-3.0-only
"""Build and verify the eight 5.1.9 benchmark families on a single-config generator."""

import argparse
from pathlib import Path
import subprocess
import sys


HERE = Path(__file__).resolve().parent
FAMILIES = ("pipeline", "capacity", "prefix", "varint", "deltas", "bits", "sequences", "physical")


def run(*args):
    subprocess.run(args, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_root", type=Path, help="parent for dedicated ON and OFF build trees")
    args = parser.parse_args()
    builds = [args.build_root.resolve() / mode for mode in ("ON", "OFF")]
    for build in builds:
        mode = build.name
        run("cmake", "-S", HERE.parent, "-B", build, "-DCMAKE_BUILD_TYPE=Release",
            "-DDDM_BUILD_TESTS=ON", "-DDDM_BUILD_BENCHMARKS=ON",
            f"-DDDM_WITH_ZSTD={mode}", f"-DDDM_WITH_OPENSSL={mode}")
        run("cmake", "--build", build, "--parallel", "4", "--target",
            *("ddm-bench-" + name for name in FAMILIES))
        run("ctest", "--test-dir", build, "--output-on-failure", "--no-tests=error",
            "-R", "^(pipeline|capacity|prefix|varint|delta|bits|sequences|physical)-benchmark$")
    for name in FAMILIES:
        checker = HERE / f"check_{name}.py"
        programs = [build / f"ddm-bench-{name}" for build in builds]
        print(f"Checking {name}", flush=True)
        if name == "pipeline":
            for program in programs:
                run(sys.executable, checker, program, program.parent.name)
        else:
            run(sys.executable, checker, *programs)


if __name__ == "__main__":
    main()
