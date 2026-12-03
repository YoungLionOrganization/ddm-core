# Development and change control

Before editing, read the affected source section, its decision record and its milestone. Inspect local changes and Git history. Keep a working change and its directly dependent tests or documentation together. As soon as a meaningful increment is ready, review it and commit it with an English Conventional Commits message. Exclude credentials, temporary files and unnecessary build outputs.

Use a branch for substantial development. Record relevant build and test results before opening a pull request. Preserve incremental history and respect branch protection. Rewrite history only at the owner's request or where repository policy requires it.

For a change in observable format behavior, link the specification decision and the conformance case. Identify the affected goals, versions and evidence in the pull request. Record unresolved questions with their consequences for readers of existing files.
