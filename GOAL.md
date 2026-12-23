# DDM-02 · Restore GCC builds and finish bounded mapped access

**Status** — Active · **Coordinator** — ddm-core

Run one Codex goal across the four repositories. Read [AGENTS.md](AGENTS.md), [RULES.md](RULES.md) and the supporting assignments before editing. Resume from verified commits. Preserve DDM-01 delivery evidence.

| Assignment | Required contribution |
| --- | --- |
| [DDM-02-S](https://github.com/YoungLionOrganization/ddm-spec/blob/main/GOAL.md) | Define the observable mapped access and publication contract. |
| [DDM-02-C](https://github.com/YoungLionOrganization/ddm-conformance/blob/main/GOAL.md) | Supply independent cases and a runnable adapter for the pinned core. |
| [DDM-02-R](https://github.com/YoungLionOrganization/ddm-runtime/blob/main/GOAL.md) | Exercise metadata inspection using actual core-backed observations. |

## 1. Repair the DDM-01 regression first

- Reproduce [the failed GCC job](https://github.com/YoungLionOrganization/ddm-core/actions/runs/51127048419/job/157887503195) at `cf383b0`. Start with `T copy = cached` in `src/lazy.cpp` around line 205, instantiated for a cached section. Determine whether the optional child can be read before initialization. Record the compiler version and diagnosis.
- Fix the cause or use an equivalent, clearly initialized copy path. Preserve ownership, lifetime, operation charges, LRU order and hit accounting. Add coverage for present and missing sections, repeated lookup and retained children after eviction. Keep optimization, warnings, `-Werror` and all existing test jobs enabled.
- Run `make -j2 test && make test-inspect` with the workflow flags on GCC and Clang. Check sanitizers. Verify 10.3.3 across source identity, generation, codec and key context before changing parent status. Do not check a parent solely by counting children.
- Make the DDM-01 lazy adapter and all 19 observations part of automated CI with providers enabled and disabled. Pin a compatible conformance revision containing the runner. Keep the existing 397-case baseline and audit checks intact. Prove a deliberately wrong expectation fails in a disposable copy. Review the resulting CI logs before treating this repair as delivered.

## 2. Implement MappedDDM using the existing public API

Use [roadmap](ROADMAP.md) 10.4.4–10.4.6 and their children. Preserve 10.4.1–10.4.3, existing file bytes and compatibility. Agree expected behavior with DDM-02-S and define independent examples with DDM-02-C before relying on implementation output.

1. **Bound reads.** Add page-aligned windows with checked offset arithmetic and a bounded buffered fallback. Account for live windows and retained views under the operation budget. Exercise cross-window slices, unaligned and empty ranges, mapping disabled, mapping failure, cancellation, short reads and large offsets. Show that reading a small slice of a large sparse fixture does not allocate the whole file.
2. **Preserve snapshots.** Keep retained immutable views valid after closing the reader, evicting a window or replacing the source through a supported operation. Define stable-source requirements and safe handling of external changes. Test truncation with controlled fixtures or isolated processes, without accessing invalidated memory.
3. **Protect edits.** Keep CREATE_ONLY as the default. Implement REPLACE_IF_UNCHANGED and EXPLICIT_REPLACE as explicit policies. Detect conflicting writers using stable identity and revision or content, including changes with identical size and timestamp. Avoid unchecked gaps between comparison and replacement. Report unsupported guarantees explicitly. No silent overwrite or in-place mutation of published storage.
4. **Verify transactions.** Cover private edits, validation, resize, move, abort, commit and retry semantics. Specify borrowed span lifetime. Inject failed validation, write, flush and replacement. Verify original bytes and cleanup before publication, and distinguish a visible commit from confirmed durability after publication. Test two writers starting from the same snapshot.
5. **Support typed views.** Exercise checked arbitrary-width INT, UINT, DECIMAL and FLOAT access for supported representations, including non-native widths, unaligned data, boundaries and failed conversions. Preserve exact data and existing type semantics. Avoid unchecked native pointer casts.

## 3. Verify and close

- Run affected checks on Linux, Windows and macOS through CI. Exercise both mapped and buffered paths. Record actual platform capability, commands, fixture sizes, peak retained bytes, read counts and cold/warm observations. Explain unsupported OS behavior and verify the defined fallback. Never present a skipped check as a pass.
- Record the compatible four-repository revision set, test results and CI links outside GOAL.md. Keep reviewed specification decisions separate from proposed behavior. Run each repository's roadmap reference checks. No ddm-db implementation, new wire IDs, release, tag or package publication.
- **Before any reset**, verify all four deliveries on remote main and wait for all relevant CI on the exact delivery revisions, including optional GCC and conformance jobs. Require successful results. For repositories without a workflow, provide repeatable local checks and record that distinction. Pending, cancelled, missing expected runs and failures do not count as success. If blocked, preserve the assignment and report the exact outstanding check.
- Follow RULES.md to reset supporting assignments first and DDM-02 last. Verify remote reset contents and all applicable reset CI before marking the native Codex goal complete. If a reset run fails, keep the thread open, recover criteria from history and fix or report the blocker. Never overwrite a newer owner assignment. Stop after DDM-02.
