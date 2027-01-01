# Current goal

## DDM-85 · Inspect ContainerDDM sections and dependencies (13.3.4.3)

Make the public reader's section directory and dependency graph available to
operators through the installed ddm-inspect tool. The existing validate command
can report a bad child but cannot inventory stored extents or show which
sections a change could affect. Close this part of roadmap 13.3.4 only.
The previous assignment closed on eea5e30. Work in ddm-core and preserve the
existing 1.0 and 1.1 reader, provider and conformance contracts.

### Command contract

1. Add sections FILE to help and dispatch. Emit one JSON array in directory
   order. Each object carries numeric id, raw profile, absolute offset and
   stored length plus required and encrypted booleans. Include opaque optional
   entries and encrypted extents. Do not expose stored bytes or key material.
2. Add sections FILE --id ID. Return the matching directory object even when
   there is no way to decode the child. Preserve unsigned 64-bit identity.
   Return 3 with both streams empty for absence in a valid directory.
3. Add sections FILE --dependencies [--max-references N]. Return an array
   of numeric source and target pairs as JSON objects. Use the reader's
   sorted unique immediate edges. Complete validation before emitting JSON.
   Count decoded references before deduplication. Allow a smaller cap down
   to zero and reject values above the default of 1,000,000.
4. Return 0 for successful queries including empty results. Reject invalid
   syntax, mixed options, signs, trailing characters and overflow with usage
   and status 2 before file access. Report input, profile, validation and
   limit failures on stderr with status 1 and no partial JSON.
5. Accept ContainerDDM only. Use DocumentReader::open_file, sections and
   section_dependencies with one bounded operation context per command
   (1 GiB input, 256 MiB live allocations, 256 Mi work units). Keep metadata
   access independent of child parsing and authentication. Do not resolve
   keys or external resources, change any input or create output files.
   No new wire decisions, public library API, dependencies or release changes.

### Acceptance and evidence

- First reproduce the missing command with a failing CLI test. Check exact
  parsed JSON, order, byte ranges and flags against independently constructed
  controls and ddm-conformance complete-layouts.md and container-encrypted.md.
  Verify successful metadata inspection when full child validation fails.
- Exercise missing IDs, malformed directories, unsupported required sections,
  wrong profiles, truncated input and malformed argument combinations.
  Check successful and dangling references, duplicate edges, ordering, exact
  and exceeded caps, empty results and immutable inputs on success and error.
- Test the Release CLI, strict GCC and Clang diagnostics, sanitizer build and
  Makefile path. Run CTest and installed consumers with optional providers
  and mmap enabled and disabled. Run the installed command tests and all
  independent corpus cases without skips in both configurations. Include
  serial and parallel blob checks and release readiness without publishing.
- Document syntax, error and trust boundaries, examples, implementation and
  test paths, pinned revisions, commands and observed results. Update getting
  started, implementation status and synchronized architecture and roadmap
  references. Check only the verified leaf after reviewing test evidence.

### Delivery and close

Use a working branch and English incremental commits. Verify this assignment
on main and compare it again before fast-forward delivery. Review the final
diff and verify all push CI jobs against the delivered SHA. Preserve evidence
outside this file. Apply RULES.md once, verify the exact remote reset and its
CI, then complete DDM-85 in Codex and stop. Preserve the goal on failure.
