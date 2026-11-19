# Unified scheduler engine

2026-11-14. This is executable task/offline component code, not an installed
controller scheduler. No firmware was flashed in this implementation batch.

`c3_sched_engine` owns fixed event records, the arbiter bridge, programmer lease
ledger, planner, slice state, independent HS alarms, HUS/HS timer owners and their
scratch. Both timer owners initialize to NATIVE. Admission and dispatch require
separately established COMPONENT ownership of both timers. Host tests explicitly
use synthetic quiescence; those booleans are not hardware ownership evidence.
Keep the engine in preallocated storage; do not instantiate its scratch on an ISR
stack. No allocation or logging occurs in these functions.

Event records retain an immutable original decoded native submission plus current
geometry/retry options. Callback, arbiter and programmer lifetimes remain
separate. Active removal during a start callback drops only the arbiter lease.
A callback successor receives a fresh ID even when it uses the same producer
cookie. Independent programmer pop and arbiter removal can occur in either order.
Known cleanup is allowed after a fault, but cannot clear uncertainty or authorize
unknown backing reuse.

Each event, cancellation or alarm step dispatches at most one callback. The event
step samples fresh coarse/fine time and classifies WAIT/DUE/LATE. A late event
moves to the deferred queue. Cancellation drains a bounded original pass and
permits the known same-cookie successor case. HS alarms pop before invocation,
so a callback can schedule a separate successor. Separate timer services retain
their distinct masks, sleep mirrors and compare operands. Command ambiguity
latches both global dispatch ownership and the relevant command as uncertain.

The supplied driver is a **component** interface. It is not a recovered native C
prototype. The separate default-OFF native raw-register helper requires its own
context verifier. No driver connecting that helper to live controller state has
been installed. Planner notifications use the tag argument convention, not event
node-pointer conventions; they are not event-step invocations.

## Raw programmer receipts

A driver supplies distinct stable full raw queue images around an exact callback,
an independently established exclusive observation scope, and separately proven
physical backing identity when it publishes a descriptor. Equal snapshots alone
cannot exclude push/pop ABA. The engine checks all valid pre-image slots against
its lease ledger and derives NONE/ONE using `c3_sched_program_observe`; foreign,
changed or unclassified state fails closed. It never treats raw slot+0 as a
backing pointer: that word is scheduled coarse time.

Confirmed publications retain key, callback, token, coarse time and physical
backing. `pop_observed` requires an exact raw pop, including the native pattern
that skips invalid holes, and releases only the matched lease. Native push's
occupancy assertion margin is separate from the representational 16-slot array;
these observers do not authorize pushing into a full or near-full queue.

Unknown callback outcome, contradictory queue evidence or timer readback failure
latches a fault. Further admission/dispatch is blocked. This is a stop-and-analyze
condition, not an invitation to force retire the native queue.

## Implemented versus remaining

Implemented components now include arbiter admission/removal/retry, separate
lifetime records, queue pub/pop observers, bounded callback dispatch, planner
search and raw request staging, slice arithmetic, HS/HUS services and optional
native task-only bindings, plus full-size IP route-image staging. See the
individual evidence documents; a host PASS confirms component behavior only.

Still required before global replacement can be called complete:

1. Native raw-entry frontends and controller list/global/active-pointer publication
   for every route, including reset/disable/reinstallation and bypass coverage.
2. Exact producer/context/backing binding and a real callback context verifier.
3. Native multi-preparation ISR routing and kick-delay execution. The component
   now supports successive preparations with retained older programmer leases,
   separate state6 skip receipts and next-timer arming while active. Fresh archive
   disassembly confirms `r_sch_arb_event_start_isr_hack` +0x11a calls
   `ble_evt_kick_delay_get`; when nonzero, +0x124..13a clears it and calls IP+6d0
   with a0=255, then +0x13c..140 loops over the pending head. The component does
   not invoke that native skip path. See `start_isr_skip.md` for exact semantics.
4. Native IRQ latching/deferral, interrupt/context/IRAM closure, timer/sleep/coex
   handover and actual hardware timing qualification.
5. Planner conflict-pointer/hook publication and slice configuration/scan-restart
   effects; their pure search/staging cores do not publish native globals.

The +0x11a..140 evidence is from original archive `sch_arb.o` in the pinned blob,
not inferred from an H4 name or an invented ABI. It is a concrete integration
requirement, not a baseband limitation. The archive hash and native entry evidence
are in `global_scheduler_resume.md`. No new Ghidra/REA decompilation is claimed.

Host tests cover every represented event-family label, callback reentry refusal,
start/cancel/alarm successors, independent retirement order, sparse queues,
foreign descriptors, missing exclusive-scope proof, retry dispatch and fail-stop
outcomes. A family label in a synthetic test does not prove that actual family's
LLD callback/context is supported by native takeover.

## Deferred work coexistence follow-up — 2026-11-14

Pending deferred notifications no longer block event preparation or the next
HUS timer. Cancellation dispatch can run while an independent active event holds
arbiter/programmer ownership, after its start callback returned. Initial-count
bounded passes, successors and separate leases remain enforced. Open dispatch,
callback-in-progress and uncertainty still block incompatible operations. This
is serialized component behavior; actual IRQ routing remains absent. See
[deferred dispatch evidence](deferred_dispatch.md).

## Pending-work composition — 2026-11-14

`c3_sched_dispatch` now composes bounded engine steps with retained work and
persistent confirmed-service timer intents. Busy command/callback reposts are
not dropped. Native post-start kick handling remains an explicit unmet action.
This is serialized task-side code, not native IRQ latching/ack installation or
IRAM qualification. See [dispatcher contract](scheduler_dispatch.md).
