# Current goal

## DDM-53 · File and mapped random-access sources (5.2.2.2)

### Priority and baseline

Continue ROADMAP 5.2.2 after DDM-52. MemorySource defines checked
relative ranges with absolute diagnostics. DocumentReader already uses
a private window cache but a consumer of raw bytes has no public file
source independent of parser and profile decisions. Reuse the single
open file and bounded window implementation for both transfer paths.

### Required behavior

1. Expose a C++20 FileSource in ddm/storage.hpp with an explicit open
   operation, known 64-bit size, random access, absolute origin and
   relative exact read_at. Accept empty regular files. Reject missing,
   directory and embedded-NUL paths. Preserve identity across reads
   and copies. Never reopen a path to switch transfer methods.
2. Support nested bounded sections sharing the same handle, limits
   and cache. Validate start and length before adding the origin.
   Accept zero bytes at EOF. Reject overruns and maximum offsets with
   absolute diagnostics and no destination modification on preflight.
   Document partial transfer behavior for physical failures.
3. Allow buffered access and optional bounded read-only mapping.
   Respect the build switch and the requested window upper bound.
   Fall back for undersized windows, cross-window requests and denied
   retained-memory charges. Expose evidence of actual mapping use.
   Avoid any mandatory whole-file allocation or file-sized staging.
4. Apply shared OperationContext input accounting once per valid read,
   including cache hits. Check cancellation before opening and reading.
   Preserve physical read tracing for buffered transfers. Document
   lifetime, immutability, concurrency and resource requirements.

### Acceptance and evidence

- Start with a failing public client. Exercise the source build and an
  installed consumer. Test empty files, invalid opens, exact reads,
  range guards, nested origins and lifetime after releasing the root.
- Compare deterministic bytes at window boundaries, across windows,
  on repeated and out-of-order reads and in the final short window.
  Exercise mapped and buffered builds and distinguish real mappings
  from fallback. Cover shared budget exhaustion, cancellation, lease
  release and denied retention without changing file contents.
- Check a sparse offset beyond 4 GiB locally where supported, with a
  small read and bounded window. Verify on-disk identity after a path
  replacement where supported. Document platform-specific coverage.
- Compile with strict GCC and Clang and run focused ASan and UBSan.
  Run enabled and disabled Release CTests, installed clients, independent
  provider vectors, lazy, mapped and large Blob regression checks.
- Pin source and fixture revisions, record measured results and update
  implementation status, architecture and only the verified roadmap
  leaf. Check generated references and release readiness. Verify
  assignment and delivery on main with CI before the isolated RULES.md
  reset. Verify remote reset contents and CI before completion.

### Scope

Keep 5.2.2 open. Exclude stream and sink contracts, parser migration,
mutable mappings, publication, new formats, profile claims, changes to
companion repositories and release publication. Retain this assignment
on failure. Stop after verified closure.
