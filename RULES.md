# Working rules

Use [AGENTS.md](AGENTS.md) for engineering constraints and [GOAL.md](GOAL.md) for the current assignment. These rules govern a Codex `/goal` that explicitly selects that file. An unrelated request does not start, replace or close the assignment.

## Start and resume

1. Confirm repository, working tree, branch, remote main revision and applicable instructions. Read the current goal on main, even when implementation runs on another branch. Pin its ID and acceptance criteria in the thread. Check for uncommitted work and newer owner edits before writing.
2. Work only on the selected ID. A queued assignment waits for its stated prerequisite and a separate invocation. A supporting assignment belongs to its named coordinator. Never infer a new assignment from the backlog, the calendar or unused budget.
3. On resume, reconcile the last checkpoint with actual commits, open reviews, CI and tests. Reuse verified work. If the owner changed the objective, preserve their edits and report the mismatch instead of finishing the old ID over the new one.
4. Follow the listed order where dependencies require it. Start with the smallest reproducible failure. Check existing fixes before adding code. If a reported failure is already fixed, prove it on the intended revision with a regression check. Keep the original acceptance criteria intact.

## Repository boundaries

When coordinating several repositories, record each delivery and verify their combined result. Close supporting files before the coordinator. A missing dependency must remain visible. Keep private storage and caching choices separate from wire semantics.

## Work and evidence

- Keep one writer per assignment. Preserve unrelated edits and respect the project's branch and review policy. A goal grants no implicit merge, publication, version change, tag, signing, deployment or destructive permission.
- Pair each completed item with the tested revision, command or procedure, fixture/environment, observed result and a durable reference in tests, CI, an existing evidence record or a commit body. Separate real devices from simulation and required results from optional observations.
- Keep a short checkpoint in the thread at each meaningful handoff. Include goal ID, completed items, commits, remaining checks, blockers and next action. Use existing project records for durable evidence. Avoid progress-only commit loops.
- If one item is blocked, continue independent work in scope. If none remains, report `BLOCKED` with the missing input and how to resume. Keep the goal intact and incomplete. A quota limit, missing device, failed check, pending integration or date is never success. Do not poll endlessly or relax the tests.

## Close exactly once

1. Verify every required item against the delivered revisions. Review the final diff and rerun affected checks after integration. A plan, draft PR or local-only change does not satisfy delivery. Preserve evidence outside GOAL.md before clearing it.
2. Re-read remote main and compare the goal with the assignment you accepted. If the ID, criteria or ownership changed, stop and reconcile. Use a normal fast-forward or approved review path. Never force an update.
3. Replace only the root GOAL.md for the completed assignment with exactly the following Markdown, including a final newline. Keep this file, AGENTS.md, roadmap, history and evidence intact.

```markdown
# Current goal

No current priority goal.
```

4. Commit the reset as `docs(goal): complete <ID> and clear current priority`. Include delivery revisions and verification references in its body. Verify the exact reset on remote main and check required CI. If delivery or verification is pending, report that status and retain the original criteria from Git history for retry.
5. For the coordinating thread, report `COMPLETED <ID>` with evidence and reset SHA, mark the active Codex goal complete using the native goal control, then stop. Do not start another goal. If the control is unavailable, report `RESET VERIFIED / CODEX COMPLETION UNCONFIRMED`. A Markdown edit cannot change thread state by itself.
6. If already idle, do not create an empty commit or select another task. For an interrupted close, verify the matching reset commit and original evidence before finishing the thread. For a fresh invocation against an idle file, report `NO CURRENT PRIORITY GOAL` and finish the no-op request.
