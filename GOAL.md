# Current goal

## DDM-89 · Publish verified BlobDDM byte and chunk edits from the CLI (13.3.5.2)

### Objective and boundary

Roadmap 13.3.5 requires explicit output and validation before publication.
Core already supports logical range and whole-chunk splices (10.5.4).
Expose these operations through the installed ddm-inspect executable so a
caller can edit a stable 1.1 mode 10 blob without writing a C++ client.
Keep the original file, fixed metadata widths and unaffected frames intact.
Use the existing public snapshot APIs and their staged validation and
create-only publication. Do not introduce an encoder or edit in place.

### Command and data contract

- Add help and dispatch for ddm-inspect blob-splice INPUT
  (--bytes | --chunks) FIRST REMOVE (--insert FILE | --delete)
  --output NEW_FILE [--chunk-bytes N] [--max-bytes N].
- Use zero-based unsigned decimal coordinates in the selected unit.
  Allow zero removal for insertion, including at the end. Require a
  positive removal for explicit deletion. Reject empty insertion files
  so accidental empty input cannot silently turn replacement into deletion.
- Accept binary insertion data from a stable regular file up to 16 MiB.
  Check length before allocation. Do not treat paths as URLs or commands.
  Never resolve keys, use implicit stdin, or overwrite a destination.
- Bound new raw chunks to 64 KiB by default, configurable from 1 byte
  to 16 MiB subject to existing length widths. Bound each input blob and
  output file to 64 MiB by default. Allow lowering this cap to 1 byte.
  Apply the inspection operation context. Retain existing provider limits.
- Parse the entire syntax before file access. Reject malformed, ambiguous,
  duplicate, missing and overflowing arguments with exit 2. Use exit 1
  and a diagnostic on stderr for input, range or publication failures.
  Print a single JSON summary on success only, identifying the operation,
  coordinate unit, first position, removal count and inserted byte count.
  Include no payload, filenames or secrets.

### Measurable acceptance

1. Demonstrate the missing command with a failing CLI regression on the
   previous implementation. Add it to the regular inspect test suite.
2. Use independent ddm-conformance blob-chunks.md controls. Compare exact
   raw frames for the two-chunk cross-boundary replacement, append,
   truncation, whole-chunk replacement and deletion down to zero chunks.
   Exercise binary insertion including zero bytes, verify extraction and
   full validation, and preserve unchanged frames byte for byte.
3. Prove the 61-byte append succeeds and 60 fails. Reject excess source
   size, fixed-width count overflow, out-of-range byte and chunk edits,
   an oversized or missing insertion, existing destinations and aliases.
   Assert no new files or altered inputs after pre-publication failure.
4. Check the final damaged chunk even when removing it. Fail closed for
   other profiles and the independent authenticated mode 13 vector.
   Cover a mixed raw/Zstd file, preserving a validated compressed frame
   with the provider and refusing publication when it is absent.
5. Exercise both provider configurations, installed commands, strict GCC,
   sanitizer and Make builds, CTest, installed consumers and independent
   corpus checks. Record actual commands, revisions, observations and
   limitations in durable documentation. Check roadmap references and
   local readiness without publishing a release.

### Delivery and closure

Update usage, implementation status, architecture and roadmap for the
verified leaf only. Keep key policy, new wire decisions, ABI changes and
other tools outside this assignment. Review and commit coherent increments.
Verify the accepted goal on remote main before fast-forward delivery.
Require successful CI on delivery before the separate RULES.md reset.
Verify its parent, exact remote contents and CI before native completion.
Stop after closing DDM-89.
