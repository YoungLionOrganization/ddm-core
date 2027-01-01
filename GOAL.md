# Current goal

## DDM-73 · Discover and fit overflow under a block budget (7.1.8.4)

The DDM-72 interface requires an exact list of fields that must all
grow. A caller that only has a validated document cannot use it without
first discovering which columns overflow. Add an opt-in policy that
discovers these columns during the checked rewrite and limits the total
increase in fixed slot storage across the block.

### Public behavior

1. Provide separate C++ reader and fresh-file operations for SchemaDDM
   1.1 modes 9 and 12. Accept a per-growing-field capacity ceiling and
   an aggregate added-slot-byte limit. Preserve all existing overloads
   and the strict semantics of explicit selections. Do not persist a
   policy or change grammar, feature negotiation or catalog identity.
2. Grow exactly the columns with stored payloads larger than their
   current capacity. Fit each to the maximum encoded size across rows.
   Keep every other capacity unchanged even when already above the
   ceiling. Do not use absent defaults to decide growth. Preserve bitmap
   states, dynamic prefixes, optional features, flags, descriptor order,
   metadata widths and logical schema identity.
3. Bound gross slot growth by the sum of each width increase times
   the row count, including missing and NULL slots. Do not subtract
   removed tails. Accept equality. Reject any excess before encoding
   with a field diagnostic in physical order. Reject no growth as a
   constraint violation. Never publish a subset or widen metadata.
4. Reuse migration and publication. No preliminary discovery pass over
   records, intermediate documents or per-column encoders. Use bounded
   scratch, checked arithmetic, cancellation and inherited context.
   Retain old readers and reject overwrites. Support the existing
   durable option with its documented platform limitations.

### Acceptance and evidence

- Begin with a failing client using the independent two-overflow example
  from schema-capacity.md. Compare exact bytes and a single output
  charge. Prove that six added slot bytes fit and five fail even though
  the encoded document shrinks. Exercise a short field ceiling, no
  overflow, invalid source, unsupported layout and budget failures.
- Cover a hybrid block with unequal maxima, dynamic NULL and empty
  values, a larger absent default and an already-inline wide column.
  Verify physical widths, stored states, resolved values and aggregate
  accounting across rows. Keep same-core controls distinct from
  independent inputs. Check failed publication isolation and cleanup.
- Run strict GCC and Clang checks, sanitizer migration tests, Makefile
  integration, Release CTests and installed consumers with mapping and
  providers enabled and disabled, plus independent corpus regressions.
  Document revisions, commands, measured results, complexity, examples
  and limits. Update implementation status and synchronize architecture
  and roadmap 7.1.8.4. Keep 7.1.8 and WD-009, WD-026 and WD-027 open.
- Verify readiness and deliver by normal fast-forward to main. Check
  the exact delivery CI and assignment before the isolated RULES.md
  reset. Verify remote reset content, ancestry and CI before completing
  DDM-73 in Codex. No release or follow-on goal in this invocation.
