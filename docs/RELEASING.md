# GitHub releases

DDM Core follows the YoungLionOrganization manifest, verification and draft publication pattern. A GitHub draft is produced from an exact main-branch commit after the conformance gate and both compiler jobs pass.

1. Update [the manifest](../release/release.json) and add matching versioned release notes. Set `prerelease` only for a prerelease.
2. Record the tested specification, conformance corpus and core commit in a reviewed report. The manifest's `conformance_report` points to that tracked JSON file. Include `version`, full Git hashes in `spec_commit`, `core_commit` and `conformance_commit`, and a `results` object. Its four required keys are `StandardDDM`, `SchemaDDM`, `PackedDDM` and `ContainerDDM`. Use `pass` only after reviewing the corresponding full result. Link the layout-level evidence in the release notes.
3. Run `python3 scripts/release.py check` and `python3 scripts/release.py gate`. The tested core commit must be an ancestor of the release commit and the trees may differ only under `release/`.
4. Dispatch [Stage GitHub release](https://github.com/YoungLionOrganization/ddm-core/actions/workflows/publish.yml) from main. It reruns CI, creates source ZIP and TAR.GZ archives, checks SHA-256 digests and stages a GitHub draft targeting the verified commit. Existing releases or tags require maintainer review.
5. Review the target commit, contents, notes and digests in the draft. Publish using GitHub's release controls.

An empty report selects candidate mode. After the same CI checks pass, the workflow packages commit-stamped ZIP and TAR.GZ files and checksums in a downloadable Actions artifact. Candidate runs do not create Git tags or GitHub releases. An invalid or stale report fails the workflow. Use `python3 scripts/release.py readiness` to check which path applies and `python3 scripts/release.py candidate --output dist/candidate` to reproduce candidate packaging locally. The workflow uses the repository's GitHub token for the draft and requires permission to create releases.
