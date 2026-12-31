# Current goal

## DDM-60 · Append a versioned segment through transactional publication

Deliver 5.2.4.4 on top of 526b31d. When a new registry or independent
width context is needed, let a caller keep the old children intact and
add one independently framed segment. Use the existing ContainerDDM 1.1
directory and StandardDDM 1.1 field grammar. No new segment wire code.

### Scope and identity

1. Add an explicit NEW_SEGMENT operation to the public storage API.
   Accept a stable source container path, fresh destination, new section
   ID and exact stored length from a sequential stream. The appended
   section is required and plaintext. It must be a complete 1.1 Standard
   field root with its own declarations and widths. Reject duplicate IDs,
   zero lengths, incompatible roots, malformed input and wrong versions.
2. Fully validate the original before extending it. Preserve old directory
   order, IDs, flags, profiles, stored child bytes and parent envelopes.
   Recalculate offsets and lengths with checked arithmetic. Keep existing
   parent widths unless explicit reencoding permits necessary growth.
   Never silently change a child's reference width or registry.
3. Validate references in the completed parent scope. A new field may
   refer to a known existing sibling by section ID. A dangling reference
   must abort publication. Verify that a prior child still resolves after
   its absolute offset moves. Preserve opaque optional extents.

### Transaction and bounds

4. Reuse streamed container staging and fresh-name publication. Bound
   section metadata, payload transfers, file size, output and temporary
   storage. Enforce operation context cancellation and work checks.
   Consume exactly the declared segment length on success, leaving any
   suffix available. Document partial consumption on failure.
5. Validate the staged container and segment before visibility. Preserve
   both source and an existing destination. Reject name collisions and
   clean temporary files on error. Do not alter the replacement contract
   of existing streamed operations. Document directory assumptions,
   snapshot visibility, durability and caller serialization.

### Verification and close

- Begin with a failing public client and an independent StandardDDM input.
  Exercise registry isolation, stable references, exact stored bytes,
  duplicate IDs, one-to-two-byte width growth with rejection and opt-in,
  short input, staged validation failures, resource limits and cancellation.
  Check both source-tree and installed consumers and unchanged source bytes.
- Run strict GCC and Clang checks, focused ASan/UBSan, provider and mmap
  enabled and disabled Release suites, installed clients, independent
  vectors, lazy, mapped, buffered and large Blob regressions. Pin companion
  revisions and distinguish local operation tests from independent inputs.
- Document evidence and review all four children of 5.2.4. Close the
  verified leaf and parent only with supporting tests and implementation
  paths. Keep WD-009 open for persisted policy decisions. No allocation
  manager, implicit policy selection, new grammar, release or tag.
- Check roadmap links and release readiness. Fast-forward main, verify
  exact CI and compare the remote goal with this assignment. Follow
  RULES.md for an isolated reset and verify remote bytes and CI before
  completing the native goal and stopping.
