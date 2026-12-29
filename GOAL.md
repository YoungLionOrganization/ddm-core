# DDM-19 · Preserve opaque payloads and resolve dynamic scalar fields

Start from verified DDM-18 reset e14bf4f. The owner requests autonomous
roadmap progression and fast-forward delivery on main. Apply AGENTS.md
and RULES.md. Address the StandardDDM 1.1 field-root streaming portions
of 6.1.8.2 and 6.1.8.3. Use ddm-spec 104b8e5 and ddm-conformance
8821845 as read-only inputs. Follow the existing dynamic and opaque rules.

## Outcome

Make the independent dynamic-field.md document usable end to end in
bounded streaming operations. Preserve every byte of an OPAQUE value
with its own logical type. Resolve a scalar selected through a dynamic
registry declaration on direct and nested reads. Permit construction
and verified create-only publication using existing writer APIs.
No interpretation, execution, external access, canonical ordering or
new wire codes. No changes to companion repositories or releases.

## A. Evidence and contract

1. Check remote main, ownership, prior CI, history, architecture,
   roadmap, latest status, versioned grammar and independent vectors.
2. Reproduce the old rejection of the valid mixed dynamic and opaque
   fixture. Pin exact bytes and the unsupported repeated discriminator.
   Compare ordinary and streaming behavior. Preserve existing invalid
   cases, including 1.0 and unsupported types.
3. Keep OPAQUE distinct from BYTES. Keep canonicalization unsupported
   and disallow opaque MAP keys and SET members. Keep direct byte-only
   extraction restricted to statically declared BYTES. Do not relax
   custom type or container reference handling.

## B. Read, validate and skip

1. Use the existing numeric type width. Resolve exactly one dynamic
   discriminator within its declared extent. Reject short, recursive
   and unsupported tags before output. Return only the actual payload
   and its type and length. Direct scalar validation must still reject
   composite values. Full tree validation can descend through them.
2. Exercise direct selection and nested paths, static and dynamic
   OPAQUE, embedded zeros, invalid UTF-8 octets, empty and missing
   values, dynamic typed scalar validation, multi-byte tags and count
   boundaries. Validate on indexed and unindexed memory and forward
   sources with one-byte transfers. Leave the following sentinel unread.
3. Check useful absolute offsets and root IDs on malformed input.
   Exercise output limits and cancellation. Preserve skip semantics,
   complete validation, operation accounting and lease release.

## C. Write, stage and scale

1. Accept opaque leaves in direct and tree writers for measured and
   independent EOF sources. Use a concrete node under a dynamic field
   declaration. Count the discriminator exactly once. Never inject it
   into static field bodies. Verify registered and nested framing.
2. Match the independent fixture byte for byte with both tree publication
   paths and verified import. Check malformed input, scratch cleanup,
   retry, occupied target and no publication on failure. Cover a direct
   opaque write and nested opaque values. Preflight illegal identities.
3. Generate a multi-megabyte dynamic opaque payload in bounded chunks.
   Publish and project it, verify every byte, and check live and temporary
   storage under a 128 KiB live cap and 4096-byte transfers. Report exact
   measurements separately from RSS. Keep previous scale regressions.

## D. Verification and completion

1. Run strict Make and Release CMake with OpenSSL, Zstd, Deflate and
   mapping enabled and disabled. Run all CTests and installed consumers.
   Alter an expected opaque result in a disposable installed consumer
   and prove detection. Run 397 independent cases per configuration,
   lazy checks, mapped and buffered observations and large Blob cases.
2. Use an isolated development branch and incremental tested English
   Conventional Commits. Update usage, limitations, status, architecture
   and narrow verified roadmap leaves. Record exact revisions, procedures
   and observations. Verify generated references before every commit.
3. Check licensing, readiness, final diff and ownership. Deliver by
   normal fast-forward. Verify all CI jobs on the exact remote revision.
   Compare the accepted goal to remote main before applying RULES.md
   once. Push only the goal reset with evidence in its body. Verify
   remote parent, idle bytes, clean tree and reset CI before marking
   DDM-19 complete. Stop without tags, force pushes or another goal.
