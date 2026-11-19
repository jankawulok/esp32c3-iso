# Arbiter removal entry/publication/timer composition — 2026-11-15

## Evidence and scope

CONFIRMED pinned ECO3 ROM4002ff2e..4002ffc0 and original archive
`.text.r_sch_arb_remove`. Evidence/provenance and hashes are in
[original removal reconstruction](arbiter_timer_cancel.md#native-removal-and-callback-reinsertion-cross-check--2026-11-13).
Read-only disassembly was cross-checked again; no native code was executed.

Entry consumes a0=node identity and full a1=mode, returns a0=0 or2. Null node
returns0. Exact active pointer removal clears only active arbiter membership,
regardless of mode. Nonzero mode for a non-active node returns0 without searching.
Mode0 searches pending/deferred lists; absent returns2. Removing the pending
head invokes timer programming even when no pending node remains. No cancellation
callback is invoked by removal. Raw0 is not a physical programmer reuse receipt.

## Implemented

`c3_sched_remove_service` uses the existing atomic engine removal and sequences
qualified guard, publication/readback, model removal, publication/readback and
conditional confirmed HUS timer update. The last pending head programs the
native disabled target (`ffffffff`,fine0). Other removals do not rearm. It accepts
only raw RV32 cookie/mode without silently narrowing and publishes its raw return
only after all required effects finish. No candidate/node pointer is dereferenced
by this pure orchestration. Unknown pointer identities can yield the normal
absent result; the native removal body compares them rather than dereferencing
an arbitrary candidate.

Fixed service state is separate from the engine. Source generation, both timer
owner epochs and calendar revision are checked across services. Reentry or any
unconfirmed publication/rearm faults the engine and both timer owners, retains
uncertainty, preserves the caller's output and does not roll back committed
removal or force-release programmer/callback ownership. Existing explicit refusal
of deferred-list changes during an open cancellation pass remains.

Default-OFF `C3_CIS_RE_SCHED_REMOVE_NATIVE` adds the IP+6b8-compatible ordinary
entry thunk, permanent private binding and task-side target discovery. It validates
DRAM ranges/disjointness, resident driver targets, shared engine/clock identities,
publication generations and independent producer/route/awake/reset/context proof.
No C declaration for a native structure/function was invented: the wrapper's own
RV32 arguments/return follow the original instruction-backed register contract.
No native table entry is changed by discovery/binding.

The wrapper saves/restores incoming MIE. ISR-only execution remains the default;
explicit excluded-task policy additionally requires separately task-qualified
publication/timer services. The verifier must allow only qualified callback
nesting, including scan restart's remove/reinsert path. Unknown/failing execution
cannot be reported as normal0/2: the disabled diagnostic thunk latches trusted
owner faults and executes a compiler trap, rather than return a fabricated status
which might cause native source reuse. No trap was executed. Any future trap
requires stopping and analyzing the failure before another hardware experiment.

## Excluded task timer support

An independently selected `c3_sched_rt_clock_excluded_now` reuses the original
getter register contract, owner/route/output checks and excluded-context gate.
The existing `native_now`/clock binding remains ISR-only. The new reader protects
the pinned current-task pointer storage from output aliasing. Native polling and
OSI critical sections remain unchanged; clock-capture latency is not bounded by
this code and requires hardware qualification.

RT timer state now has default-false, bind-time `allow_task_excluded`. When
explicitly enabled with `C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY`, both time sampling
and timer read/set services use the qualified excluded context. Default ISR
bindings keep their old behavior. This is not an automatic task fallback and no
player enables it. Source-backed task pointer/exclusion evidence is in
[scheduler clock notes](scheduler_rt_clock.md#excluded-task-entry-gate--2026-11-15).

## Validation

Focused strict-warning ASan/UBSan engine/clock/timer suites PASS. New removal
fixtures cover pending head/interior/deferred extraction, null/absent/nonzero-mode
semantics, next-head programming, final-head disable, active programmer retention,
active removal inside the start callback followed by publication, guard and
pre/post-publication failures, failed setter/readback, reentry, calendar drift,
RV32 width, output alias, exhausted counter and native-OFF output preservation.
Fixtures use synthetic publication/timer readback; they do not establish physical
radio or timer behavior. Native traps and pointer calls were not executed.

## Remaining integration

Native insertion/conflict/retry adapters are still needed, including coarse
writeback on refusal and qualified insert-hook behavior. Complete route takeover,
independent producer/source verifiers, native init/reset/wake interlocks and whole
ISR/task closure/timing/stack/hardware tests remain. The removal thunk alone does
not make scan restart or the global scheduler safe to install. No firmware flashed.

## Final build/placement checks

Full receiver host gate PASS. Normal and diagnostic builds PASS. Retained native
builds with excluded-task mode both OFF and ON PASS. New native hooks were not
installed; neither hardware callbacks/setters nor diagnostic traps were executed.

Selected native entry/publication/rearm/clock/timer closure passes direct code
placement: 131 ELF functions/21512 function bytes, with
17 unresolved indirect sites. Different root sets make this incomparable to earlier
slice/global site counts. Data residency, ROM internals, aggregate ISR/task stack
and latency are not established by this check. Retained ELF SHA256:
`ba79bfb8c4f473c724f73862ee944eb4572f5fa6a1a1b6c5c915c91ba8047fc0`.

RV32 compiler stack measurements (per function, not aggregate): removal entry48B,
service32B, native guard32B, rearm16B, excluded reader wrapper16B, common clock
reader112B and native HUS setter16B. Fixed state/workspaces remain caller-owned;
no heap allocation or logging was added to entry/callback paths.
