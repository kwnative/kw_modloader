# Patch inspection and transactions

`<kwf/patch_tools.h>` provides the optional built-in `kwf.patch-tools` service,
major version 1. It extends ABI 1.0 without changing `kwf_host`, `kwf_context`,
or the older `kwf.patch-query` service. Existing plugins continue to use their
current callbacks. Public declarations are MIT licensed.

Obtain the service from a valid plugin context and check both its table size
and version before calling it:

```c
const struct kwf_patch_tools *tools = context->host->service(
    context->owner, KWF_PATCH_TOOLS_SERVICE, KWF_PATCH_TOOLS_VERSION);
if (!tools || tools->size < sizeof(*tools) || tools->version != KWF_PATCH_TOOLS_VERSION)
    return KWF_UNSUPPORTED; /* Or use a separately validated compatibility path. */
```

The returned table has process lifetime. Request buffers are borrowed only for
the duration of each call. No allocation ownership crosses the SDK boundary.
Initialize each request/result structure's `size` field to `sizeof(structure)`.
Larger structures are accepted; their unknown trailing fields are not written.

## Inspect current patches

`inspect(owner, address, length, index, record)` enumerates overlapping loader
reservations. Start at index zero and increment until `KWF_UNSUPPORTED`.
Each record includes the provider ID/state, reserved range, original snapshot,
last replacement, current bytes, and an integrity status:

- `KWF_PATCH_MATCH_RESERVED`: the unwritten reservation still matches its snapshot.
- `KWF_PATCH_MATCH_APPLIED`: live bytes match the provider's recorded replacement.
- `KWF_PATCH_FOREIGN_BYTES`: live bytes differ from the registered state.

Enumeration copies records rather than exposing reallocatable registry storage.
The provider ID is a borrowed process-lifetime string. A reserved range is not
necessarily an active patch; check `written`, integrity and provider state.

`read` accepts either `KWF_PATCH_CURRENT` or `KWF_PATCH_RECONSTRUCTED`. The latter
verifies every overlapping reservation against its current recorded state and
substitutes saved original bytes into the result. A foreign change returns
`KWF_CONFLICT` and leaves the output unchanged. It can reconstruct a span crossing
several reservations, including reservations owned by other plugins.

**Reconstructed does not mean pristine.** Unreserved bytes remain current bytes.
The loader cannot certify that an unregistered third-party hook was originally
part of the executable. Plugins must still validate semantics, supported layouts,
and dependencies. Inspection permits examination of a foreign change; it never
makes that change trusted or grants permission to overwrite it.

## Search a mapped PE image

Supply `kwf_patch_image` with the mapped module base, its known `SizeOfImage`,
and the desired view. These operations accept mapped Windows x86 PE32 images,
not raw executable files. Malformed headers, overlapping or out-of-range sections
are rejected. Headers and selected sections are read separately; inaccessible
unused gaps or discarded sections are not read just to inspect executable code.
A selected unreadable span fails instead of silently skipping potential matches.

`section` checks that a complete RVA span belongs to one section with the
required characteristics and none of the forbidden characteristics.
`find_unique` searches within such sections and an optional half-open RVA range.
`end_rva = 0` selects the end of the image. A null mask means exact bytes;
otherwise each mask byte selects significant **bits**. All-wildcard masks are
rejected. Patterns cannot cross section or requested-range boundaries.

The result distinguishes:

- `KWF_OK`: exactly one match; address and RVA are usable.
- `KWF_UNSUPPORTED`: no match.
- `KWF_CONFLICT`: at least two matches; address and RVA are zero.
- `KWF_ERROR`: invalid input, malformed image, unreadable memory or allocation failure.

`matches = 2` means at least two; the search stops when uniqueness is disproved.
Game-specific signatures and the interpretation of matched instructions belong
in the plugin, not in this generic service. Search is an installation/discovery
operation that allocates temporary storage; avoid running it every simulation tick.

## Reserve and change multiple sites

Build `kwf_patch_edit` entries with an address, length, exact original bytes and
replacement bytes. Each entry is limited to 64 bytes, matching the existing
loader registry. There is no fixed batch-count cap beyond representable sizes
and available memory. Batch entries must not overlap.

During `prepare`, call `reserve_batch`. It validates all expected bytes and
ownership before publishing any reservations. An exact, unwritten reservation
already owned by this plugin is accepted. Overlaps with another owner, different
ranges, foreign bytes, and already-written reservations fail. A failed batch
leaves the existing registry unchanged; it never writes target memory.

During `activate` or later on the owner thread:

```c
struct kwf_patch_report report = {0};
report.size = sizeof(report);
uint32_t status = tools->transact(owner, edits, edit_count, KWF_PATCH_APPLY, &report);
```

`transact` first snapshots caller-provided expected/replacement arrays, then
preflights every edit against the caller's exact reservations and live bytes.
It applies edits in input order. `KWF_PATCH_RESTORE` validates the recorded
replacement and restores edits in reverse order. Arrays must describe the same
original/replacement pair for both operations. Keep those arrays independently
of live target memory if they will be reused later.

A failed write attempts to undo every completed write in reverse execution order.
Undo checks the bytes it is about to replace and never overwrites a subsequent
foreign change. `completed` reports successful forward writes, `rolled_back`
reports successful undo writes, and `rollback_failed` reports blocked undo writes.
`failed_index` identifies the original input entry that failed; it is `UINT32_MAX`
on success. `failure_status` preserves the cause of the forward failure.

If undo is incomplete, the return value is `KWF_PATCH_ROLLBACK_INCOMPLETE`.
Ownership and applied-state records remain intact for the writes that could not
be undone. A plugin must treat this as a partially installed state, inspect it,
and report failure; it must not free code or trampolines that could still be used.
The service does not release reservations or unload hooked modules.

## Threading and lifecycle

All service operations require a registered plugin and the startup/engine owner
thread. Calls from `KwPluginEarlyProbe` return `KWF_BAD_PHASE`. Reserve only in
`prepare`; mutate only in `activate` or later. Worker-thread calls are rejected.
The registry lock serializes loader operations, but does not stop arbitrary
foreign writers or threads executing the target instructions.

**Transactions are failure recovery, not atomic publication to other threads.**
The plugin must choose a safe installation boundary or otherwise quiesce code
execution. The service neither suspends threads nor relocates instructions,
constructs trampolines, or proves that a candidate hook is semantically safe.

## Offline checks

Run the portable failure-injection and mapped-image tests:

```sh
make test-patch-tools
make test-patch-registry
```

Additional private engine examples can be passed through `PATCH_TEST_IMAGES`:

```sh
make test-patch-tools PATCH_TEST_IMAGES='/path/to/variant1.dat /path/to/variant2.dat'
```

The test maps those files locally and checks unique executable-section discovery;
it never starts the game. Engine files are not distributed with this repository.
`make startup-windows-test` also builds synthetic Windows startup fixtures whose
plugins exercise service negotiation, owner identity, phase/thread restrictions,
inspection, reconstructed reads, and apply/restore through the actual runtime DLL.
Run the generated fixtures with the native `winmm` override (Wine: `winmm=n,b`)
in the fixture directory, passing `fixture` as the first argument. Append
`headless` to exercise explicit managed startup. Both regular and detoured entry
fixtures are supported.
