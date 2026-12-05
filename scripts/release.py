# SPDX-License-Identifier: GPL-3.0-only

"""Validate the release manifest and stage a source release for the exact commit."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


RELEASE_PROFILES = (
    "StandardDDM", "SchemaDDM", "PackedDDM", "ContainerDDM", "ImmutableDDM",
    "DeltaDDM", "LazyDDM", "MappedDDM", "BlobDDM",
)


def load_manifest():
    metadata = json.loads(Path("release/release.json").read_text(encoding="utf-8"))
    version = metadata["version"]
    if not re.fullmatch(r"(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)", version, re.ASCII):
        raise SystemExit("version must be a numeric SemVer triplet")
    notes = Path("release/notes") / f"v{version}.md"
    if metadata["notes"] != notes.as_posix() or not notes.read_text(encoding="utf-8").strip():
        raise SystemExit("release notes must match the manifest version")
    if type(metadata["prerelease"]) is not bool or not metadata["title"].strip():
        raise SystemExit("invalid title or prerelease flag")
    return metadata


def verify_report(metadata, sha):
    path = metadata["conformance_report"]
    if not path:
        raise SystemExit("release requires a reviewed conformance report")
    report_path = Path(path)
    if report_path.is_absolute() or ".." in report_path.parts:
        raise SystemExit("conformance report path must be relative to the repository")
    stored = subprocess.run(
        ["git", "show", f"{sha}:{report_path.as_posix()}"], capture_output=True, text=True, check=False,
    )
    if stored.returncode != 0:
        raise SystemExit("the release commit must contain the reviewed conformance report")
    try:
        report = json.loads(stored.stdout)
    except ValueError as error:
        raise SystemExit(f"invalid conformance report JSON: {error}") from error
    if report["version"] != metadata["version"]:
        raise SystemExit("conformance report version differs from release version")
    for key in ("core_commit", "spec_commit", "conformance_commit"):
        if not re.fullmatch(r"[a-f0-9]{40}|[a-f0-9]{64}", report[key]):
            raise SystemExit(f"invalid full revision in {key}")
    # The report can be committed after the tested code. Release-only edits
    # may update metadata and notes without invalidating the tested tree.
    subprocess.run(["git", "merge-base", "--is-ancestor", report["core_commit"], sha], check=True)
    subprocess.run([
        "git", "diff", "--exit-code", report["core_commit"], sha, "--", ".", ":(exclude)release/**",
    ], check=True)
    missing = [profile for profile in RELEASE_PROFILES if report["results"].get(profile) != "pass"]
    if missing:
        raise SystemExit("missing passing conformance results for " + ", ".join(missing))


def stage(metadata, sha, output, *, candidate=False):
    if not candidate:
        verify_report(metadata, sha)
    tag = f'v{metadata["version"]}'
    if candidate:
        tag += f"-candidate-{sha[:12]}"
    prefix = f"ddm-core-{tag}"
    output.mkdir(parents=True, exist_ok=True)
    archives = [output / f"{prefix}.{extension}" for extension in ("tar.gz", "zip")]
    for archive in archives:
        subprocess.run(["git", "archive", f"--prefix={prefix}/", "-o", str(archive), sha], check=True)
    sums = [f"{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n" for archive in archives]
    (output / "SHA256SUMS").write_text("".join(sums), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=("check", "gate", "stage", "candidate", "readiness"))
    parser.add_argument("--output", type=Path, default=Path("dist/release"))
    args = parser.parse_args()
    metadata = load_manifest()
    if args.action != "check":
        sha = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
        if args.action == "readiness":
            if not metadata["conformance_report"]:
                print("candidate")
                return
            verify_report(metadata, sha)
            print("release")
            return
        if args.action == "gate":
            verify_report(metadata, sha)
        else:
            stage(metadata, sha, args.output, candidate=args.action == "candidate")
    print(f'ddm-core v{metadata["version"]}')


if __name__ == "__main__":
    main()
