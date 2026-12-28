# DDM-09 · Bounded StandardDDM scalar streams and verified publication

Active assignment for ddm-core after verified reset 795ec01.
The owner requests autonomous roadmap progression and delivery to main.
Use AGENTS.md and RULES.md. Target the direct field-root subset of
ROADMAP 6.1.8.2 and 6.1.8.3, building on 6.1.8.1 and DDM-04.
Consult ddm-spec 104b8e5 and ddm-conformance 8821845 read-only.
Preserve the existing 1.0/1.1 grammar, decisions and corpus.

## Application outcome

Allow a C++20 caller to stream mixed STRING, BYTES, INT, UINT, BOOL
and NULL fields from known-length sources into a StandardDDM 1.1
field root. Support a non-seekable output and verified create-only
publication. A reader must be able to extract a selected typed payload
from a backing store or one known-size forward-only input. Preserve
the exact wire payload, including leading sign or magnitude bytes,
embedded NUL, explicit NULL, false and empty data. Return enough type
and extent information to distinguish an absent field from each state.

## A. Pin the observable gap

1. Inspect remote main, prior delivery and CI, active work, roadmap,
   architecture, implementation notes, grammar and independent examples.
   Review the existing byte-only streams, registry encoder, UTF-8 rules,
   field scanner, operation budgets and private publication lifecycle.
2. Demonstrate a missing typed behavior with a focused failing case.
   Use independent STD-FIELD-001 and streamed BYTES examples. Pin an
   exact mixed 1.1 document with hand-calculated widths and offsets.
   Never obtain expected output from the writer under test.
3. Keep old byte-only entry points and their rejection semantics.
   Include a disposable single-byte expected-output change and show
   that the installed test rejects the mismatch.

## B. Incremental type validation

1. Reuse the existing scalar and framing rules. Validate strings across
   arbitrary chunk boundaries including one-byte reads. Cover split
   multibyte characters, embedded zero, malformed continuation, overlong
   forms, surrogates, out-of-range code points and truncated final input.
   Preserve useful absolute offsets and field IDs on failure.
2. Reject invalid BOOL bytes, malformed fixed lengths, nonempty NULL
   and empty integers. Keep one logical signed and unsigned integer.
   Never narrow payloads to machine integers. Demonstrate values wider
   than eight bytes. Reject unsupported declarations explicitly.
3. Carry only bounded validation state between chunks. Do not concatenate
   a field, construct an entire document or buffer skipped large values.
   Avoid separate divergent rules for ordinary and streamed UTF-8.

## C. Bounded readers and writers

1. Provide typed reads using the existing registry and frame scanner.
   Reuse checked I/O and expose type and length for present values.
   Test ordinary and indexed lookup, absence and forward selection.
   Check framing through the end of a forward input, including after a
   match. Preserve the next byte of a concatenated stream on success.
2. Validate all supported stored scalar values through a bounded path
   suitable for staged verification. Document selective lookup versus
   whole-document validation. Honor read limits and cancellation.
3. Declare IDs, names, lengths and types before emission. Plan widths,
   registry size and total encoded bytes using checked arithmetic. Reject
   duplicates, invalid names, unsupported types, length overflow and
   output-cap violations before reading payloads or emitting a prefix.
4. Write the same framing as the ordinary encoder, without seeking or
   inventing a trailer. Consume exactly the declared length of each
   field in order. Support shared sources and reject short reads or
   failed writes. Document partial external output on late errors.
5. Exercise a multi-megabyte generated field under a small live allocation
   cap. Record encoded size, chunk bounds and charged peak. Cover exact
   limits, cancellation and lease release. Distinguish internal charges
   from process memory.

## D. Private staging and fresh output

1. Reuse DDM-04 private staging. Apply output and temporary-storage limits
   before consuming field payloads. Share the supplied OperationContext.
   Reopen the staged file and verify every supported value incrementally
   before committing at a new path. Do not overwrite a destination.
2. Demonstrate exact independent published bytes and bounded reopening.
   Exercise invalid final UTF-8, a short source, staging denial,
   cancellation during staged validation, existing target protection
   and retry with fresh streams after a pre-publication failure.
3. Inspect directory contents after failures and release all temporary
   charges. Keep publication guarantees aligned with existing fresh
   snapshots. Do not claim directory durability or rollback of a stream.

## E. Verification and delivery

- Include CMake, strict Make and installed-header coverage. Run Release
  provider-enabled and disabled builds, CTests, installed consumers,
  the 397-case corpus per configuration and lazy, mapped and large Blob
  regressions. Keep earlier DDM assignments intact.
- Document public usage, limitations, exact tested revisions, commands
  and results. Synchronize architecture, implementation status and
  roadmap. Add narrow stable leaves for the demonstrated capabilities.
  Leave nested paths, dynamic dispatch, unknown-length backpatching
  and other scalar encodings outside the assignment.
- Use incremental English Conventional Commits on a development branch.
  Check python3 tools/sync_roadmap_refs.py --check before every commit.
  Review the diff, license and release readiness. Push by fast-forward
  to main. Verify the remote SHA and all delivery CI including GCC,
  Clang, sanitizer, providers, Windows, macOS and corpus audit.
- After successful delivery compare the remote assignment with the
  accepted bytes. Apply RULES.md once, reset only GOAL.md, record
  evidence and delivery pins in the commit and push to main. Verify
  remote idle contents, parent, clean status and reset CI. Complete
  DDM-09 and stop. The next selection belongs to a subsequent run.

No new format decisions, tags, releases or companion repository edits.
