# GitHub releases

DDM Core follows the YoungLionOrganization manifest, verification and draft publication pattern. A GitHub draft is produced from an exact main-branch commit after the conformance gate and the complete CI workflow passes.

1. Update [the manifest](../release/release.json) and add matching versioned release notes. Set `prerelease` only for a prerelease.
2. Commit the reviewed JSON report under `release/`. Set `conformance_report` in the manifest to its repository-relative path and `conformance_report_sha256` to the lowercase SHA-256 of the committed bytes. For example, after staging the report, run `git show :release/report.json | sha256sum` in Bash. The [report fields](#reviewed-report) below are required for publication.
3. Run `python3 scripts/release.py check` on local edits. After committing, run `python3 scripts/release.py readiness` and `python3 scripts/release.py gate`. All actions except `check` use the manifest, notes and report from the same HEAD commit. The tested Core commit must be an ancestor of the release commit and the trees may differ only under `release/`.
4. Dispatch [Stage GitHub release](https://github.com/YoungLionOrganization/ddm-core/actions/workflows/publish.yml) from main. It reruns CI, creates source ZIP and TAR.GZ archives, checks SHA-256 digests and stages a GitHub draft targeting the verified commit. Existing releases or tags require maintainer review.
5. Review the target commit, contents, notes and digests in the draft. Publish using GitHub's release controls. A maintainer can also dispatch with `publish=true` to publish a new draft after staging succeeds.

Set `conformance_report` to JSON `null` for candidate mode. After the same CI checks pass, the workflow packages commit-stamped ZIP and TAR.GZ files and checksums in a downloadable Actions artifact. Candidate runs create Actions artifacts only. A dispatch with `publish=true` requires a passing release gate before CI starts. An invalid or stale report fails the workflow. Use `python3 scripts/release.py readiness` to check which path applies and `python3 scripts/release.py candidate --output dist/candidate` to reproduce candidate packaging locally. The workflow uses the repository's GitHub token for the draft and requires permission to create releases.

## Tested revisions

Update [the CI pins](../scripts/conformance.json) before testing a new
corpus. Use its full commit and the exact `spec_revision` in its
`fixtures/cases.json`. CI reads both from the committed tree with
`python3 scripts/release.py pins` and checks the checkout and manifest.
The reviewed report must match both pins. Updating either pin changes
the tested tree outside `release/` and requires a new test run.

## Combined CI coverage

After both provider builds, `conformance-audit` checks the two observation
artifacts against the same Core SHA and pinned corpus. Missing reports,
inconsistent observations and assertions skipped by both builds fail CI.
For a reviewed report, CI also runs the following check against the
same pinned checkout after auditing all assertions.

```sh
python3 scripts/release.py readiness --corpus independent-conformance/fixtures/cases.json
```

The publication workflow requires this CI workflow. Local `gate` checks
the report structure and revision bindings. Supply the same `--corpus`
argument to `gate` to check the case IDs locally. Without a report,
`readiness` still returns `candidate` and `gate` still rejects publication.

## Reviewed report

Use a UTF-8 JSON object with unique keys. Existing summaries that contain only
revision identifiers and passing results need review and build details before
the gate can accept them.

| Field | Required content |
| --- | --- |
| `version` | Exact manifest version |
| `spec_commit`, `conformance_commit`, `core_commit` | Full lowercase Git object IDs for the tested revisions |
| `review`, `reviewer` | The value `approved` and the name or account of the independent reviewer |
| `compiler`, `architecture` | Compiler and version, and target architecture as nonempty strings |
| `build_flags` | Array of nonempty strings describing the tested options, including provider settings. Use an empty array for defaults. |
| `results` | An object with `pass` for each required profile |
| `compatibility_scope` | An object with a nonempty description of the reviewed versions, layouts and operations for each required profile |
| `layout_results` | Nonempty array of reviewed results with one entry per claimed profile, wire version and layout |

Each entry has `profile`, `version` and `layout` strings matching the
corpus exactly, `result` set to `pass`, and a nonempty `cases` array of
distinct case IDs. Each ID can support only one entry. CI uses the
case's profile override when present and the vector's approval status.
Missing, candidate, failed and untested evidence cannot support a claim.
Each profile needs at least one cited approved case with a successful
operation whose output the corpus checks. This may be nonempty expected
stdout, exact file bytes (including an unchanged file), a named output
fixture or an authenticated stream check. Rejection cases can supplement
this evidence. A success elsewhere in the corpus cannot support an
uncited claim. The combined CI audit verifies actual provider results.
Record every claimed layout and check the descriptions against the
reviewed operations. CI cannot infer omitted claims from free text.

The profile summaries and layout results must each cover StandardDDM, SchemaDDM, PackedDDM, ContainerDDM,
ImmutableDDM, DeltaDDM, LazyDDM, MappedDDM and BlobDDM. Link the layout-level
evidence in the release notes. Reviewers must verify the external revision
IDs, scope and source results. The digest detects changed report bytes.
It cannot authenticate the reviewer or establish the accuracy of a claim.

Run `python3 scripts/test_release.py` to exercise the gate in temporary Git
repositories. The synthetic reports never enter the release tree.

## Reproducing source packages

Stage twice from the same commit with the same Git and compression
versions and compare the two SHA256SUMS files. Archive commands use UTC
for ZIP timestamps, a fixed TAR permission mask of 0002 and compression
level 6. These settings apply to the packaging subprocess only. The
release tests compare both formats across time zones and repository TAR
mask settings, with an uncommitted source edit between runs. Cross-version
compression equivalence has not been established.

```sh
TZ=UTC0 python3 scripts/release.py candidate --output dist/repro-a
TZ=HST10 python3 scripts/release.py candidate --output dist/repro-b
(cd dist/repro-a && sha256sum --check SHA256SUMS)
(cd dist/repro-b && sha256sum --check SHA256SUMS)
cmp dist/repro-a/SHA256SUMS dist/repro-b/SHA256SUMS
```
