# Current goal

## DDM-69 · Atomic StandardDDM list edits with layout conversion (6.2.7)

A fixed list cannot accept a longer element through the ordinary
source-preserving edit path. Repacking first requires another document,
can exceed the final output budget and cannot express a change that
only becomes representable after a removal. Support one checked batch
and one final encoding using the existing StandardDDM modes 0 through 4.

### Public contract

1. Provide a named bounded writer operation on borrowed document bytes
   and ordered ListMutation inputs. Require an explicit target layout.
   Accept separate expansion and output caps, width growth policy and
   reader limits. Keep both existing mutation functions source compatible
   and preserve their implicit layout and opt-in fallback behavior.
2. Validate the source before changes. Apply indices and canonical guards
   to the current logical sequence. Validate each incoming value in the
   source registry. A guard conflict or invalid edit returns an error
   without modifying the input or publishing partial bytes.
3. Decide representability on the final values. Never silently fall back
   from an explicit target. Infer a homogeneous type from present items
   and preserve the source declaration when none remain. Reject loss of
   a typed empty or all-null declaration in mode 0. Distinguish empty
   values and NULL. Reject mixed types in homogeneous targets, invalid
   strides, unrepresentable NULLs and unsupported roots or target modes.
4. Share the existing mutation engine, resource accounting, width planner
   and feature handling. Do not serialize an intermediate document.
   Preserve ordered envelopes, registered records and scalar bytes.
   Reject unsafe width changes with opaque features. Keep cancellation,
   work limits and scratch lifetime visible through OperationContext.

### Verification and delivery

- Begin with a failing client. Compare every source and destination pair
  in the five-mode matrix with independent expected logical values.
  Use independent fixture bytes for a conversion and distinguish them
  from writer-generated cases. Check exact target modes and unchanged
  source bytes. Cover an intermediate mismatch repaired by later edits.
- Exercise an incompatible fixed append, successful conversion, nullable
  offsets, typed empty lists, ordered guarded mutations, invalid targets,
  malformed input, registry retention and output size boundaries. Verify
  short expansion budgets, cancellation and cleanup on failure.
- Check changed C++ with strict compiler warnings. Run Release suites
  with providers and mapping on and off, installed consumer checks and
  independent corpus regressions. Record revisions, commands, outcomes
  and limitations. Audit 6.2.7 and its children, and 6.2 before marking
  either complete. Synchronize architecture references and run readiness.
- Restrict changes to ddm-core. Keep WD-026 open. No new wire behavior,
  schema-row or mixed-root editing, Packed target edits or publication.
  Deliver by fast-forward to main. Verify exact CI and remote assignment,
  then follow RULES.md for the isolated reset. Verify remote bytes, parent
  and reset CI before completing this Codex goal and stopping.
