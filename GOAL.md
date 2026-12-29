# DDM-22 · Preserve ordered feature envelopes in streamed field trees

The owner requested a new roadmap assignment and normal fast-forward
delivery on main. Start after verified DDM-21 reset 5d61124. Apply
AGENTS.md and RULES.md. Extend the existing StandardDDM 1.1 field-root
construction paths under 6.1.8.2 and 6.1.8.3. Follow 2.2.3 and 2.2.4
and the preservation rules of FORMAT-1.1.md. Pin ddm-spec 104b8e5 and
ddm-conformance 8821845 as read-only references.

## 1. Establish the missing capability

- Check remote ownership, clean tree, prior reset, delivery and CI.
  Review the roadmap, current implementation status, architecture,
  feature negotiation rules, header parser and measured and EOF writers.
- Reproduce the inability to supply DocumentReader::features() to the
  tree API. Use header-negotiation.md block 2 and feature-envelopes.md
  block 1 as independent complete output oracles, with fields and
  feature payloads constructed separately from the expected bytes.
- Keep existing three-member tree initializers and the DDM-21 fourth
  argument usable. Document lifetime, ABI and rebuild implications.
  No new feature IDs, wire decisions, implicit metadata filtering,
  registry inheritance, profile expansion or companion changes.

## 2. Implement the ordered input contract

- Accept one borrowed sequence of complete envelopes as an alternative
  to the single required registry shortcut. Reject conflicting sources.
  Preserve ID, flags, payload and exact order including empty payloads,
  binary bytes, descending IDs and optional metadata surrounding a
  required local type registry. Never treat optional 0x0002 as authority.
- Use existing header measurement, encoding and validated local type
  resolution. Preserve field identity, physical integer padding, explicit
  widths, and all no-feature and registry-only behavior.
- Reject zero and duplicate IDs, unsupported required metadata, malformed
  registries and missing authority before touching an external sink or
  consuming leaves. Cover known optional and unknown required IDs.
- Bound count and total extent before allocating feature indexes. Account
  for retained payload and index storage in the operation context. Enforce
  cancellation, live memory, header, output and scratch limits. Exercise
  exact and one-over bounds including the 65535-byte header ceiling.

## 3. Verify all transfer and storage paths

- Exercise measured and independent EOF sources with nonseekable output
  and verified create-only publication. Reopen and reuse borrowed metadata
  from a live reader. Check complete bytes and local identity after replay.
- Inject invalid metadata and late invalid content, verify temporary
  cleanup, release of live charges, fresh retry and occupied destination
  safety. Document what an external sink can retain after failure.
- Generate a multi-megabyte registered STRING with optional metadata on
  both sides of the registry. Verify every byte through file and forward
  reads, bounded transfers of at most 4096 bytes and a 128 KiB live cap.
  Record logical allocation and temporary peaks separately from RSS.

## 4. Evidence, integration and closure

- Run strict GCC Make and both Release configurations with OpenSSL,
  Zstd, Deflate and mapping enabled and disabled. Pass all CTests,
  installed consumers, 397 independent cases per build, lazy, mapped,
  buffered and large Blob regressions. Demonstrate detection of a wrong
  envelope expectation in a disposable installed consumer.
- Keep tested increments in English Conventional Commits on a development
  branch. Record exact revisions, reproducible commands, scope and
  results. Update status and only verified roadmap leaves. Synchronize
  architecture references and check before each commit.
- Check release readiness, licensing, final diff and remote ownership.
  Push fast-forward only. Verify every delivery CI job on the exact SHA,
  compare remote goal bytes to the assignment and apply RULES.md once.
  Push the isolated reset with evidence. Verify parent, idle bytes,
  clean main and all reset jobs before completing the native goal.
  Stop until the next invocation. No tags, release or force push.
