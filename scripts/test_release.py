# SPDX-License-Identifier: LGPL-3.0-only
"""Exercise the release CLI against synthetic history in disposable repositories."""

import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().with_name("release.py")
PROFILES = ("StandardDDM", "SchemaDDM", "PackedDDM", "ContainerDDM", "ImmutableDDM",
            "DeltaDDM", "LazyDDM", "MappedDDM", "BlobDDM")


class ReleaseGate(unittest.TestCase):
    def git(self, *args):
        return subprocess.check_output(["git", *args], cwd=self.root, text=True).strip()

    def commit(self):
        self.git("add", "source", "release", "scripts")
        self.git("commit", "-qm", "synthetic fixture")
        return self.git("rev-parse", "HEAD")

    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.git("init", "-q")
        self.git("config", "user.name", "Test")
        self.git("config", "user.email", "test@example.invalid")
        self.git("config", "core.autocrlf", "false")
        (self.root / "source").write_bytes(b"tested")
        self.pins = self.root / "scripts/conformance.json"
        self.pins.parent.mkdir()
        self.pins.write_text(json.dumps({"spec_commit": "a" * 40, "conformance_commit": "b" * 64}))
        self.manifest = self.root / "release/release.json"
        self.notes = self.root / "release/notes/v1.2.3.md"
        self.notes.parent.mkdir(parents=True)
        self.notes.write_bytes(b"synthetic notes")
        self.metadata = {"version": "1.2.3", "title": "test", "prerelease": False,
                         "notes": "release/notes/v1.2.3.md", "conformance_report": None}
        self.save_manifest()
        self.corpus = {"spec_revision": "a" * 40, "vectors": [
            {"profile": profile, "version": "1.0", "layout": "test", "review": "approved",
             "cases": [{"id": f"CASE-{i}", "assertions": [
                 {"command": ["validate", "$input"], "exit": 0, "stdout": "ok"}]}]}
            for i, profile in enumerate(PROFILES)]}
        self.report = {"version": "1.2.3", "core_commit": self.commit(),
                       "spec_commit": "a" * 40, "conformance_commit": "b" * 64,
                       "layout_results": [
                           {"profile": profile, "version": "1.0", "layout": "test",
                            "result": "pass", "cases": [f"CASE-{i}"]} for i, profile in enumerate(PROFILES)],
                       "results": dict.fromkeys(PROFILES, "pass"),
                       "review": "approved", "reviewer": "test reviewer",
                       "compiler": "test compiler", "architecture": "test architecture",
                       "build_flags": ["-O2"],
                       "compatibility_scope": dict.fromkeys(PROFILES, "synthetic layout 1.0")}

    def save_manifest(self):
        self.manifest.write_bytes(json.dumps(self.metadata).encode())

    def record(self, raw=None):
        data = json.dumps(self.report).encode() if raw is None else raw
        (self.root / "release/report.json").write_bytes(data)
        self.metadata.update(conformance_report="release/report.json",
                             conformance_report_sha256=hashlib.sha256(data).hexdigest())
        self.save_manifest()
        self.commit()

    def cli(self, action, *, reject=False, corpus=False):
        args = [sys.executable, str(SCRIPT), action]
        if corpus:
            (self.root / "cases.json").write_text(json.dumps(self.corpus))
            args.extend(["--corpus", "cases.json"])
        result = subprocess.run(args, cwd=self.root,
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 1 if reject else 0, result)
        self.assertNotIn("Traceback", result.stderr)
        return result.stdout.strip()

    def test_candidate(self):
        self.assertEqual(self.cli("readiness"), "candidate")
        self.cli("gate", reject=True)
        self.cli("stage", reject=True)
        self.assertFalse((self.root / "dist").exists())
        self.cli("candidate")
        self.assertTrue((self.root / "dist/release/SHA256SUMS").exists())

    def test_reproducible_candidate(self):
        def package(zone, mask):
            self.git("config", "tar.umask", mask)
            output = self.root / ("dist-" + mask)
            subprocess.run([sys.executable, str(SCRIPT), "candidate", "--output", str(output)],
                           cwd=self.root, env={**os.environ, "TZ": zone}, check=True, capture_output=True)
            sums = (output / "SHA256SUMS").read_text().splitlines()
            files = {}
            for line in sums:
                digest, name = line.split("  ")
                data = (output / name).read_bytes()
                self.assertEqual(digest, hashlib.sha256(data).hexdigest())
                files[name] = digest
            self.assertEqual(len(files), 2)
            self.assertTrue(any(name.endswith(".zip") for name in files))
            self.assertTrue(any(name.endswith(".tar.gz") for name in files))
            return files

        first = package("UTC0", "0000")
        (self.root / "source").write_bytes(b"uncommitted")
        self.assertEqual(first, package("HST10", "0077"))

    def test_approved_and_stale(self):
        self.record()
        self.assertEqual(self.cli("readiness"), "release")
        self.cli("gate")
        self.cli("stage")
        (self.root / "source").write_bytes(b"changed")
        self.commit()
        self.cli("gate", reject=True)

    def test_mismatched_revisions(self):
        for key in ("spec_commit", "conformance_commit"):
            with self.subTest(key=key):
                original = self.report[key]
                self.report[key] = "c" * len(original)
                self.record()
                for action in ("readiness", "gate", "stage"):
                    self.cli(action, reject=True)
                self.assertFalse((self.root / "dist").exists())
                self.report[key] = original

    def test_pin_source(self):
        self.record()
        self.pins.write_text(json.dumps({"spec_commit": "a" * 40, "conformance_commit": "main"}))
        self.cli("check", reject=True)
        self.assertEqual(self.cli("pins"), "spec_commit=" + "a" * 40 + "\nconformance_commit=" + "b" * 64)
        self.cli("gate")
        self.commit()
        self.cli("pins", reject=True)
        self.cli("gate", reject=True)

    def test_missing_review_details(self):
        for key in ("reviewer", "review", "compiler", "architecture", "build_flags", "compatibility_scope"):
            with self.subTest(key=key):
                value = self.report.pop(key)
                self.record()
                self.cli("gate", reject=True)
                self.report[key] = value

    def test_candidate_report(self):
        self.report["review"] = "candidate"
        self.record()
        self.cli("readiness", reject=True)
        self.cli("stage", reject=True)

    def test_profile_requirements(self):
        del self.report["compatibility_scope"]["BlobDDM"]
        self.record()
        self.cli("gate", reject=True)
        self.report["compatibility_scope"]["BlobDDM"] = "1.1"
        self.report["results"]["MappedDDM"] = "not_tested"
        self.record()
        self.cli("gate", reject=True)

    def test_layout_results(self):
        rows = self.report["layout_results"]
        for invalid in ([], rows[:-1], rows + rows[:1], None, [42]):
            self.report["layout_results"] = invalid
            self.record()
            self.cli("gate", reject=True)
        self.report["layout_results"] = rows
        for key, value in (("result", "not_tested"), ("result", "fail"), ("profile", "Other"),
                           ("version", ""), ("layout", None), ("cases", []), ("cases", ["CASE-0"] * 2),
                           ("cases", [1]), ("cases", ["CASE-1"])):
            original = rows[0][key]
            rows[0][key] = value
            self.record()
            self.cli("readiness", reject=True)
            rows[0][key] = original

    def test_corpus_evidence(self):
        self.assertEqual(self.cli("readiness", corpus=True), "candidate")
        self.record()
        vector = self.corpus["vectors"][0]
        vector["cases"][0]["profile"] = vector["profile"]
        vector["profile"] = "different source profile"
        self.assertEqual(self.cli("readiness", corpus=True), "release")
        for key, value in (("review", "candidate"), ("layout", "other"), ("version", "1.1"),
                           ("cases", []), ("cases", [{"id": "CASE-0", "profile": "BlobDDM"}])):
            original = vector[key]
            vector[key] = value
            self.cli("gate", reject=True, corpus=True)
            vector[key] = original
        self.corpus["vectors"].append(vector)
        self.cli("gate", reject=True, corpus=True)
        self.corpus["vectors"].pop()
        self.corpus["spec_revision"] = "f" * 40
        self.cli("gate", reject=True, corpus=True)

    def test_profile_needs_observable_success(self):
        self.record()
        case = self.corpus["vectors"][-1]["cases"][0]
        command = ["validate", "$input"]
        for assertions in ([], [{"command": command, "exit": 1, "error_code": "invalid_structure"}],
                           [{"command": command, "exit": 0}],
                           [{"command": command, "exit": 0, "authenticated_stream": True}],
                           [{"command": command, "exit": False, "stdout": "ok"}]):
            case["assertions"] = assertions
            self.cli("gate", reject=True, corpus=True)
        case["assertions"] = [{"command": ["write", "$output"], "exit": 0, "output_mutations": []}]
        self.cli("gate", corpus=True)

    def test_unclaimed_success_cannot_back_negative_case(self):
        vector = self.corpus["vectors"][0]
        vector["cases"].append({"id": "REJECT", "assertions": [
            {"command": ["validate", "$input"], "exit": 1, "error_code": "invalid_structure"}]})
        row = self.report["layout_results"][0]
        original = row["cases"][0]
        row["cases"] = ["REJECT"]
        self.record()
        self.cli("readiness", reject=True, corpus=True)
        row["cases"].append(original)
        self.record()
        self.cli("gate", corpus=True)

    def test_invalid_fields(self):
        for key, invalid in (("reviewer", "  "), ("compiler", 5), ("architecture", None),
                             ("build_flags", "-g"), ("build_flags", [""]), ("results", []),
                             ("spec_commit", "abcd"), ("conformance_commit", None),
                             ("core_commit", self.report["core_commit"][:12]), ("version", "1.2.4")):
            with self.subTest(key=key, invalid=invalid):
                original = self.report[key]
                self.report[key] = invalid
                self.record()
                self.cli("gate", reject=True)
                self.report[key] = original

    def test_missing_digest(self):
        self.record()
        del self.metadata["conformance_report_sha256"]
        self.save_manifest()
        self.commit()
        self.cli("readiness", reject=True)

    def test_untracked_report(self):
        self.metadata["conformance_report"] = "release/report.json"
        data = json.dumps(self.report).encode()
        self.metadata["conformance_report_sha256"] = hashlib.sha256(data).hexdigest()
        self.save_manifest()
        self.commit()
        (self.root / "release/report.json").write_bytes(data)
        self.cli("gate", reject=True)

    def test_invalid_manifest(self):
        self.metadata["conformance_report"] = False
        self.save_manifest()
        self.cli("check", reject=True)
        self.commit()
        self.cli("readiness", reject=True)
        self.manifest.write_bytes(b'{"version":"1.2.3","version":"1.2.3"}')
        self.cli("check", reject=True)

    def test_conflicting_results(self):
        self.record(json.dumps(self.report).replace('"pass"', '"fail", "StandardDDM": "pass"', 1).encode())
        self.cli("gate", reject=True)

    def test_stale_digest(self):
        self.record()
        (self.root / "release/report.json").write_bytes(json.dumps(self.report, indent=2).encode())
        self.commit()
        self.cli("gate", reject=True)

    def test_uncommitted_manifest_cannot_select_approval(self):
        self.record()
        self.metadata["conformance_report"] = None
        self.save_manifest()
        self.assertEqual(self.cli("readiness"), "release")


if __name__ == "__main__":
    unittest.main()
