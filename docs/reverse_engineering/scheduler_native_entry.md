# Native scheduler entry mailbox shim

2026-11-14. `C3_CIS_RE_SCHED_NATIVE_ENTRY` defaults OFF. No firmware flash, route
installation, peripheral acknowledgement, native callback or device execution.
The enabled source was compiled/disassembled in isolation only.

## Entry evidence and scope

Original rev3 ROM SHA256
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
Static handlers and relative interrupt order are detailed in
[scheduler_dispatch.md](scheduler_dispatch.md). Direct original instructions:

| Handler tail | Native scheduler route |
|---|---|
|4002ead2..ead6 HS timer|IP+710 alarm timer ISR|
|4002eb0e..eb12 HUS timer|IP+6a8 event-start ISR|
|4002ec02..ec06 software|IP+6bc deferred-cancel ISR|

Each handler disables/acknowledges its source before the tail call. The selected
scheduler bodies do not consume incoming a0 as an entry argument: HS obtains
coarse/fine through the time getter; HUS independently obtains controller time;
SW obtains the deferred-list count. The outer RWIP ISR does not use a scheduler
return value. The shim defines its OWN ordinary void call/tail-call functions;
no undocumented native function prototype was declared or called. These are NOT
machine vector functions and do not emit an interrupt-return instruction.

The native programmer, LLD and all unrelated interrupt sources remain untouched.
No address/layout from H4 was transplanted. This is a pinned C3 boundary only.

## Mailbox implementation

`c3_sched_entry_box_t` is a private fixed28-byte component object with a generation/
two-owner-epoch ticket, pending sources, unexpected sources, armed state and
sticky fault. It is not a controller structure layout. Pure operations require
external serialization; the enabled native shim supplies that serialization
ONLY for its own mailbox. It does not make the engine/dispatcher concurrent.

Three private IRAM entry functions post constant HS/HUS/SW component bits via a
single IRAM helper into a DRAM mailbox. They do not call the engine, validate its
large state, schedule tasks, allocate, format logs or inspect native queues.
A valid call while unarmed/faulted is retained as unexpected pending work and
latches fault. It is not silently discarded. No force-clear/reset API exists.

The C3 single-core M-mode shim briefly clears MSTATUS.MIE and restores only its
saved MIE bit, with compiler memory barriers around protected accesses. This uses
the pinned SDK CSR definitions; the single-core non-atomic CAS fallback in
`components/riscv/include/riscv/rv_utils.h` supplies a comparable saved-MIE pattern.
The mailbox needs global maskable-interrupt exclusion rather than an assumption
that an RTOS priority threshold excludes every controller source. TEE/user mode
is explicitly rejected. This does not exclude an NMI, qualify arbitrary interrupt
nesting or establish real latency. No inline assembly controller ABI is guessed.

Task-side arm/disarm/peek/transfer APIs refuse ISR context. Arm establishes mailbox
identity only; it does NOT prove controller ownership, route installation or
quiescence. The caller must stop/verify entry producers before disarm/rebind.
A call after disarm faults the mailbox, preventing silent adoption by a new epoch.

Transfer takes a pending snapshot under the short MIE mask, then releases the
mask before posting to `c3_sched_dispatch`. New entries can accumulate meanwhile.
If posting fails, captured bits are ORed back with those new bits and mailbox
fault is latched. If the ticket is stale, take refuses before clearing bits.
The caller still serializes all engine/dispatcher task access independently.

Targets are exposed only by the enabled task-side target API. With the flag OFF,
all native APIs refuse and preserve outputs; no no-op entry address is exposed.
The three targets alone are not a complete34-route replacement image. No
`r_ip_funcs_p`, table, native list, timer or RF register is changed by the API.

## Compiled closure and tests

CONFIRMED isolated actual-C3 compilation using the diagnostic build's compiler
command with the one native-entry flag enabled. Symbol table and disassembly:

- HS/HUS/SW functions and their entry helper are in `.iram1.*` sections.
- The only call from the entry helper is `c3_sched_entry_box_post`, also IRAM.
- Post helper has no external call or data dependency; its fields are addressed
  through the DRAM mailbox. The mailbox symbol is28bytes in `.dram1.*`.
- No engine, task/RTOS, heap, logger or libc call is in that entry call path.
  Task-only APIs naturally have separate engine/RTOS dependencies.
- Own stack frames: each source thunk16bytes, shared entry16bytes, post0bytes.
  Combined source-to-post path32bytes excludes native outer ISR frames and any
  linker-generated code; it is not measured worst-case interrupt stack/timing.

Audit objects/disassembly/stack files are outside Git under
`/private/tmp/c3-entry-enabled-audit`. Section placement in these objects is not
proof of final live linker placement or cache-disabled execution safety.

Host strict-warning ASan/UBSan mailbox tests PASS for capture/repost ordering,
64before/during source combinations, failed transfer retention, stale epochs,
no reuse after unexpected entry/fault, alias rejection and native-OFF outputs.
Hardware interrupt concurrency is not simulated by those sequential fixtures.
Normal/diagnostic firmware builds retain the option OFF; full validation is
recorded in `../validation.md`.

## Remaining before installation

The entry only latches. It neither wakes an owner nor services real-time radio
callbacks. An installer must first supply and qualify bounded dispatch latency,
real IRQ/context binding and serialization, native producer/list/active-pointer
publication, actual post-start kick handling with skip receipts, callback/backing
proof, timer/sleep/coexistence handover and reset/reinstallation. Installing these
mailbox-only routes into working playback now would not constitute a functional
scheduler replacement. Native callback/engine IRAM closure remains separate.

Next hardware experiment, when hardware testing resumes: invoke our
own enabled thunks under a bounded diagnostic WITHOUT replacing native routes,
verify saved interrupt state and source retention, then measure transfer latency.
No such experiment was run in this offline implementation batch.
