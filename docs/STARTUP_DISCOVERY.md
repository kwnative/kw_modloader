# Startup discovery

Engine address discovery runs once per process before consumers use the shared
resolver cache. It validates PE sections, resolves complete bindings and leaves
public lookups closed unless every required binding resolves.

RTTI name discovery skips directly between possible name starts, then checks the
complete name and uniqueness. Locator/vtable checks and section permissions are
unchanged.

Masked code searches can share a temporary index of exact anchor-byte positions.
The index is bounded to 2 MiB, prioritizes compact rare-byte lists, and preserves
section ordering and boundaries, including overlapping sections. Every candidate
still passes the full mask and duplicate-match checks. Partial-mask patterns and
unindexed bytes use the ordinary scanner. Allocation refusal, exhausted budget or
inconsistent byte counts discard/avoid the index and retain ordinary scanning.

The caller's image must remain stable during read-only discovery, as required by
the resolver. These candidate lists never cache page permissions or authorize a
runtime patch. They are freed before discovery returns; only existing resolved
bindings and prefix metadata remain. Live patch-site guards are unchanged.
No plugin SDK ABI or executable-hash requirement is added.

Checks: `make test-pattern-anchor test-rtti-search test-prefix-index`.
