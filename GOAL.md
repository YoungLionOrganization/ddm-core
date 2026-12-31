# Current goal

## DDM-57 · Explicit growth limits for StandardDDM field replacements

Deliver roadmap 5.2.4.1 on top of the DDM-56 file transaction at 523ac07.
A five-byte field can become six bytes without widening a single metadata
slot. A simultaneous shrink can even hide growth from a file-size check.
Give callers a way to enforce the original extent of each edited value
and a separate choice to grow dynamic data with exact framing.

### Public contract

1. Expose a native, synchronous file operation for a nonempty batch of
   replacements of present StandardDDM root STRING and BYTES fields.
   Keep existing edit functions, defaults and insertion semantics intact.
   Require explicit value and metadata policies. Document input lifetime,
   writer serialization, trust boundary and atomic visibility guarantees.
2. STRICT compares the requested payload byte count against the original
   LEN of that ID. Allow equal and shorter replacements, including empty.
   Reject the first oversized field in source order with a constraint
   error identifying that field and frame. Never use net file growth,
   code point counts, spare metadata capacity or padding as an allowance.
3. VALUE_GROW permits a larger dynamic payload. Use existing validated
   metadata planning to retain widths when possible. Reject a required
   width change under the reject setting. With explicit reencoding,
   recalculate lengths and dependent framing, keeping unrelated values,
   field identities, ordering, version and compatible features intact.
4. Reject missing and duplicate targets, removal requests, unsupported
   types and invalid policy values. Preserve UTF-8 validation and the
   distinction between empty and absent. Never fall back to insertion.
   Keep the existing bounded planner, staging, validation and publication
   path. Apply limits and cancellation before visibility. Preserve the
   existing durability error semantics after replacement.

### Verification and delivery

- Start with a failing public client. Exercise an independent 42-byte
  StandardDDM fixture and assert exact on-disk bytes, including a mixed
  batch with unchanged total size. Check equal, smaller, empty and larger
  values, 255/256 transitions, explicit width rejection and widening,
  multibyte text and malformed UTF-8. Reopen and validate successful edits.
- Check errors, original bytes and staging cleanup on rejection, including
  invalid requests, budget exhaustion and cancellation. Exercise source
  and installed package clients, strict GCC and Clang builds and focused
  ASan/UBSan tests. Keep Make and CMake test registration in sync.
- Run Release provider-enabled and disabled suites and installed consumers,
  the pinned independent corpus, lazy, mapped, buffered and large Blob
  regressions. Record tested revisions, procedures, observations and
  limitations outside GOAL.md. Check roadmap links and release readiness.
- Keep WD-009 open. Use the existing ddm-spec bootstrap and 1.1 grammar.
  Assign no wire identifiers, schema policy, overflow marker, relocation
  or segment semantics. No new profile, concurrency guarantee or release.
  Close only 5.2.4.1 after verification. Leave its parent and siblings open.
- Deliver via fast-forward main, verify all required CI jobs at the exact
  revision, compare the remote assignment, then follow RULES.md for the
  isolated reset and verify remote bytes and CI before native completion.
