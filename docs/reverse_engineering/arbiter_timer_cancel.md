# C3 arbiter timer and deferred cancellation

2026-10-24, read-only artifact work. This closes specific software contracts for
the replacement plan; it does not qualify global scheduler takeover.

## Provenance and confidence

Original controller archive is the pinned ESP-IDF C3 `libbtdm_app.a`.
Extracted `sch_arb.o` SHA256:
`c7ff875fcb992124742bea70ae3928f341c654a501f6d6398ffd249cd7c7bb4c`.
Extracted `modules_funcs.o` SHA256:
`58b4631223944cbc217d163328ca93674e4c9c7cff50a2928359d85f1b2eb24a`.

Cross-check: retained direct Ghidra read-only seven-function export against fresh
`objdump -dr` and `readelf -rW` on original archive members. Do not interpret the
Ghidra synthetic global names as resolved object identities: relocations establish
`sch_arb_env+0`, `+8`, `+12`, and function table symbols. REA native adapter's
previous ET_REL/soft-float rejection remains; no new REA artifact validation is
claimed. Vendor objects and generated disassembly remain outside Git.

Module table relocation evidence:

| Byte offset | Relocation target |
| --- | --- |
|0x1c|r_co_list_extract|
|0x20|r_co_list_extract_after|
|0x30|r_co_list_insert_after|
|0x40|r_co_list_pop_front|
|0x44|r_co_list_push_back|
|0x50|r_co_list_size|
|0x2c0|r_rwip_sw_int_req|
|0x2c4|r_rwip_time_get|
|0x2dc|r_rwip_timer_hus_set|

These resolve concrete indirect calls, rather than assigning behavior from names.

## Timer target: CONFIRMED static calculation

`r_sch_arb_prog_timer` is136bytes. Function-relative instruction offsets:

-+0x0e..0x16: call module table+0x2c4; retain coarse in a0 and fine in a1.
-+0x18..0x30: add400fine HUS, normalize at625, mask coarse to28bits.
-+0x36: read pending-list head from `sch_arb_env+0`.
-+0x44..0x58: pending coarse at node+4 minus byte `rwip_prog_delay`, masked28bits;
  pending fine comes from node+8.
-+0x5a..0x74/+0x82: compare desired coarse with the minimum using exact native
  modular threshold0x07ffffff; clamp earlier time to the minimum. At the same
  coarse tick, clamp fine upward to the minimum fine.
-+0x76..0x80: with no pending head, call timer setter with a0=0xffffffff,a1=0;
  otherwise pass selected coarse/fine in a0/a1 through module table+0x2dc.

The arithmetic therefore applies a **200us software timer-rearm floor**, not a
200us radio reservation or measured hardware turnaround. Its delay input uses
625HUS coarse ticks. This is distinct from earliest insertion arithmetic and the
experimental3075HUS publication guard. No guard is reduced by this finding.

`c3_iso_scheduler_native_timer_target()` reproduces this calculation in plain C.
Its output type is ours, not a native ABI. It performs no MMIO/native calls and
is not connected to the live hardware timer. Host checks cover disabled target,
fine rollover, coarse wrap, delay subtraction, native comparison edge, unchanged
output on invalid input and all625fine positions with delay0/255.

## Deferred cancellation: CONFIRMED static flow

`r_sch_arb_sw_isr` is124bytes:

1. Table+0x50 reads list size using `sch_arb_env+12`.
2. The saved low byte is tested as signed8-bit at+0x30..0x36. Normal supported
   capacity is small; no general128-entry queue guarantee follows.
3. Table+0x40 pops a node before its callback is invoked.
4. A null popped node reaches the existing assert path (`sch_arb.c`, line979).
5. At+0x6c..0x72, load callback from node+32; if nonzero, call it with node in a0.
6. Decrement the initial count. This drains the initial bounded count, not an
   unbounded loop until every callback-created node is gone.

`r_sch_arb_elt_cancel` traverses the same `sch_arb_env+12` list, conditionally ages
and moves nodes back to the pending list. When deferred work remains, it calls
module table+0x2c0, resolved to `r_rwip_sw_int_req`. It is not simply an immediate
callback dispatcher despite its symbol name.

Raw aging operations at function+0x74 onward:

-Read node+20 halfword; require upper2bits nonzero and bits4..9 nonzero.
-Decrement bits4..9; preserve all other bits with mask0xfc0f.
-Add the original low nibble to priority byte+22; byte store wraps modulo256.
-Conflict checks can move coarse time+4; fine+8 is not rewritten on that branch.
-The meanings of the option modes and full deadline policy remain UNKNOWN.

The earlier layout note that bit0 is cleared was **DISPROVEN** by the mask and
corrected. No public flag name or safe custom setting is inferred.

## Remove return is not ownership proof

`r_sch_arb_remove` uses its native critical-section functions. Exact active-pointer
match clears `sch_arb_env+8`. Otherwise, a nonzero mode can return0 without
extracting a pending/deferred node. Mode0 attempts pending-head removal or list
extraction, with a head removal invoking timer reprogramming. No branch in this
function directly invokes node+32.

Consequences for our replacement:

-Do not treat return0 as permission to reuse backing, even for a software node.
-Prove absence from pending, active, deferred and programmer contexts and account
  for any callback already in progress.
-Preserve the bounded deferred-callback drain and the distinction between retry
  aging, removal and cancellation notification.
-Existing model cancellation remains limited to never-published jobs; native
  callback/queue evidence is still required to retire published/uncertain jobs.

## H4 comparison and remaining work

H4's previously recovered source-reference checks, parity copy and separate
record ledger support keeping event identity independent of shared radio state.
They do not establish H4 timer/cancel equivalence. H4's complete arbiter/cancel
routing remains UNKNOWN; no C3/H4 offsets or timing constants are transplanted.

Next offline work can recover insertion displacement and callback routing using
these list/timer contracts. Actual timer replacement, concurrent radio ownership,
sleep/coexistence integration and BIS2 starvation remain unqualified. Hardware
access is required before enabling any replacement timer or early pending cancel.

### Actual ROM cross-check, 2026-10-24

A fresh read-only Ghidra export and GNU disassembly now also confirm the timer
arithmetic and deferred callback ordering in the pinned rev3 ROM, rather than
only the archive. ROM timer starts0x4002fb70; callback dispatch starts0x40030126.
Its null-pop assertion is line967, not archive line979. ROM insertion has no
archive-style0x860 hooks. See [priority/conflict evidence](arbiter_priority_conflicts.md)
for original ROM hash, export hash and exact instruction addresses.

## Single-node retry scan implementation, 2026-10-29

`c3_iso_shadow_retry_scan` now models the ROM cancel helper's scan of one deferred
node against a canonical pending suffix. CONFIRMED instruction boundaries from
original rev3 ROM disassembly retained in `/tmp/c3-rom-retry-20261029.asm`:

-0x4002faa8: initialize scan from inserted-node pointer passed in a0, not an
 arbitrary pending head or arbiter active pointer.
-0x4002fad2..fae0: call conflict check; BEFORE permits reinsertion at predecessor.
-0x4002faee..faf8: AFTER advances predecessor/next without shifting.
-0x4002fafa..fb22: every other relation shifts coarse time after blocker end,
 preserving the deferred node's original fine phase. Priority does not displace
 a blocker in this scan.
-0x4002fb24..fb48: raw modes2/3 check latest-coarse distance against floored
 duration only after a collision shift; failed check leaves node deferred.
-0x4002fab0..face: native list transfer on successful scan (not executed by model).

The pure result distinguishes INELIGIBLE, REINSERT and DEFERRED, with adjusted
request/raw options/priority, predecessor index and bounded comparisons. It does
not modify lists or deliver callbacks, and performs no earliest-time admission.
REINSERT means predicted helper behavior, not safe RF dispatch. Unsupported list
geometry and aliasing fail transactionally. Restrict input to ordered,
nonoverlapping pending suffix, at most8nodes, within half-wrap horizon.

Validation: focused ASan/UBSan PASS for fine-preserving shifts, multiple blockers,
latest-bound refusal, priority wrap, exhausted retry budget, empty suffix, clock
wrap and invalid-list refusal.10,000generated scans verify no kept blocker overlap,
unchanged candidate and preserved fine phase. Prior327,680raw field checks,
20,000lifecycle operations and10,000insertion invariants remain in the same test.
C3 target build PASS. These are offline model checks, not native execution.

Next: integrate explicit per-node retry fields into a shadow deferred-pass model
and validate ordering against full native captures. Active/programmer lifetime,
software interrupt delivery, sleep/coexistence and global handover remain open.

## Whole deferred-pass shadow, 2026-10-29

`c3_iso_shadow_retry_pass` composes the recovered field/geometry steps over an
immutable snapshot of the original deferred list. These are component-owned
records, NOT native list layouts. The supported subset has one canonical pending
suffix whose first event is the inserted node passed to elt_cancel, with at
most8pending+deferred events in total and unique identities.

The pass tracks the inserted identity as the output pending list changes. For
each ORIGINAL deferred node, once and in original order, it scans from that
inserted node, ages raw fields once if eligible, and either reinserts with its
SAME identity or retains the updated node in deferred order. Earlier reinsertions
after the inserted node become blockers for later retries. Unlike the separate
acknowledged-cancellation retry API, this models native identity-preserving retry;
no completion acknowledgment or fresh event ID is implied.

The result reports processed/reinserted counts and whether deferred nodes remain.
The latter mirrors the helper's conditional software interrupt request, but no
interrupt/callback is executed by this model. It does not model the subsequent
software ISR callback drain or its callback-generated work. Unsupported resulting
geometry, duplicate IDs, capacity violations or aliasing refuse without publishing
partial output. Native policy outside this canonical subset remains unknown.

Validation: focused ASan/UBSan PASS for mixed reinsertion/ineligible/latest-bound
retention, original input preservation, single aging step, duplicate/capacity
rejection and empty deferred input. Seven-event retry chains at all625fine phases
preserve event order, identity, nonoverlap and phase. Prior insertion/transaction/
retry tests remain passing. This is offline source execution, not native CPU/RF
comparison. Native timer/global ownership, sleep/coexistence and active/programmer
retirement are unchanged.

## Bounded cancellation-dispatch receipts — 2026-10-29

The offline calendar now models dispatch begin/take/complete/end. Begin captures
the current cancellation FIFO count. Take removes the head BEFORE handing its
value to the model caller; the node remains in a separate callback-owned slot
until exact generation/ID completion. No native function pointers are copied,
guessed or invoked. This separates list removal from callback-lifetime release.

Only the initial count may be taken in a pass. Modeled callbacks may append new
cancellations through normal calendar operations; those remain for the next pass.
Reentrant begin/take, direct FIFO acknowledgment during dispatch, premature end,
wrong/stale completion and generation change with an open pass reject without
changing state. Revision invalidation also covers dispatch mutations. A missing
completion retains ownership; the model never silently releases a stuck callback.

This is a component ownership contract informed by the recovered pop-before-call
and initial-count native flow. It is NOT a native ISR replacement, callback ABI,
scheduler installation or proof of native callback quiescence. A null native
callback can be represented by immediate explicit completion; no hidden callback
execution occurs in the model. Fresh-storage init must not reset live ownership.

Focused ASan/UBSan PASS: pop-before-completion ownership, stale/wrong/duplicate
receipts, reentrancy, empty pass, callback-enqueued next-pass work and a full
eight-entry pass that appends one new event per callback yet stops after eight.
Existing insertion/retry/lifecycle tests remain passing. C3 target build PASS.

## Preparation-window and calendar timer intent — 2026-10-29

Fresh original-ROM GNU disassembly of0x4002ffc2..40030124 retained outside Git at
`/tmp/c3-arb-start-isr-20261029.asm`. Same rev3 ROM SHA256
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
This is direct objdump evidence, not a new Ghidra/REA export or runtime capture.

-0x4002ffea loads pending head; getter through modules+0x2c4 supplies coarse/fine.
-0x40030040..5e tests head coarse minus rwip_prog_delay plus1 against now, with
 strict unsigned0x07fffffe comparison and head fine < now fine on equality.
-0x40030062..7a moves a late head from pending to deferred through list helpers.
-0x40030082..c6 checks the next head and reaches line890 assertion if also late.
 This is software-arbiter assertion logic, not a baseband error classification.
-0x400300e0..f8 uses target coarse minus1 and now fine >= head fine for readiness.
-0x400300fc..110 pops head, stores arbiter active pointer env+8 BEFORE node+24
 callback, then resumes pending examination. Native active is not programmer EOF.
-0x4003011a..124 requests software work if deferred remains, then tail-routes
 to timer programming through IP+0x6b4. Sleep/coexistence effects in transitive
 services are not established by this routine alone.

`c3_iso_shadow_prepare_classify` preserves these raw modulo comparisons as
WAIT/DUE/LATE. Within a local unambiguous horizon, preparation target is anchor
minus prog_delay*625HUS; DUE includes target +/-625HUS (one coarse tick per side,
312.5us each), LATE begins strictly after its upper edge. This is preparation
callback timing, NOT extra RF reservation or a requirement to alter the user's
500us ACL clearance baseline. DUE does not authorize overlapping radio work.

`c3_iso_shadow_timer_plan` joins the calendar head to the existing recovered
200us timer-clamp model, with generation/revision/head identity in the returned
intent. Empty calendar uses UINT32_MAX/0 disable sentinel. No timer write, list
pop, late skip, callback or native ownership transfer occurs. A late head remains
in the calendar for explicit analysis; full native start-ISR behavior is not yet
replaced. The timer clamp can request a later interrupt even when a head is
currently DUE: intent and dispatch readiness are deliberately separate.

Focused ASan/UBSan PASS over787,500local timing cases (all625fine phases, six
programming delays, ordinary/wrapping targets, offsets-1300..1300HUS in25steps)
against an independent signed local-window oracle. Calendar tests cover empty
sentinel, future head, DUE/clamp, LATE without removal, identity/revision and
unchanged output on invalid input. C3 target build PASS. No RF test or flash.

## Active/start/programmer lifetime model — 2026-10-29

The calendar now supports one conservative prepared-event lease. On a DUE head,
`prepare_take` removes it from pending and records arbiter ownership BEFORE
returning the callback handoff value. WAIT/LATE do not remove anything. Start
completion then records independently established publication as NONE, CONFIRMED
or UNKNOWN. UNKNOWN retains uncertain ownership without an automatic reset.

Separate generation/ID receipts record active-pointer removal and programmer
retirement. Either may arrive first after start completion; neither releases the
other lifetime. Model storage is reusable only after both lifetimes and the
start callback have ended. Stale/duplicate receipts, removal during start callback,
publication-unknown reuse and generation advancement with a live event reject.
The cancellation dispatcher has its own separately retained callback record.

This is a component contract, not recovered native layouts or an executed
controller callback. Native start ISR's active-before-callback store motivates
the ordering; existing programmer pop evidence requires separate retirement.
The model deliberately refuses insertion while an event lease is live, and
refuses preparing another head until that lease fully retires. It therefore does
NOT model native concurrent rescheduling or H4-style multiple in-flight backing.
Keeping that unsupported case explicit is preferable to assuming an active
pointer proves programmer quiescence. Timer intent remains read-only.

Focused ASan/UBSan PASS: WAIT/LATE immutability, active-before-handoff receipt,
start/publication states, both arbiter/programmer retirement orders, stale and
duplicate receipts, NONE publication, UNKNOWN ownership retention and quiescent
generation advancement. Prior timing, retry and cancellation tests remain passing.
No native remove return is converted into a retirement receipt by this code.

## Existing no-radio native receipt adapter — 2026-10-30

Opt-in `C3_CIS_RE_ARBITER_RECEIPT_REPLAY` (default OFF) connects the existing
non-stream no-op probe's task drain to `c3_iso_shadow_noop_replay`. Existing ready
acquire/retirement-before-recycle gating supplies record lifetime. No new native
pointer dereference is added. When enabled, the controller callback additionally
copies the programming-delay byte into its own receipt; replay runs from a task
with dedicated static scratch, never a calendar-sized ISR/stack object.

The adapter accepts only completed kind1 no-radio records with observed own
active identity, active cleared, raw remove result0, unchanged empty valid queue,
and successful own insertion result. The insertion result alone is not accepted
as ownership proof. Kind2 RX, deferred/canceled and unfinished receipts are
INCOMPLETE: they need independent publication/pop evidence, not a guessed mapping.

A replay-local one-node calendar seeds the OBSERVED callback identity. This
bypasses insertion-policy comparison deliberately (`insertion_compared=0`). It
checks preparation/start/no-publication/active-removal lifecycle only; replay IDs
and generation are local, not evidence of native generation continuity. Task logs
classification0incomplete/1unsupported/2match/3mismatch. Unknown publication and
nonzero/foreign pointer/queue differences cannot be promoted to clean retirement.

The callback timestamp is later than the native ISR's selection-time sample.
Outside-DUE timestamp therefore reports INCOMPLETE, not an asserted native timing
mismatch. Even MATCH establishes only consistency of this restricted record;
there is no complete native list/splice/retry comparison or controller takeover.

Host sanitizer tests PASS for clean replay, foreign active pointer, queue change,
remove failure, delayed/malformed time and incomplete RX/unfinished cases.
Diagnostic ON target build PASS (two existing unused player-function warnings in
this diagnostic mode); normal OFF rebuild restores playback configuration.
The first attempted ON configure correctly refused missing preflight observer
requirements; the successful build enabled those existing dependencies. No checks
were bypassed. Streaming drain is rejected by CMake for this initial adapter.
No C3 execution, native capture MATCH result or flash is claimed in this increment.

## RX publication/removal/pop receipt adapter — 2026-10-30

Added task-only `c3_iso_shadow_rx_replay` for a supplied, complete, single-job
RX observation. All data types are component-owned; adapter performs no native
reads/calls or controller mutations. Caller supplies dedicated scratch calendar
so replay need not grow ISR/task stacks. Replay-local generation is not native
generation evidence, and insertion policy is not compared by this adapter.

Admission requires independently captured start identity/timing and:

1. Before publication: empty consistent queue, consumer=producer=selected slot,
   selected descriptor invalid. After publication: unchanged consumer, producer
   advances modulo16, count1, descriptor valid and exact expected callback/token.
2. Before/after active removal: own object identity and active cleared, plus raw
   remove result0. Return0 alone is insufficient. Foreign active after removal
   is UNSUPPORTED by this narrow serial lease, not evidence of a native failure.
3. At native pop: same slot, callback/token and single outstanding entry, followed
   by existing exact `c3_queue_retirement_matches` consumer/count/valid transition.
4. EOF and retirement record present. Flags alone never replace the raw evidence.

The modeled sequence confirms publication, removes arbiter ownership, verifies the
lease remains live, then retires programmer ownership and verifies final release.
Incomplete/unfinished records are INCOMPLETE; multi-job/foreign-active geometry
is UNSUPPORTED; supplied evidence inconsistent with the restricted contract is
MISMATCH. Late callback-time samples are INCOMPLETE because callback sampling is
later than native ISR selection. MATCH is limited lifecycle consistency, not
RF readiness, multiple in-flight backing, sleep/coexistence or global takeover.

Focused ASan/UBSan tests pass for all16producer/consumer positions including wrap,
callback/token/slot mismatch, missing descriptor invalidation, missing producer
advance, active still owned, foreign active/multiple queued jobs, incomplete EOF/
retirement and delayed callback samples. C3 target build PASS.

### Opt-in RX capture integration — 2026-10-30

CONFIRMED (source/build): `c3_acl_controller_rx.c` now retains the raw inputs
at the existing guarded seams when `C3_CIS_RE_ARBITER_RECEIPT_REPLAY=ON`:

| Seam | Fixed record retained | Mask |
|---|---|---|
|start_locked before/after push|queue headers, selected-slot validity, expected and actual callback/token, node time/duration/priority|1|
|frame EOF removal|active identity before/after and saved remove result|2|
|end_before|head slot, queue header/validity and actual callback/token|4|
|end_after|post-handler queue header/validity|8|
|existing post-push clock sample|coarse/fine time and rwip_prog_delay byte|16|

Only mask31 with no fault marks the observation complete. EOF and retired flags
are also supplied separately; neither substitutes for a missing raw stage. The
task snapshot copies the fixed record under the existing critical section and
runs replay using dedicated static scratch. The task logs the classification and
mask with `insertion_compared=0`. No replay or logging runs in controller callbacks.
The existing publication, ownership, deadline and exact native-pop guards remain
in place. No additional clock call was introduced; sampling reuses the existing
post-publication read. Opt-in volatile reads/stores still add callback work; their
hardware cost is UNKNOWN and must be measured before broader use.

An isolated non-stream RX diagnostic build with capture ON passed. Existing
preflight/no-op/RX dependencies remain enforced; the stream option remains
incompatible with this initial adapter. The normal playback build keeps capture
OFF. Two existing unused player-function warnings occur in the diagnostic build.
The first diagnostic configuration attempts were rejected by existing geometry
guards; corrected profile values were used, with no guard bypass.

UNKNOWN: real RX classifications, capture timing overhead, concurrent native
activity and RF behavior. No hardware execution, native RX MATCH count, insertion
comparison, global scheduler replacement or flash is claimed. Next hardware step:
run this bounded diagnostic, drain complete records, investigate any incomplete
stage or mismatch, then compare native insertion policy with independent
pre-retry victim-transfer evidence before considering timer/list takeover.

## Native removal and callback reinsertion cross-check — 2026-11-13

CONFIRMED (original rev3 ROM, SHA256 recorded in
`arbiter_priority_conflicts.md`, direct GNU disassembly): `r_sch_arb_remove`
4002ff2e..ffc0 saves node from a0 and mode from a1 across the critical-section
entry; returns in a0. Register behavior, not guessed source parameter types:

| Addresses | Observed behavior |
|---|---|
|4002ff4a..62|null node returns0|
|4002ff54..62|exact active pointer match clears env+8, returns0 regardless of mode|
|4002ff64|nonzero mode on non-active node returns0 without searching either list|
|4002ff66..88|pending-head match pops head and invokes IP+6b4 timer programming|
|4002ff8c..96|otherwise attempts extraction from pending list via modules+1c|
|4002ff98..a8|then attempts deferred-list extraction; failure leaves return2, success0|
|4002ffaa..b2|critical-section exit precedes returning saved status|

No instruction in this body loads node+32 or calls its cancellation callback.
Archive `sch_arb.o` .text.r_sch_arb_remove agrees: null/active/no-op branches,
pending-head pop+timer, two extraction attempts and return0/2. Archive+90..96
converts the second extraction boolean with XOR1, left shift1 and byte extension.
This does not establish a callable C prototype or the installed runtime target.

CONFIRMED ROM `r_sch_arb_event_start_isr` 40030104..10 pops a node, loads node+24,
stores that node in env+8, and only then invokes the start callback. Removal has
no callback-in-progress guard. Consequently our earlier blanket refusal to
remove an active node before start-callback completion was an incompatible
software restriction. The replacement now drops arbiter ownership while keeping
callback ownership. Start completion with confirmed publication retains the
programmer owner; no-publication completion releases the final record; unknown
publication remains retained even with no known owners. This is component
lifecycle behavior, not a new native hook.

CONFIRMED self-reinsertion: ROM4001ff88..ffa2 in
`r_lld_rpa_renew_evt_canceled_cbk` reads/writes priority at input a0+22 and invokes
IP+6b0 without replacing a0. The callback therefore inserts its own input node
before returning. ROM cancellation dispatcher40030198..a0 calls node+32 with that
node in a0 and regains control after the callback returns. These two paths
require separate callback-instance and successor identities in a reconstruction.

Implemented component `c3_sched_bridge_remove` with raw0/2 outcome, explicit
removed location and pending-head timer-rearm intent. It performs no native
writes/callbacks/timer calls. Cookie lookup prefers the arbiter-owned instance
when a callback-only predecessor shares the source cookie. Deferred-list removal
during an open cancellation pass is refused: reentrant alteration of the native
initial-count drain remains UNKNOWN and is not silently approximated. Active
unknown ownership is also retained/refused rather than overridden.

Implemented explicit callback-only successor admission. Only the current
cancellation callback can request it through the bridge; the event registry
allocates a fresh fixed record/key with the same cookie/family and independent
geometry. Ordinary duplicate-cookie admission stays rejected. No predecessor
programmer ownership or unknown state is allowed. Callback completion retires
only its old identity. This does not prove native source/backing lifetime,
thread/IRQ serialization, or physical programmer overlap.

Focused strict-warning ASan/UBSan bridge tests PASS for pending head/interior/
tail, deferred extraction, no-op success, absent/null cookies, exact successor
selection, stale identities, callback-time active removal and all three
publication outcomes. An existing host test initially failed because it asserted
the old blanket early-removal refusal; it now tests stale-generation refusal,
while new tests exercise the legitimate early-removal lifetime explicitly.
No hardware execution or assert occurred; that failure was in the host test.

REA opened the original ROM and confirmed its artifact identity. Function
analysis remains unavailable: configured JDK26 path is missing and REA rejects
this soft-float RISC-V lane. Session closed; no settings or binaries changed.
Direct disassembly supplies the evidence above; no new Ghidra decompilation claim.
