# Deferred dispatch alongside active/programmed work

2026-11-14. Component changes only: no native route, IRQ, list/global publication,
controller callback or timer call; no flash. This closes conservative component
restrictions, not live scheduler replacement.

## Evidence and confidence

CONFIRMED direct original rev3 ROM instruction evidence. SHA256:
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
Pinned archive SHA256:
`2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
Original member `sch_arb.o` SHA256:
`c7ff875fcb992124742bea70ae3928f341c654a501f6d6398ffd249cd7c7bb4c`.
GNU disassembly retained outside Git; no new Ghidra/REA decompilation is claimed.

`r_sch_arb_sw_isr`, complete ROM body40030126..400301a6:

| Instructions | Operation |
|---|---|
|40030138..148|modules+50 list size on arbiter env+12 deferred list|
|4003014e..164|retain low-byte initial count; signed-byte positive loop test|
|4003017a..184|modules+40 pop deferred node before callback|
|40030186..196|null pop assertion line967|
|40030198..19e|node+32 callback, node in a0, optional null-target skip|
|400301a0..1a6|decrement initial count and loop|

The body never reads arbiter env+8 active pointer and has no active-event-idle
condition. The archive flow documented in `arbiter_timer_cancel.md` corroborates
the bounded pop-before-callback pattern. Symbol names alone are not the evidence.

ROM start ISR4002fffa..fffe checks deferred env+12 when it exits pending-head
processing. If nonempty,4003011a..124 requests software work through modules+2c0,
then returns to40030002..26, which tail-calls timer programming through IP+6b4.
The archive start patch similarly uses +58..5c and +144..14e. Deferred notification
and next-event timer programming are separate actions. A pending cancellation
notification is not a reason to omit the timer call or wait for programmer EOF.

These static observations establish control/data flow, not safe interrupt
nesting, native callback task-callability, a live installation or silicon timing.

## Component behavior

The bridge and engine cancellation dispatcher now permit an independently active
record once its start callback returned. They still refuse a start callback in
progress or uncertain ownership. The active event's record, geometry and leases
are untouched unless a separately authorized callback operation changes them.
A cancellation callback releases only its own callback-held instance; a same-cookie
successor retains its own new key.

`prepare_next` and the engine event step no longer treat a queued deferred list
as a blanket preparation blocker. An open cancellation dispatch still serializes
against event preparation. This permits a later DUE event to prepare while older
never-published nodes wait for notification. Each step remains bounded to one
callback; the original cancellation pass's initial count remains bounded even
when callbacks append new deferred work.

Timer validation likewise accepts pending deferred notifications. The current
calendar revision, pending head/time, ownership epoch, callback/dispatch state
and readback must still match. A stale captured timer plan refuses. An empty
pending list can return the disable sentinel while a deferred notification is
still owed; disabling that timer does not drain or acknowledge the deferred list.

The legacy idle-only `bridge_prepare` retains its conservative behavior; the
engine uses the distinct `prepare_next` path. Pending FIFO counts are retained
as work state, not converted into fabricated hardware interrupt acknowledgments.

## Verification

Focused strict-warning ASan/UBSan suites PASS. New engine fixtures cover:

- prepare with deferred work queued and an older programmer lease held;
- cancellation callback while both current and retained programmer leases remain;
- same-cookie successor admission while another active event remains;
- byte-for-byte unchanged active record/programmer lease after that callback;
- deferred work appended by a callback staying for the next bounded pass;
- explicit later cleanup requiring each independent programmer retirement.

Timer tests cover active ownership plus a deferred list plus a future pending
head. The next timer can arm after the active start callback returns, while the
deferred count stays unchanged. Tests still reject callback reentry and stale
plans. Old assertions that pending deferred work alone blocked fresh timer
validation were corrected to the recovered native sequence; no test guard was
relaxed for unknown ownership. Full gate and C3 build results are in
`../validation.md`.

## Remaining native work

No software-interrupt handler was installed. Actual IRQ request/ack/latching,
native entry/table/list/global publication, callback context/backing verification,
IRAM/interrupt/sleep/coexistence ownership and reset/reinstallation remain.
Callback-induced removal/retry changes to the original bounded deferred pass are
still limited to the documented supported subset. Do not infer arbitrary native
ISR reentrancy from the fact that these serialized component operations pass.
