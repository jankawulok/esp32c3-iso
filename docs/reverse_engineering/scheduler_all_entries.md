# Pinned C3 scheduler entry adapter batch — 2026-11-15

All 34 pinned core entry slots now have component-owned target adapters for the
explicitly documented bounded profiles. Four programmer prerequisite slots are
collected separately. This is source/address coverage, **not a global scheduler
replacement receipt**, hardware qualification, or CIS support.

| Module-table offsets (hex) | Adapter group |
|---|---|
|6a0,6a4,6b0|Conflict, standalone retry, insertion|
|6a8,6bc,710|HUS, software, HS runtime dispatch|
|6ac,6e0,704,728,860|Arbiter/planner/alarm/slice init and gated default insert hook|
|6b4,6b8|Head timer programming and removal|
|6d8,6dc,6e4,6e8,6ec,6f0,6f4,6f8,6fc,864,908|Planner queries, mutation and canonical hook|
|700,708,70c|Alarm clear, program and set|
|714,718,71c,720,724,72c,730|Slice background/foreground/periodic operations|
|6c0,6c8,6d0,904 (separate prerequisites)|END, guarded common push, SKIP, END alias|

`c3_sched_entry_catalog_native_collect` is task-only, constructs a complete
catalog, checks each code address, and publishes its output only on success.
It does not bind owners, call entrypoints or install module-table routes.
`c3_sched_entry_catalog_complete` checks shape/offset/address availability only.
TX6d4, RX6cc and programmer initialization remain native. Native switches are
default OFF; normal player startup is unchanged.

## Evidence and semantic corrections

The pinned ROM GNU instruction exports, controller call sites and previously
checked Ghidra exports are the evidence. See
[specific planner contracts](scheduler_plan_entries.md),
[alarm contracts](scheduler_alarm_entries.md),
[init and getter profiles](scheduler_init_entries.md), and
[insertion ownership](scheduler_insert_entry.md).

Standalone retry6a4 accepts raw a0=node with no reliable return contract. It
requires exactly one current pending source record, retains its lease, performs
the bounded retry/publication and requests software dispatch when still deferred.
It does not admit a new node or rearm the head timer. Timer6b4 has no inputs or
reliable return; it publishes/reads back current roots and confirms HUS rearming
under the shared owner and saved-MIE gate. Unconfirmed native execution faults
and traps; it never fabricates success.

Timer validation now allows rearming during an owned cancellation callback:
this operation does not drain or mutate the cancellation FIFO. Callback identity,
open pass and lease remain intact. Cancellation/retry list mutation during that
pass remains refused. Sanitizer fixtures cover preservation and callback-time
future insertion/rearming.

Alarm clear(NULL) matches the recovered list behavior: empty gives0; nonempty
not-found gives2. Clear-last does not implicitly disable the timer. Planner
remove(NULL) is a no-op. Unchanged native conflict scalars can remain opaque after
a plan is removed; complete before-image equality is still mandatory. This
never authorizes dereferencing stale backing or invoking a callback. New unknown
nonzero conflict values are refused.

Canonical insert-hook860 is a separately disabled capability: the archive
canonical body and linked ROM ELF bytes disagree. The four init adapters do not
require that capability. Discovery of its target is not proof it can be enabled.
Slice init supports either a proven resident getter or an explicit, frozen,
independently prepared parameter result: the linked FLASH NVDS getter is not
silently called from a resident ISR path.

## Validation and remaining work

CONFIRMED offline: focused strict-warning ASan/UBSan tests, full receiver host
gate, normal player build, diagnostic build and all-switches-enabled build pass.
The temporary retained build was forcibly relinked after changing its linker
response file; merely rerunning Ninja had left an old ELF. The resulting ELF
SHA256 is `34ca74aa6ca7c14496fd1fc9248e621b4f82fa25f2f8b18720e3142e55a31ca1`.
Direct placement audit from planner/alarm/init/retry/timer roots reaches217 ELF
functions (41854 bytes), reports no direct code placement failures and four ROM
targets and29 unresolved indirect call sites. The retained canonical planner
hook disassembles to exactly `li a0,0; ret` (four bytes). The audit explicitly
reports **not fully closed**. Indirect services, data
residency, aggregate stack, IRQ context, timing and ROM internals remain unqualified.
Build products and logs remain outside the repository. No native entry, trap,
route installation, radio test or flash was executed.

Pinned IDF commit: `fff9895c82d744c7237be8847347bdd1b07c6643`.
Controller archive SHA256:
`2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
ROM ELF SHA256:
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
No chip revision was queried during this offline batch.

Next: supply independent source/lifetime and lifecycle proof providers; resolve
canonical hook baseline qualification; finish atomic full-route installation,
reset/wake integration and complete call/data/stack qualification. Then perform
bounded C3 tests before continuous BIS/ACL playback. Unknown profiles and planner
callback reentry are refused. No claim of support for all BLE traffic or CIS is
made by completing this catalog.
