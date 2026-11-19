# Scheduler work latch and bounded dispatch

2026-11-14. New `c3_sched_dispatch` composes the existing engine and bound timer
services. It is serialized task/component code, NOT a native interrupt handler.
No native entry/table/list/global changes, MMIO, firmware flash or device test.

## Native evidence

CONFIRMED original rev3 ROM SHA256
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
GNU original-image disassembly is retained outside Git. No new Ghidra/REA export
or runtime evidence is claimed. These addresses describe the pinned C3 only.

| Original instructions | Observed flow |
|---|---|
|r_rwip_isr4002f4f2..510|test raw a0 bit400, write400 to60031018, call modules+2d0|
|4002f512..530|test bit800, write800 to60031018, call modules+2d8|
|4002f5b2..5ce|test bit1000, write1000 to60031018, call modules+2bc|
|r_rwip_timer_hs_handler4002eaa2..ead6|write -1 sleep mirror+0, clear control bit400; conditional config-dependent shadow write; route IP+710|
|r_rwip_timer_hus_handler4002ead8..eb12|write -1 sleep mirror+4, clear control bit800; conditional shadow write; route IP+6a8|
|r_rwip_sw_int_handler4002ebdc..ec06|clear control bit1000; conditional shadow write; route IP+6bc|
|r_rwip_sw_int_req4002f4b0..f4ea|write1000 to60031018; conditional shadow write; update6003100c and60031000|

The outer ISR handles other sources between these branches. HS -> HUS -> SW is
relative scheduler-source order, not the complete native interrupt order. A
handler has already changed/acknowledged hardware before calling the scheduler
route, so dropping a route's work on software BUSY would need independent
redelivery proof. Raw register writes here do not establish all silicon read/
clear semantics or authorize reproducing them outside native ownership.

`decode_irq` extracts only400/800/1000 from a caller-captured ISR input, returning
component HS/HUS/SW bits and every remaining raw bit unchanged. In particular,
10ms, wakeup, cryptographic, programmer or other native sources are not stolen
by the decoder. It never reads or writes a register. No native request helper
or guessed native prototype was added.

## Pending work and lifetime

The latch binds an engine generation and BOTH independent timer-owner epochs.
Initialization requires component timer ownership in a valid engine. Initialization
is for fresh storage only; it cannot reset live or uncertain dispatch state.
Stale tickets/unknown source bits refuse without mutation.

`post` ORs component work bits and is allowed inside a supplied driver callback
or timer service while dispatch is running. EVERY access must be externally
serialized. These plain fields have no concurrency/atomic/ISR guarantee. A future
native entry must prove interrupt masking/serialization and IRAM closure first.
No unmasked interrupt or second task may call this API concurrently.

`run` snapshots initially pending sources and executes at most one engine step
per source in relative HS/HUS/SW order. Budget1..3 limits attempts. It clears a
bit BEFORE executing the step. Consequently a same-source post during that step
survives for a later pass. Continuations and callback-created deferred work also
remain pending. A callback cannot recursively run the dispatcher. A busy engine
or either busy timer command refuses the pass without consuming work/output.

WAIT/IDLE reaches timer planning; successful starts with further pending heads
retain HUS continuation; due alarms with further heads retain HS continuation.
Deferred work retains SW notification. This is a bounded component policy,
not instruction-identical native ISR replay. Each engine step samples fresh time;
multiple hardware expirations may coalesce into one work bit, not an event count.
The existing engine, queue and callback receipts remain authoritative.

After STARTED, `kick_check_required` explicitly reports that native post-start
kick-delay processing remains owed. This dispatcher does not execute or silently
acknowledge that programmer skip path. See `start_isr_skip.md`.

## Persistent timer intents

HS/HUS rearm requests stay in the latch after `run`. They do not disappear merely
because a returned result was ignored or a service is unavailable. `apply_timers`
uses the existing engine HS/HUS services, each with fresh calendar/time, owner
epoch, write/readback and post-write checks. At most two services run per call.
A null/refusing/busy service leaves its intent pending. A confirmed service clears
that intent only when no new same-source notification is pending.

A post during a setter keeps new work pending, invalidating the prior rearm
intent. `run` cannot enter while a timer command is busy, so new work cannot be
consumed by an overlapping callback. The next run derives a fresh timer intent.
An unconfirmed/possibly partial setter latches dispatcher and engine uncertainty;
it retains intent/work and forbids another attempt. No rollback/native fallback
or forced ownership release is performed.

Unknown callback outcomes or epoch changes during a pass similarly stop later
callbacks, retain affected work and latch both timer owners uncertain. This is
not a safe handover or backing-retirement receipt.

## Verification and remaining gates

Focused strict-warning ASan/UBSan tests PASS for source order, budgets1..3,
same-source callback repost, busy engine/timer preservation, stale tickets,
callback-produced next-pass cancellation, late-to-SW notification, no recursive
dispatch, epoch change/fault stop, IRQ-bit preservation and alias refusal.
Timer tests cover persistent missing-service intent, busy-command refusal,
notification during a setter, fresh rearm afterward, both timer confirmations,
and terminal partial-setter failure with no second call. Hardware is simulated.
Full receiver/target build results are recorded in `../validation.md`.

Remaining: real route entry and controlled publication, native IRQ request/ack/
latching attachment, guaranteed serialization/IRAM/interrupt latency, actual
post-start kick execution with exact skip receipts, producer/callback/backing
context qualification, sleep/coexistence handover and reset/reinstallation.
The player does not instantiate/call the new latch. No hardware handler or native
route is replaced by compiling it.

Actual-target diagnostic compilation with stack-usage reporting confirms112bytes
own frame for run/apply_timers (not transitive usage). Object undefined references
contain only the engine and owner checks, with no allocation/logging helper.
Full receiver host gate and both actual C3 builds PASS. These are compilation and
component checks only; they do not turn the serialized latch into an ISR-safe
implementation. Artifacts/logs are outside Git.

## Native mailbox boundary follow-up — 2026-11-14

A default-OFF native entry shim now provides isolated IRAM source latching and
saved-MIE protection for its own DRAM mailbox. Task-side transfer posts into this
dispatcher; failed delivery restores captured bits and faults the mailbox. This
does not make dispatcher/engine operations ISR-safe or install a route/wakeup.
See [native entry evidence](scheduler_native_entry.md).

## Persistent post-start barrier update — 2026-11-14

STARTED now ends a bounded pass and records persistent kick_pending/kick_serial.
Further run/apply calls refuse until exact start_complete acknowledgment after
independent native post-start work. Posts still retain new work. Completion does
not retire descriptors. This supersedes the earlier result-only kick notification
contract. See [entry delivery/barrier evidence](scheduler_entry_delivery.md).
