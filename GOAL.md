# DDM-25 · Bit-packed UINT as a bounded sequence target

Start at verified DDM-24 reset d127035. The owner requests roadmap
selection and normal fast-forward delivery on main. Apply AGENTS.md
and RULES.md. Extend conversion under 6.2.7 using existing 8.1.2 and
8.1.4 support. Pin ddm-spec 104b8e5 and ddm-conformance 8821845 as
read-only references.

## 1. Reproduce and define the boundary

- Check remote main, clean ownership, open work, previous CI and reset.
  Read applicable architecture, status, FORMAT-1.1.md mode 8, current
  sequence and dedicated UINT writers, reader and independent fixtures.
- Demonstrate rejection of target 8 by the generic sequence API.
  Preserve existing API signatures and mode assignments. Use an
  explicit SequenceLayout choice, with no automatic layout changes.
- Accept only PackedDDM and homogeneous built-in UINT values whose
  nonempty little-endian magnitudes fit 64 bits. Accept zero extension
  without truncating significant bits. Preserve logical UINT values,
  including zero, and document minimal byte representation on read.
  Reject NULL, non-UINT, mixed values, unsupported profiles and type
  registry misuse. No new identifiers, formats or companion changes.

## 2. Encode with bounded resources

- Share bit emission between the dedicated and generic paths. Preserve
  the existing layout planner and exact low-bit-first order, including
  cross-byte values, final zero padding and the 64-bit boundary.
- Choose the minimum common bit width, at least one. Check bit and
  byte extent arithmetic and available output before reserving the
  payload. Do not allocate a second list of host integers. Account
  for inspection work, cancellation and live/output limits.
- Retain explicit metadata widths, feature order and supplied payloads.
  Preserve existing list descriptor support. Do not discard unknown
  required metadata. Do not silently change width on count overflow.
- Exercise direct construction, legacy and separately bounded repacking
  and readback. Keep the original independent output/expansion caps,
  source ownership and cancellation contracts intact.

## 3. Demonstrate interoperability and limits

- Compare complete bytes with packed-bits.md and verify the independent
  malformed padding and truncation cases. Cover all bit widths 1–64,
  count boundaries 255/256, empty input, padded zero, maximum UINT64,
  repeated values, non-native metadata and optional envelopes.
- Convert StandardDDM layouts 0 through 4 and PackedDDM runs and
  dictionaries to mode 8. Repack to a standard layout and verify
  ordinal values and minimal bytes. Include invalid types, bad source
  indices, oversized magnitudes and exact and short resource caps.
  Verify release after failure, unchanged source and fresh retry.
- Compile a disposable installed client and show that changing a
  single expected payload byte causes a failure. Run strict GCC Make
  and Release CMake with OpenSSL, Zstd, Deflate and mapping enabled
  and disabled. Pass all CTests, installed consumers, 397 independent
  cases per build, lazy, mapped, buffered and large Blob regressions.

## 4. Delivery and closure

- Use a development branch and incremental tested English Conventional
  Commits. Record exact revisions, commands, evidence and boundaries.
  Update status and verified roadmap children, synchronize architecture
  references and check them before every commit. Keep parents open.
- Verify licensing, readiness, final diff and remote ownership. Deliver
  fast-forward to main. Verify every delivery job and accepted goal
  bytes before applying RULES.md once. Push an isolated reset with
  evidence. Confirm remote parent, idle bytes, clean tree and reset
  CI before completing the native goal. Stop until the next invocation.
  No tags, releases, force push or unrelated work.
