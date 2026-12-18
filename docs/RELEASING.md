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
The publication workflow calls this same CI workflow. This check covers
execution only. Independent review is still required.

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

Both profile objects require StandardDDM, SchemaDDM, PackedDDM, ContainerDDM,
ImmutableDDM, DeltaDDM, LazyDDM, MappedDDM and BlobDDM. Link the layout-level
evidence in the release notes. Reviewers must verify the external revision
IDs, scope and source results. The digest detects changed report bytes.
It cannot authenticate the reviewer or establish the accuracy of a claim.

Run `python3 scripts/test_release.py` to exercise the gate in temporary Git
repositories. The synthetic reports never enter the release tree.
