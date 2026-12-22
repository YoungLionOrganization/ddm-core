# Development and change control

## Current assignment and handoff

Read [RULES.md](RULES.md) and [GOAL.md](GOAL.md) before selecting work. For a file-driven `/goal`, use the named outcomes to limit roadmap selection. Follow explicit owner requests independently. An idle goal authorizes no backlog work.

For multi-repository work pin all participating revisions and trace each requirement to the governing decision and independent case.

On every resume compare remote main, your working revision and existing evidence. Record the next unmet check before yielding. Preserve the goal on failure or interruption. Verify the reset on main before marking the Codex goal complete. Stop there, even if more roadmap items remain.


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

## Owner workflow · Atomic & Incremental Commits

These defaults apply to every personal and organization project unless the owner explicitly changes them. Keep repository-specific constraints in force. Inspect the tree, working changes, history, relevant policies and nearest instructions before editing. Preserve unrelated work. Break the task into observable increments with a check for each.

- Review the diff, run relevant checks and commit each meaningful increment promptly during development. Never save the entire task for a final batch. Prefer a single file when independent. Keep coupled changes together so each commit remains coherent, reviewable, traceable, reversible, testable and buildable. Never split just to increase the count.
- Separate features (`feat`), fixes (`fix`), architecture and restructuring (`refactor`), formatting and visual changes (`style`), optimization (`perf`), tests (`test`), documentation (`docs`), build and packaging (`build`), automation (`ci`), maintenance (`chore`) and reversions (`revert`) when independent. Isolate dependencies, cleanup, security, platform compatibility and newly discovered defects by purpose. Update tests and documentation alongside behavior.
- Use short, specific English Conventional Commits. Add a scope, explanation of why or breaking change notice where useful. Check staged files for unrelated edits, secrets, temporary files and unnecessary build output.
- Use a suitable branch for substantial changes. Respect permissions and branch protections. Before a PR review changes, build status and relevant test results. Preserve the incremental history in review. Avoid unnecessary squash. Rewrite history only on explicit request or when repository policy requires it.

## Working with the engineering plugins

Apply each practice within its scope. Follow the project's own release, compatibility and review rules even when a tool is unavailable.

- **GitHub** · Confirm owner, repository, branch and revision. Read applicable issues, reviews and checks. Link changes to requirement IDs and evidence. Separate local results from remote CI. Never infer permission to publish, merge or change protection from write access.
- **Superpowers** · Select relevant skills first. Clarify material design choices and acceptance criteria before substantial implementation. Plan small verifiable steps. Reproduce bugs and trace the cause before fixing. For behavior changes, run a failing test, make it pass, then refactor. Check review feedback against the source. Run fresh verification and read its output before claiming completion.
- **Ponytail** · Question speculative scope. Reuse local code, then standard library and native capabilities before adding dependencies or custom machinery. Choose the smallest maintainable change that meets the contract. Preserve error handling, security, accessibility and tests. Measure before optimizing.
- **No AI Slop** · Keep the author's voice, vocabulary, uncertainty and meaning. Make minimal edits. Replace generic claims, filler and canned contrasts with concrete behavior, paths and results. Never invent citations, numbers or endorsements. For detection alone, quote the pattern and suggest a fix without rewriting or guessing authorship.
- **Elephant-Goldfish Model** · As builder, capture goals, assumptions, decisions and evidence. As reviewer, check the artifact against requirements with fresh context, looking for counterexamples, omissions and drift. Resolve findings with evidence and repeat affected checks. Distinguish self-review from independent review. When a phased protocol is invoked, respect its explicit checkpoints and approval boundaries.

## Security and evidence

Use the YoungLion security review approach within authorized scope. Trace data across trust boundaries, check permissions, dependency provenance, logs and CI exposure. Use synthetic fixtures, redact sensitive data and report private findings privately. Separate verified impact from hypotheses. Record the affected path, conditions, minimal fix, regression check and remaining risk. Keep credentials and personal data out of examples.
