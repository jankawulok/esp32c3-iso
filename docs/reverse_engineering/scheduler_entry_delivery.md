# ISR mailbox delivery and persistent post-start completion

2026-11-14. No flash, device access, native route installation or live ISR call.

## Component mailbox delivery

`c3_sched_entry_deliver` joins the existing fixed entry mailbox to dispatcher
pending bits. Caller serializes mailbox, dispatcher and engine for the complete
operation. Exact tickets and disjoint objects are required. It takes captured
bits, posts them into the dispatcher, and on failed posting restores those bits
and faults the mailbox. Previously pending dispatcher work is preserved. Later
mailbox posts remain there for the next transfer. No callback/timer/native call
is performed; a busy engine or owed post-start operation can still receive work.

This is fixed-storage delivery, not execution, task notification, IRQ ack or a
producer/backing ownership transfer. Empty delivery still checks engine owner
identity; stale empty state cannot be accepted as a valid current owner.

`c3_sched_entry_native_transfer_irq` is a separate default-OFF C3 candidate. It
uses the native mailbox already owned by c3_sched_entry_native.c. Both prepared
clock owners/epochs must match the engine and supplied ticket; ISR context, MIE
clear, DRAM ranges, aliases and live clock table identity are checked. Clock
validation does not invoke the getter or access radio/timer registers.

A post-delivery binding check refuses unknown context. If that check fails,
captured bits are retained/faulted in the mailbox as well as any already-posted
dispatcher bits. No engine work executes after that uncertainty in this helper.
The old task-transfer path and entry thunks are unchanged: thunks still only post
mailbox bits. No caller/route is automatically connected to this new function.

Option `C3_CIS_RE_SCHED_ENTRY_IRQ_DELIVERY` requires C3, NATIVE_ENTRY, RT_CLOCK
and RT_PLACEMENT. All are opt-in; normal and diagnostic player builds keep this
option OFF. The retained experimental link enables it without calling/arming it.

## Fixed post-start ordering gap

The prior dispatcher reported kick_check_required only in its returned result.
It could continue to SW cancellation callbacks in that pass, and could run later
callbacks/timer setters before a caller completed post-start handling. That was
an incomplete integration contract, not a live observed regression: no native
replacement dispatcher was installed.

CONFIRMED pinned archive evidence from sch_arb.o:r_sch_arb_event_start_isr_hack:
callback at+110..118; kick getter+11a; conditional clear+124..12a; native skip
through IP+6d0 at+132..13a; pending-head loop afterward+13c..140. Original hash
and exact instruction evidence are retained in start_isr_skip.md. This batch
uses that original GNU evidence; no new REA/Ghidra decompilation is claimed.

After every STARTED event, dispatcher now:

1. Sets persistent kick_pending and a monotonic completion serial.
2. Ends the current pass, retaining unattempted/posting work.
3. Refuses further callback dispatch AND timer application until completion.

This applies even when the native node has no start callback: native post-start
inspection is still owed. Posts/delivery remain permitted while held. Counter
exhaustion faults before attempting another HUS step, rather than wrapping an
identity or invoking an unrepresentable new start.

`c3_sched_dispatch_start_complete` accepts only the current exact owner ticket
and serial, with valid engine state and no active dispatch/timer command. Old,
repeated, reentrant or mismatched completions refuse. Completion clears only
kick_pending. It never retires programmer descriptors or releases backing.

The caller must INDEPENDENTLY complete the actual native kick inspection and
any required clear/skip processing, including exact programmer retirement
receipts, before acknowledging. This function is not a hardware verifier and
must not be used as an unconditional "continue" operation. Native kick/skip
execution remains implementation work; no guessed raw call was added here.

## Verification

PASS: strict-warning ASan/UBSan dispatcher/entry tests, full receiver host gate,
normal/diagnostic C3 builds and enabled retained RT link. Host cases cover64
mailbox/prior-pending combinations, posting during busy/held state, stale tickets,
aliases, retained/faulted failed delivery, barrier ordering, blocked timer writes,
stale/duplicate/reentrant completion, completion serial exhaustion and null-start
callbacks. Synthetic completion is explicit: no native kick or radio was run.
A separate case proves completion preserves an outstanding programmer lease.

Direct enabled ISR-delivery placement audit PASS:24 ELF functions/2082 summed
function bytes, no ROM or unresolved indirect targets in that selected graph.
Own compiler frames: ISR adapter48B, component delivery80B, dispatcher run128B,
timer application112B, start completion64B. Dispatcher state is24B; entry mailbox
remains28B. These are individual measurements, not combined native ISR stack or
latency qualification. ISR stack size is unchanged.

Artifacts `/private/tmp/c3-entry-delivery-*`, outside Git. No hardware asserts,
resets, watchdog tests, timing measurements or live callback checks were performed.

## Remaining work

Native entry origin/wake/serialization and complete data lifetime remain external
requirements; clock owner checks do not authenticate them. The adapter only
transfers pending bits. A native callback driver, bounded real-time execution
point, actual post-start kick/skip handling, native list/state publication,
physical backing/queue receipts and reset/sleep/coexistence handover still need
integration and qualification before scheduler takeover.
