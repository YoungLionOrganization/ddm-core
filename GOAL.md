# Current goal

## DDM-88 · Inspect verified SchemaDDM batch ranges (13.3.4.6)

Baseline 4d39383 closed DDM-87. Address the remaining record and range
inspection work in 13.3.4 using the existing SchemaBatch contracts from
7.1.9.4 through 7.1.9.6. A user inspecting separately stored blocks
should be able to locate complete encoded records by global ordinal
without guessing local offsets, silently substituting layouts or reading
every selected value through repeated single-row queries. Work in ddm-core.

### Command and trust boundaries

1. Add a read-only command and help for the following syntax. Repeat the
   final group for each source in order. Both physical numbers are positive.
   The logical key is shared. Paths are explicit. No directory discovery,
   latest layout selection, persistent manifest or catalog edits.

   ```text
   ddm-inspect schema-batch DIR SCHEMA REVISION FIRST COUNT [--hex] [--max-bytes N]
       --block FILE LAYOUT PHYSICAL_REVISION [--block FILE LAYOUT PHYSICAL_REVISION ...]
   ```

2. Use SchemaBatch::open on every source, including empty and out-of-range
   blocks. Require complete validation, exact catalog binding and matching
   1.1 physical descriptors. Preserve input order and distinct positions
   when the same path repeats. Do not parse wire bytes in the CLI.
3. Plan the half-open global row interval with plan_range. Return JSON
   with total batch rows, requested start and count, and ordered segments.
   Each nonempty intersection reports original block index, all four key
   numbers, first global and local row, row count, absolute file offset
   and encoded length. Default output excludes payload and path strings.
4. With --hex use read_page to include only the selected encoded record
   frames as lowercase hexadecimal on each segment. Preserve width,
   length prefixes and exact bytes. Keep ownership through printing.
   Finish all verification, range planning and transfers before stdout.
5. Accept one through 64 blocks, at most one million total rows, 256 MiB
   total source bytes and 4 MiB per catalog entry. Bound aggregate selected
   bytes to 16 MiB in both modes. Allow --max-bytes to lower that cap to
   zero. Use the shared inspection context for cumulative reads, work and
   live allocation. Reject malformed numbers, overflow, empty paths,
   misplaced options and incomplete block groups before file access.
6. Success returns 0, including zero rows at EOF. A positive count with
   no starting row returns 3 silently after batch verification. An invalid
   range that starts inside the batch but overruns it, a zero count beyond
   EOF, a failed binding, invalid data or resource exhaustion returns 1
   with a diagnostic. Syntax errors return 2. Never emit partial JSON on
   reader errors or clip an interval. No library API or wire changes.

### Acceptance and delivery

- Reproduce the missing command on the previous executable. Exercise the
  independent schema-catalog.md fixture and derived fixed and variable
  blocks, mixed layouts, empty and repeated inputs, crossing intervals,
  boundary and oversized requests, exact and insufficient budgets,
  missing entries, mismatches and corruption outside the selected range.
  Compare complete JSON and frame hex against independent byte slices.
  Verify unchanged files and no created paths on success and failure.
- Run Release CLI tests, strict GCC and Clang checks, ASan/UBSan CLI and
  a clean Makefile build. With mapping, OpenSSL, Zstd and Deflate enabled
  and disabled run full CTest, installed consumers and installed command
  tests, independent corpus with zero skips, and large Blob regressions
  with one and four workers. Check readiness without publishing.
- Pin code, specification and independent case revisions and record
  commands and results outside GOAL.md. Document CLI semantics, limits,
  stable-input assumptions and examples. Synchronize implementation
  status, architecture and roadmap. Audit the 13.3.4 command coverage
  before marking that parent and only check verified requirements.
- Keep incremental commits on a working branch. Confirm the remote
  assignment, fast-forward main and verify the delivered SHA and CI.
  Follow RULES.md once. Verify the exact reset and all reset CI jobs
  on remote main, then complete DDM-88 in Codex and stop.
