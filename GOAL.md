# DDM-08 · Verified relocation of authenticated ContainerDDM sections

Active ddm-core priority after verified DDM-07 reset 478238d.
The owner requests autonomous roadmap progress and main delivery.
Use AGENTS.md and RULES.md. Scope ROADMAP 4.3.6.4 under the existing
ContainerDDM 1.1 grammar, building on 9.1.4, 4.3.6.3.1 and 4.3.6.2.1.
Pin ddm-spec 104b8e5 and ddm-conformance 8821845 as read-only inputs.

## Outcome

Applications that hold the correct section keys must be able to extract
a dependency-complete subset or merge disjoint containers while preserving
the original authenticated section envelopes. Support the existing memory,
preview and fresh-file APIs. Provide an explicit opt-in policy. Default
calls must retain the DDM-06 and DDM-07 refusal behavior without looking
up keys for an encrypted directory entry.

The applicable FORMAT-1.1.md rule binds section ID, child profile, flags
and key ID. A new physical offset is allowed only while these inputs and
the complete stored envelope stay identical. Use the existing authenticated
reader, graph collector, directory writer and DDM-04 publisher. Preserve
the existing crypto provider and avoid any new wire convention.

## A. Baseline and independent evidence

1. Reconcile main, current assignment, branch, prior CI, reviews, relevant
   architecture, open decisions and the versioned section rule. Check the
   existing extraction and merge guards, parser and publication validation.
2. Pin the complete independent container-encrypted.md example. Construct
   a separate hand-computed directory with an extra section preceding
   the encrypted entry. Record offsets and lengths independently of the
   implementation. Prove the old API rejects the move with a supplied
   key and demonstrate the missing opt-in operation before implementing.
3. Compare the complete output in both directions. Verify logical child
   reads after relocation and the exact stored envelope. Add a deliberate
   one-byte expectation failure in a disposable test copy. Distinguish
   local generated cases from the unchanged independent corpus.

## B. Explicit policy and safe admission

1. Add one consistent public policy for both option types. Keep existing
   callers source compatible. Use caller-provided ReadLimits and the
   supplied section_key resolver only. Never persist a key or plaintext
   in a plan, diagnostic or new metadata field.
2. Decline unknown encrypted direct profiles even when marked optional.
   Preserve existing plaintext and optional-section handling. Reject
   authenticated merges with colliding IDs instead of attempting a rename
   or re-encryption. Keep ordinary plaintext collision handling intact.
3. Verify every known input section before success, including omitted
   source sections. Missing provider, missing key and failed integrity
   must propagate distinctly. Check error location at the stored extent
   where the reader supplies it. No success on malformed envelopes.
4. Exercise changed identity, flags and corrupted payload, as well as a
   resolver refusing access. Never treat an unverified envelope as a
   successfully relocated known section. Do not introduce external IO.

## C. Relocation and graph semantics

1. Support extraction with encrypted roots and encrypted dependencies.
   Derive graph edges only after successful authentication. Check strict
   selection and transitive inclusion using a real encrypted reference.
   Verify the reference resolves to the intended child in the new parent.
2. Support disjoint merge with encrypted entries in either input. Keep
   both directory orders, required and encryption flags, profile, ID and
   stored bytes. Demonstrate directory width growth and exact offsets.
   Ensure cleartext entries in the same file keep their behavior.
3. Reopen the candidate and validate its complete graph. Compare staged
   and written extents including key ID, nonce, tag and ciphertext. Use
   existing reports for source and target extents. No plan may authorize
   reuse after a source change. Preview must not write any file.
4. Exercise multiple keys or independent encrypted entries and a nested
   scope or multi-step dependency chain. Test bounded reference work,
   output size, live allocations and cancellation. Measure a larger case
   with entry count, input/output bytes and charged peak on Linux.

## D. Verify and publish

1. Exercise both create-only publication paths with the selected policy.
   Ensure staged verification uses the same resolver and limits. Verify
   output by independent byte comparison and authenticated reopening.
2. Cover rejected staging, a failure after preview, cancellation during
   staged validation, prior destination protection and successful retry
   after correcting a pre-publication error. Check directory residue,
   input preservation and release of live and temporary charges.
3. Keep scope to byte-preserving placement under the existing rule.
   No key rotation, new nonce generation for a moved envelope, rewriting
   authenticated IDs, new transform, Blob grammar, cross-container object
   identity, provider changes, new release or companion repository edits.
   Leave WD-007, WD-008 and WD-029 open.

## E. Integration and closure

- Run strict Make, portable CMake and installed-header consumers with
  providers enabled and disabled. Confirm provider-enabled tests actually
  exercise authentication. Run the 397-case independent corpus in both
  configurations, lazy, mapped and large Blob regression checks.
- Record commands, exact core and companion revisions, errors, limits,
  measurements and platform boundaries in durable documentation. Update
  architecture, roadmap and implementation status together. Check only
  a demonstrated stable leaf. Keep prior goal evidence and licensing.
- Use incremental English Conventional Commits on a development branch.
  Before each commit run python3 tools/sync_roadmap_refs.py --check.
  Review the final diff and readiness. Deliver by normal fast-forward
  to main. Verify remote SHA, GCC, Clang, sanitizer, macOS, Windows,
  providers and conformance CI including the audit and release gate.
- After successful delivery verify remote assignment ownership against
  the accepted bytes. Follow RULES.md once, resetting only GOAL.md with
  delivery pins and verification references. Check remote idle contents,
  parent, CI and clean status. Complete this Codex goal and report the
  evidence. Subsequent selection belongs to the next autonomous run.
