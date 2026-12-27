# DDM-04 · Safe file publication, concurrent snapshots and crash recovery

**Active · ddm-core · P0 storage foundation**
Start at main 9294c36. Read AGENTS.md, RULES.md and this file on every
resume. Use ROADMAP.md 12.2.4 through 12.2.6 and their architecture links.
The owner authorizes incremental delivery to main and the final goal reset.
This is a single Core assignment. Use ddm-spec 104b8e5 and ddm-conformance
8821845 as read-only references. Preserve DDM-01 through DDM-03, public
callers, existing versioned bytes, LGPL-3.0-only notices and distribution
files. Keep trust decisions and temporary metadata outside the wire format.

## Outcome

A successful file publication exposes exactly the validated candidate.
An error before the visibility boundary leaves the old complete document
or an absent destination. After visibility, report uncertainty honestly.
Ensure the writer owns its temporary output throughout every write.
Demonstrate these properties with real filesystem operations, competing
processes and reproducible fault tests. Deliver working code and durable
evidence alongside a precise statement of platform limits.

## 1. Establish the contract and reproduce the gaps

- Check latest CI and the actual call graph for replacement, create-only
  snapshot, mapped edit, streamed container, delta creation/application,
  BlobDDM splice and block restore. Identify file creation, later opens,
  validation, commit, cleanup and parent-directory sync.
- Record the existing guarantees and remaining caller responsibilities.
  Separate a trusted stable output directory from an untrusted filename.
  Identify which operations support conditional updates. Do not silently
  add compare-and-swap semantics to ordinary replacement.
- Before fixing a gap, run a focused failing regression in an isolated
  scratch directory. Use independent exact-byte comparisons as well as
  reader validation. Keep working regression coverage intact.

## 2. Own each stage and validate output paths (12.2.5)

- Consolidate the shared storage path around an exclusive, same-directory
  temporary object with explicit lifetime. Keep the native output open
  through streaming and flush. Remove truncating, append and flush reopens
  by pathname from all five streamed writers in src/storage.cpp.
- Handle partial writes, interrupted calls and finalization failures.
  Respect existing I/O offsets, cancellation, cumulative output accounting
  and temporary storage leases. Keep memory bounded by streaming buffers.
  Protect POSIX permissions and descriptor inheritance. Use exclusive
  native creation on Windows with the caller-controlled directory ACL.
- Reject empty or ambiguous target names, embedded NUL and parent traversal
  before staging. Define final-link behavior for fresh and replace modes.
  Never truncate a link referent. Detect changed staging identity before
  validation or publication and avoid deleting an unrelated replacement.
  Verify substitution and collision behavior with disposable fixtures.
- Preserve existing public APIs. Explain any stricter path behavior and
  document the limits of path checks in a hostile or moving directory.
  Never make a blanket claim of race freedom outside the stated contract.

## 3. Prove phase boundaries and failure cleanup (12.2.4)

- Extend the existing test-only fault harness. Keep faults out of the
  production API. Cover creation, partial writes, disk full after progress,
  interrupted I/O, flush, close, validation, cancellation, link or rename,
  staging cleanup and directory sync. Retain allocation and mapping checks.
- Assert the injection actually fired. Check exact old/new or absent state,
  documented errors, retry eligibility, descriptor closure, lease release
  and unrelated file preservation. Distinguish transient cleanup failure
  from failed publication. Exercise recovery with a subsequent good write.
- Test invalid staged content, restrictive budgets, source truncation and
  streamed publication failure. Preserve the durable POSIX contract and
  the explicit unsupported durable result on Windows.

## 4. Exercise concurrent and interrupted publication (12.2.6)

- Use real Linux child processes with synchronization and bounded timeouts.
  Race create-only writers and prove exactly one winner. Race explicit
  replacements with readers that reopen and validate complete versions.
  Include a retained reader and distinguish stale conditional writers
  from intentional last-writer-wins replacement.
- Stop a writer deterministically during staging and on both sides of
  the atomic visibility boundary. Verify from another process, reopen and
  retry. Check crash leftovers without reclaiming other writers' files.
  Simulate disk exhaustion and power interruption without privileged
  mounts, global resource changes or physical power operations.
- Document what process death and injected sync errors establish. Real
  power-loss persistence, device caches and network filesystems remain
  unverified. No automatic recovery daemon or directory-wide scavenging.
- Supply a repeatable stress command outside ordinary CI and record actual
  counts, environment, configuration and observed failures. Run small
  deterministic cases in CI and portable path tests on Windows and macOS.

## 5. Integration, evidence and completion

- Use a substantial development branch and atomic English Conventional
  Commits. Run affected tests after each change. Verify installed Core,
  provider-enabled and disabled builds, GCC, Clang, sanitizers, platform
  builds, the existing corpus audit, lazy, mapped and BlobDDM regression
  checks. Preserve release readiness rules. Do not create a tag or release.
- Update implementation status, storage documentation, architecture and
  roadmap links in sync. Record reproducible commands, actual tested
  revisions, failure observations and remaining limits outside this file.
  Check only demonstrated requirements. Run the roadmap synchronizer
  and its --check mode. Review the final diff against the starting revision.
- Deliver to main, verify the exact remote revision and all applicable
  GitHub Actions jobs including optional jobs. A queued or cancelled job
  is incomplete. Resolve regressions and retry infrastructure failures.
  Leave this assignment active while evidence is missing.
- Follow RULES.md exactly. Recheck the accepted goal on remote main before
  clearing it. Commit only the prescribed idle GOAL.md with verification
  references in the body. Push normally and check the exact reset, clean
  tree and reset CI. Mark the native goal complete only then and stop.

## Boundaries

No wire revisions, new algorithms, authentication changes, external
resolvers, catalog retention policy, database or runtime changes. No
new release claims. Do not select a successor automatically.
