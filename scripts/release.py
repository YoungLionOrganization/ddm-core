# SPDX-License-Identifier: LGPL-3.0-only

"""Validate the release manifest and stage a source release for the exact commit."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess


RELEASE_PROFILES = (
    "StandardDDM", "SchemaDDM", "PackedDDM", "ContainerDDM", "ImmutableDDM",
    "DeltaDDM", "LazyDDM", "MappedDDM", "BlobDDM",
)


def read_file(path, sha):
    if sha is None:
        try:
            return Path(path).read_bytes()
        except OSError as error:
            raise SystemExit(f"cannot read {path}: {error}") from error
    stored = subprocess.run(["git", "cat-file", "blob", f"{sha}:{path}"], capture_output=True)
    if stored.returncode:
        raise SystemExit(f"release commit must contain {path}")
    return stored.stdout


def parse_object(data, label):
    def unique_keys(pairs):
        values = dict(pairs)
        if len(values) != len(pairs):
            raise ValueError("duplicate JSON key")
        return values

    try:
        value = json.loads(data.decode("utf-8"), object_pairs_hook=unique_keys)
    except ValueError as error:
        raise SystemExit(f"invalid {label} JSON: {error}") from error
    if not isinstance(value, dict):
        raise SystemExit(f"{label} must be a JSON object")
    return value


def nonempty(value):
    return isinstance(value, str) and bool(value.strip())


def load_manifest(sha=None):
    metadata = parse_object(read_file("release/release.json", sha), "manifest")
    version = metadata.get("version")
    if not nonempty(version) or not re.fullmatch(r"(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)", version, re.ASCII):
        raise SystemExit("version must be a numeric SemVer triplet")
    notes = f"release/notes/v{version}.md"
    try:
        body = read_file(notes, sha).decode("utf-8")
    except UnicodeDecodeError as error:
        raise SystemExit("release notes must be UTF-8") from error
    if metadata.get("notes") != notes or not body.strip():
        raise SystemExit("release notes must match the manifest version")
    if type(metadata.get("prerelease")) is not bool or not nonempty(metadata.get("title")):
        raise SystemExit("invalid title or prerelease flag")
    if "conformance_report" not in metadata:
        raise SystemExit("manifest must specify conformance_report")
    path = metadata["conformance_report"]
    if path is not None:
        if (not nonempty(path) or Path(path).is_absolute() or ".." in Path(path).parts
                or "\x00" in path or Path(path).as_posix() != path):
            raise SystemExit("conformance report path must be relative to the repository")
    return metadata


def load_pins(sha):
    pins = parse_object(read_file("scripts/conformance.json", sha), "conformance pins")
    for key in ("spec_commit", "conformance_commit"):
        value = pins.get(key)
        if not nonempty(value) or not re.fullmatch(r"[a-f0-9]{40}|[a-f0-9]{64}", value):
            raise SystemExit(f"invalid pinned revision in {key}")
    return pins


def layout_claims(report):
    rows = report.get("layout_results")
    if not isinstance(rows, list):
        raise SystemExit("missing layout_results array")
    layouts = set()
    claims = {}
    for row in rows:
        if not isinstance(row, dict) or row.get("result") != "pass":
            raise SystemExit("every claimed layout needs a passing result")
        key = tuple(row.get(field) for field in ("profile", "version", "layout"))
        if not all(map(nonempty, key)) or key[0] not in RELEASE_PROFILES or key in layouts:
            raise SystemExit("invalid or duplicate profile/version/layout")
        layouts.add(key)
        cases = row.get("cases")
        if not isinstance(cases, list) or not cases:
            raise SystemExit(f"no cases for {key}")
        for case in cases:
            if not nonempty(case) or case in claims:
                raise SystemExit("invalid or repeated case in layout_results")
            claims[case] = key
    missing = set(RELEASE_PROFILES) - {key[0] for key in layouts}
    if missing:
        raise SystemExit(f"missing layout results for {sorted(missing)}")
    return claims


def observable_success(assertion):
    # Provider coverage and the actual observations are audited separately.
    status = assertion.get("exit")
    command = assertion.get("command")
    stream = assertion.get("authenticated_stream")
    if (type(status) is not int or status != 0 or not isinstance(command, list)
            or not command or not nonempty(command[0])):
        return False
    return (nonempty(assertion.get("stdout")) or nonempty(assertion.get("output_from"))
            or isinstance(assertion.get("output_mutations"), list)
            or (isinstance(stream, dict) and {"identity", "chunk_sizes", "plaintext"} <= stream.keys()))


def verify_corpus(path, claims, spec):
    # CI verifies the checkout revision and audits every assertion separately.
    corpus = parse_object(read_file(path, None), "corpus")
    if corpus.get("spec_revision") != spec:
        raise SystemExit("corpus specification differs from reviewed revision")
    approved = {}
    positive = set()
    seen = set()
    vectors = corpus.get("vectors")
    if not isinstance(vectors, list):
        raise SystemExit("invalid corpus vectors")
    for vector in vectors:
        if not isinstance(vector, dict) or not isinstance(vector.get("cases"), list):
            raise SystemExit("invalid corpus vector")
        for case in vector["cases"]:
            if not isinstance(case, dict) or not nonempty(case.get("id")) or case["id"] in seen:
                raise SystemExit("invalid or repeated corpus case")
            seen.add(case["id"])
            if vector.get("review") == "approved" and case["id"] in claims:
                assertions = case.get("assertions")
                if (not isinstance(assertions, list) or not assertions
                        or not all(isinstance(item, dict) for item in assertions)):
                    raise SystemExit(f"missing assertions for {case['id']}")
                if any(observable_success(item) for item in assertions):
                    positive.add(case["id"])
                approved[case["id"]] = (case.get("profile", vector.get("profile")),
                                        vector.get("version"), vector.get("layout"))
    for case, key in claims.items():
        if approved.get(case) != key:
            raise SystemExit(f"no matching approved corpus case {case} for {key}")
    missing = set(RELEASE_PROFILES) - {claims[case][0] for case in positive}
    if missing:
        raise SystemExit(f"no positive output evidence for {sorted(missing)}")


def verify_report(metadata, sha, corpus=None):
    path = metadata["conformance_report"]
    if path is None:
        raise SystemExit("release requires a reviewed conformance report")
    data = read_file(path, sha)
    if hashlib.sha256(data).hexdigest() != metadata.get("conformance_report_sha256"):
        raise SystemExit("missing or stale conformance_report_sha256 in release manifest")
    report = parse_object(data, "conformance report")
    if report.get("version") != metadata["version"]:
        raise SystemExit("conformance report version differs from release version")
    for key in ("core_commit", "spec_commit", "conformance_commit"):
        value = report.get(key)
        if not nonempty(value) or not re.fullmatch(r"[a-f0-9]{40}|[a-f0-9]{64}", value):
            raise SystemExit(f"invalid full revision in {key}")
    pins = load_pins(sha)
    for key in ("spec_commit", "conformance_commit"):
        if report[key] != pins[key]:
            raise SystemExit(f"reviewed {key} differs from the CI revision")
    if report.get("review") != "approved":
        raise SystemExit("conformance review must be approved")
    for key in ("reviewer", "compiler", "architecture"):
        if not nonempty(report.get(key)):
            raise SystemExit(f"missing or invalid {key} in conformance report")
    flags = report.get("build_flags")
    if not isinstance(flags, list) or not all(nonempty(flag) for flag in flags):
        raise SystemExit("build_flags must be an array of nonempty strings")
    results = report.get("results")
    scope = report.get("compatibility_scope")
    for profile in RELEASE_PROFILES:
        if not isinstance(results, dict) or results.get(profile) != "pass":
            raise SystemExit(f"missing passing conformance result for {profile}")
        if not isinstance(scope, dict) or not nonempty(scope.get(profile)):
            raise SystemExit(f"missing compatibility scope for {profile}")

    claims = layout_claims(report)
    if corpus is not None:
        verify_corpus(corpus, claims, report["spec_commit"])

    # Only release metadata and evidence may change after testing.
    tested = report["core_commit"]
    if len(tested) != len(sha) or subprocess.run(["git", "merge-base", "--is-ancestor", tested, sha]).returncode:
        raise SystemExit("tested core revision must be a full ancestor commit")
    if subprocess.run(["git", "diff", "--quiet", tested, sha, "--", ".", ":(exclude)release/**"]).returncode:
        raise SystemExit("release differs from tested core outside release/")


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
        # Git writes local DOS timestamps to ZIP and honors tar.umask for TAR.
        subprocess.run(["git", "-c", "tar.umask=0002", "archive", "-6", f"--prefix={prefix}/",
                        "-o", str(archive), sha], check=True, env={**os.environ, "TZ": "UTC0"})
    sums = [f"{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n" for archive in archives]
    (output / "SHA256SUMS").write_text("".join(sums), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=("pins", "check", "gate", "stage", "candidate", "readiness"))
    parser.add_argument("--output", type=Path, default=Path("dist/release"))
    parser.add_argument("--corpus", type=Path, help="cross-check reviewed cases against pinned fixtures/cases.json")
    args = parser.parse_args()
    if args.corpus is not None and args.action not in ("gate", "readiness"):
        parser.error("--corpus requires gate or readiness")
    sha = None
    if args.action != "check":
        sha = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
    if args.action in ("check", "pins"):
        pins = load_pins(sha)
        if args.action == "pins":
            for key in ("spec_commit", "conformance_commit"):
                print(f"{key}={pins[key]}")
            return
    metadata = load_manifest(sha)
    if sha is not None:
        if args.action == "readiness":
            if metadata["conformance_report"] is None:
                print("candidate")
                return
            verify_report(metadata, sha, args.corpus)
            print("release")
            return
        if args.action == "gate":
            verify_report(metadata, sha, args.corpus)
        else:
            stage(metadata, sha, args.output, candidate=args.action == "candidate")
    print(f'ddm-core v{metadata["version"]}')


if __name__ == "__main__":
    main()
