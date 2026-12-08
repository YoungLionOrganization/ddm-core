# Development and change control

Before editing, read the affected source section, its decision record and its milestone. Inspect local changes and Git history. Keep a working change and its directly dependent tests or documentation together. As soon as a meaningful increment is ready, review it and commit it with an English Conventional Commits message. Exclude credentials, temporary files and unnecessary build outputs.

Use a branch for substantial development. Record relevant build and test results before opening a pull request. Preserve incremental history and respect branch protection. Rewrite history only at the owner's request or where repository policy requires it.

For a change in observable format behavior, link the specification decision and the conformance case. Identify the affected goals, versions and evidence in the pull request. Record unresolved questions with their consequences for readers of existing files.

## Mandatory architecture and roadmap context

For every development task, read the shared [architecture preamble](ARCHITECTURE.md#L1-L66) once, then select the relevant stable requirement IDs in [ROADMAP.md](ROADMAP.md) and fetch only their linked architecture line ranges plus any relevant ancestors and prerequisites. Do not load the whole architecture by default. Read the latest section of [implementation status](docs/IMPLEMENTATION-STATUS.md), applicable wire specification in [ddm-spec](https://github.com/YoungLionOrganization/ddm-spec), and independent [ddm-conformance](https://github.com/YoungLionOrganization/ddm-conformance) fixtures. The historical master brief appendix is for design context, not a new wire specification; read relevant sections rather than injecting the entire appendix into every task.

- Use stable numeric requirement IDs in change descriptions and test evidence. For partially implemented tasks, work on the smallest open leaf; add new child IDs rather than renumbering existing entries.
- Before changing a checkbox to checked, verify that exact capability against current source and appropriate tests. Document the implementation/test paths, revision and observed result. Parent checkboxes may be checked only when every descendant is checked. A successful build, stub, draft or same-core round trip does not prove independent conformance.
- Preserve one INT and one UINT logical type; physical widths are separate. Do not repeat TYPE when a registry or descriptor resolves it. Recover every value extent from explicit LEN or validated context. Preserve NULL, missing, empty, references, identities and opaque optional bytes.
- Prioritize common safety/registry/schema dependencies and the remaining nine-profile completion work before claiming new profiles or database/runtime features. Never execute stored code or resolve external resources implicitly.
- Run the relevant local tests, provider builds and independent fixtures as appropriate; do not invent test results. Never bypass release readiness or publish without authorization.
- Use separate English Conventional Commits for meaningful changes. Direct main updates are allowed only when explicitly requested and permitted by repository policy; never use force push or destructive reset to accomplish them.

For unresolved wire contracts, consult [docs/WIRE-DECISIONS-OPEN.md](docs/WIRE-DECISIONS-OPEN.md). COLOR 0x0A is a proposed logical type, not existing wire behavior; consult [docs/COLOR-DESIGN.md](docs/COLOR-DESIGN.md) before implementation. For COLOR, the owner requires reuse of the full existing LENGTH_WIDTH slot as the format selector; do not add a format field or alter physical field order. Activate only after existing version/required-feature negotiation is reviewed. All other and structural LEN fields retain their meaning. Keep packed RAM metadata private, lossless and transparent to ordinary generic value access. Record resolved decision IDs and reviewed evidence, do not delete the decision history.

Expanded COLOR engineering requirements are in COLOR-DESIGN.md §7. Candidate format families are not assigned wire IDs. The adaptive planner must account for retained and peak memory, enforce bit-exact identity and use ordinary generic APIs; no new physical fields or persisted RAM metadata. Use independent conformance and reproducible performance evidence before checking tasks.

UUID design: [docs/UUID-DESIGN.md](docs/UUID-DESIGN.md) is a proposal with owner-approved direction, not an activated wire type. Preserve existing outer framing, actual LEN, exact typed identity, ordinary API, private lossless RAM optimizations and independent evidence. Candidate IDs and grammar require ddm-spec review before activation.

GRADIENT design: [docs/GRADIENT-DESIGN.md](docs/GRADIENT-DESIGN.md) is a proposal with owner-approved direction, not an activated wire type. Preserve existing outer framing, actual LEN, exact typed identity, ordinary API, private lossless RAM optimizations and independent evidence. Candidate IDs and grammar require ddm-spec review before activation.

Roadmap line references are generated. Run `python3 tools/sync_roadmap_refs.py` after architecture edits and `python3 tools/sync_roadmap_refs.py --check` before committing; keep both documents synchronized in the same commit. Stable IDs remain authoritative if line numbers drift.
