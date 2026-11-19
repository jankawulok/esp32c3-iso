# Scheduler backend and native runtime — 2026-11-15

## Scope and evidence

This is source implementation and host/target-build validation. No firmware was
flashed, native hook installed, callback executed, or native state modified during
this work. All new native mutation paths are default OFF.

Pinned ESP-IDF commit: `fff9895c82d744c7237be8847347bdd1b07c6643`.
C3 archive SHA256: `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
ECO3 ROM ELF SHA256: `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.

Read-only Ghidra export now works using installed JDK27 and the existing C3 ROM
project. REA's configured JDK26 path remains stale; no configuration was changed.
Ghidra output was cross-checked against original instructions and relocations.
Decompiler-inferred prototypes are not ABI evidence by themselves, especially
registers live only on assert/debug branches. Temporary exports stay outside Git.

## Implemented

- Owned END/SKIP traversal with exact per-entry callback and retirement receipts.
  A failed callback, changed queue, uncertain commit or sleep release retains
  ownership and faults the model. No speculative rollback or forced lease release.
- Default-OFF native software queue retirement, checked against the complete
  captured preimage. Hardware descriptor state is not overwritten by retirement.
- Nonzero kick handling joins native state update, bounded owned skip traversal,
  fresh getter polling and exact barrier acknowledgement.
- Arbiter list/active publication preserves opaque producer bytes and validates
  every registered identity before writing and independently reading back.
- Alarm/planner/slice publication imports initial native state, preserves opaque
  bytes and uses independent namespace identities. Cached native state detects
  unhandled writers. Clock-wrap state and conflict pointer are explicitly modeled.
- ISR callback composition publishes current state before native callbacks and
  checks programmer/backing ownership after callbacks. Native calls use recovered
  register conventions, not guessed function-pointer declarations.
- Runtime joins mailbox delivery, dispatch, kick, publication and timer intents.
  Empty-state pause/resume requires independently quiescent timer ownership.
- Pre-packer common-push guard rejects a leased physical backing before native
  packet programming. It validates one exact descriptor publication per logical
  START. A second push fails closed; multi-descriptor producers need explicit
  child identities before support can be claimed.

The common programmer call uses the pinned ROM entry `0x40001540`, bypassing the
project's diagnostic GNU wrapper. This is C3 ECO3 evidence, not a portable address.
Physical activity records are mapped through the native mapper using recovered
90-byte stride; no native C structure is invented.

## Route corrections

Runtime target discovery supplies HS `0x710`, HUS `0x6a8`, software `0x6bc`,
END `0x6c0` and `0x904`, SKIP `0x6d0`. `0x6d4` is TX and remains native.
Common-push guard targets `0x6c8`. Returning thunk addresses does not install them
or establish complete coverage. Native RX/TX and BLE baseband packing are retained.

## Validation and limits

Focused engine tests pass ASan/UBSan, including all16 programmer slots and wrap,
callback-once protection, normalization, publication failures, stale native state,
alarm/planner removal, slice changes and opaque-byte preservation. OFF seams refuse
operations without changing outputs. Firmware builds check source/link viability;
IRAM placement alone does not establish ISR stack, data residency or timing safety.

Latest validation: full receiver host gate PASS; normal, diagnostic and enabled
retained-symbol C3 firmware builds PASS. Enabled image SHA256 (ELF):
`347eeb8ecb06edaaa3a254a5921b6d5dfdf9399cb52d942ac63709ab9bf1fc05`.
Selected runtime direct closure reaches188 ELF functions/33190 function bytes,
with zero placement failures and27 unresolved indirect sites. This byte count is
not total firmware RAM consumption. Full closure, data residency and aggregate
ISR stack/timing remain unqualified. Auxiliary native binder was retained in the
link; dynamic callback targets are not automatically traversed by this audit.

## Remaining programming

Slice raw-register codecs for seven entries are now implemented; see
[slice entry adapter](scheduler_slice_entry.md). Default-OFF native thunks and publication/restart service now exist, including
opt-in excluded task entry. None are installed or hardware-qualified.

1. Evidence-backed raw adapters for remaining arbiter/planner/alarm/slice API entry
   slots, including task-context producers, return values and pointer lifetime.
2. Atomic complete-route takeover and restoration, with independent live route
   verification; target discovery and mailbox arming are not that installer.
3. Native initialization/reset/wake and sleep interlocks. Empty model pause/resume
   is only a building block and does not intercept controller reset or wake.
4. Wire qualified producer/source/awake/reset providers, and prove all programmer
   calls traverse the pre-packer guard. Account for multi-descriptor producers.
5. Re-run retained-code closure, aggregate ISR stack and failure-path audit, then
   hardware qualification across event families, stereo BIS and simultaneous ACL.

These are software integration gaps, not evidence of a hardware limitation.
The current player continues to use its existing scheduler path. This batch does
not claim global replacement or radio stability of the new native runtime.

## Removal follow-up — 2026-11-15

Disabled native removal entry/publication/HUS rearm composition now exists;
see [removal evidence and validation](scheduler_remove_entry.md). Separate opt-in
excluded clock/timer services support task-context head removal without changing
existing ISR defaults. No global takeover or producer-route qualification is
claimed. Remaining insertion/conflict/retry/lifecycle integration is unchanged.

## Insertion/conflict follow-up — 2026-11-15

Disabled native insertion/conflict entries and complete bounded insertion/
head-timer/retry/SW-request composition now exist. Source providers, remaining
entry routes, native lifecycle and atomic takeover remain unimplemented or
unqualified. See [current insertion scope](scheduler_insert_entry.md).
