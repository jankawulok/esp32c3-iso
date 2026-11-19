# Native alarm scheduler evidence and component core

2026-11-14. Read-only original C3 rev3 ROM and pinned controller archive.
No native routing, callback invocation, device register access or flashing.

## Evidence

ROM SHA256 is recorded in `arbiter_timer_routing.md`. Fresh original
`sch_alarm.o` SHA256:
`66b7c69dc00478804452eaefbade68a69a62ea9db236165ee2f0ffb769564ee0`.
Extraction/disassembly are under `/private/tmp/c3-alarm-original.*`, outside Git.
REA skill workflow applied; the previously documented soft-float/provider
limitations remain. These findings use direct GNU disassembly, not a new
Ghidra/REA decompilation result. Symbol names alone did not establish layouts.

CONFIRMED static ROM instruction evidence:

| Address | Operation |
|---|---|
|4002f6d8..748|alarm programming; head from sch_alarm_env; node+4 coarse deadline|
|4002f704..710|compare400 against624-current_fine; choose+1 tick if remainder>400, otherwise+2|
|4002f71a..72c|28-bit modular requested-minus-earliest comparison, threshold07fffffe; clamp head+4 if needed|
|4002f734/742|modules+2d4 setter; empty list passesffffffff|
|4002f79c..7b8|fresh controller time on EACH ISR loop; due when(now-head)&0fffffff<=07fffffe|
|4002f7bc..7ce|pop head, load callback from node+8; invoke with popped node in a0|
|4002f7d2..7e2|null due callback asserts; no no-op callback inference|
|4002f7e6..804|future head tailcalls IP+708 alarm programming; empty ISR path returns|
|4002f846..854|set clamp uses500 threshold on624-current_fine, distinct from prog's400|
|4002f8ac..8c0|ordered insertion scan; equal deadline inserts before existing equal node|
|4002f8c2..8d8|new head triggers IP+708; interior insertion does not|
|4002f90a..93a|clear pops head; rearms only if another head remains|
|4002f93e..94a|interior extraction, raw0 success /2 absent|

Node prefix is therefore raw12bytes: next at+0, coarse at+4, callback at+8.
Privacy start callback4001ff42..58 separately places this alarm at parent+36,
sets deadline at parent+40 and callback at parent+44, then tailcalls IP+70c.
No native C struct or callable callback prototype is introduced.

Fresh modules table relocation at2d4 resolves `r_rwip_timer_hs_set`, independently
of preparation timer setter at2dc (`r_rwip_timer_hus_set`). The HS setter's
native mirror is rwip_env+0; HUS uses+4. The existing HUS readback/native binding
is not a complete alarm backend. Actual global handover must separately preserve
both timer/IRQ/sleep contracts. Raw threshold500/400 arithmetic is not evidence
of RF reservation or a general timing minimum.

## Implemented component subset

`c3_sched_alarm` provides bytewise prefix decoding, separate set/program clamp
arithmetic, fixed8-record pending/callback storage, modular insertion, newest-
first equal deadlines, clear raw status and rearm intent, due pop and exact
callback completion. One step takes at most one callback; caller supplies fresh
time on every iteration and retains the record until independently proven return.
No function executes a callback, writes native nodes/lists or calls a timer.

A popped callback and its same-cookie successor get distinct immutable IDs.
Queued duplicate cookies refuse. Capacity counts both queued and callback-held
records. Clearing the last queued alarm returns no rearm intent; it does not
invent a disable operation absent from the native clear path. Explicit program
on an empty calendar emits the native disable sentinel. Programming can shift
head across a following entry, matching native in-place head behavior; no hidden
sort is added afterward.

This is a serialized task/offline subset. Null callback admission refuses before
the native assert case; null-cookie clear is unsupported; capacity is bounded;
IDs/revisions cannot wrap; initialization is only for fresh/quiescent storage.
Callback completion is an external receipt, never a timeout/recycling heuristic.
Native list allocation limits, producer binding, callback execution, interrupt
loop budgets, HS timer binding and sleep/coexistence remain unqualified.
