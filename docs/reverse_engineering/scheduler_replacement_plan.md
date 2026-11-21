# Implementation plan: component-owned global BLE scheduler


The active implementation sequence is in the [scheduler execution plan](scheduler_execution_plan.md). See the [LE Audio receiver roadmap](../le_audio_receiver_plan.md) for release gates. The sections below retain the implementation history and evidence.

## Frozen route-publication mechanism — 2026-11-16

Implemented a full-image handoff transaction and default-OFF native task pointer
publisher. New-table readback precedes explicit frozen activation (timer-owner
completion and entry binding), resolving the bootstrap ordering dependency.
Every post-store failure retains ownership/storage and stops; no rollback or
producer resume. Logical idle staging does not relax existing INIT/runtime owner
checks. Actual lifecycle/activation providers, reset/wake and hardware qualification
remain open; no player caller or flash. See [implementation and limits](scheduler_route_handoff.md).


## Full-table route staging and fail-stop integration — 2026-11-15

Added complete read-only table capture (default OFF), original-address catalog
decode, and full38-route candidate staging/verification preserving595 other
words. Core-only whitelist stays unchanged. Fixed silent ownership-failure
returns in native slice/runtime thunks; they now stop instead of letting
controller callers continue. Focused sanitizers and host gate pass; no flash
or native execution. Pointer takeover, proof providers and hardware qualification
remain open. See [contracts and remaining work](scheduler_route_bundle.md).


## All-entry adapter batch — 2026-11-15

Implemented targets for all34 pinned core slots plus four programmer
prerequisites, with explicit bounded profiles and default-OFF native switches.
Full host gate and normal/diagnostic/enabled builds pass; forced retained relink
and selected direct placement audit pass. Native binding/proof providers,
atomic takeover, reset/wake and hardware qualification remain open. Hook860 is
separately gated pending baseline proof; catalog completeness is address coverage
only. No flash or native execution. See [batch evidence and limits](scheduler_all_entries.md).


## Backend/runtime integration — 2026-11-15

Added owned end/skip retirement, kick service, arbiter and alarm/planner/slice
publication, ISR callback composition, runtime orchestration and a pre-packer
backing guard. All new native paths remain default OFF and uninstalled; no flash
or native execution. Focused ASan/UBSan tests, full host gate and all three firmware builds pass.
Direct runtime placement passes;27 indirect sites remain unqualified.
Raw API adapters, atomic full
route takeover and native reset/wake integration remain programming work.
See [implementation, evidence and exact remaining scope](scheduler_backend_runtime.md).


Status: implementation in progress; updated2026-11-15. The bounded offline
dispatch core and opt-in native lifecycle recorders are implemented. Native
global arbitration/timer ownership and stable coexistence are not replaced or
qualified. See the current gate table below before enabling hardware changes.

## Objective and scope

Own radio-event selection and preparation for one ACL plus one BIG/two BIS,
starting with the admitted unencrypted48k/100-byte/10ms/2M profile. Give required
BIS payloads preference over ordinary ACL traffic and redundant copies, while
preserving ACL maintenance/control deadlines. Integrate into the reusable ISO
component after the controller path passes; keep the player as an example.

Working baseline, explicitly selected by user: **500us clearance per side**
(`ACL_STREAM_SETUP_HUS=1000`, `ACL_STREAM_TAIL_HUS=1000`). Native ACL duration is
unchanged. Current before-anchor admission directly exercises leading clearance;
post-ACL clearance still needs independent completion measurements.

Retain native PHY/RF calibration, encryption, LLD connection state, hopping,
packet programmer, hardware event queue, coexistence and sleep services. Scope
of eventual takeover is arbitration/timer-dispatch policy. Sleep/coexistence
contracts must be recovered and preserved; retaining their code alone is not
proof that a replacement scheduler interacts correctly with them.

## Current evidence and limitations

| Finding | Evidence | Status |
|---|---|---|
| Existing custom code is a policy overlay | `c3_iso_scheduler.c`, native insert/program calls remain | CONFIRMED |
| Preparation is earlier than RF anchor | Native timer subtracts `rwip_prog_delay`; observed lead~931us | CONFIRMED for pinned build |
| First/third handoff can overlap preparation | Tail callback occurred1466us after first requested start,34us before its nominal1500us reservation ended; first programmer head still valid | CONFIRMED captured run |
| Native completion is queue-indexed | sch_prog end handler calls head callback/token, then invalidates/pops; no arbiter identity test | CONFIRMED instructions |
| H4 avoids overwriting referenced source records |57.o Vli checks two hardware references; conditional92-byte parity copy; separate ledger | CONFIRMED instructions, hardware pointer names UNKNOWN |
| Native C3 priorities affect conflicts | Insert+24a..25a compares byte22; strictly higher candidate can enter displacement path; active entry excluded | CONFIRMED branch, complete cancellation contract UNKNOWN |
| Repeated fallback works in bounded test |1994recoveries after deliberate first-copy discard;4002/4002native retirements, clean restore | CONFIRMED, not stereo quality |
| Reduced-margin long listening is stable | Latest run lost ACL to supervision timeout, PCM drops/future-window rejects and severe channel imbalance | DISPROVEN for that run |
| Late unprogrammed tails can retire cleanly | Listening run10held/10late,4089/4089native retirements; no refused stop | CONFIRMED bounded receipt; resumed-held RF branch unqualified |

Latest listening image377a81c72e189e7ce0eae91b9e5f90034b56b4d113f9409fc7654f447e9e2e54
lost ACL at31349ms uptime with NimBLE reason520 (HCI timeout). Radio ended with
2498deliveries,good2034/444,selected misses15/5. PCM2166frames,valid1702/217,
PLC464/1949,output_drop45,decoder_errors0. Native nodes all retired; backing
restore refused after ACL disappearance. No new baseband assertion observed.
Neither clean node retirement nor listening feedback establishes stable audio.

## Target architecture

```text
Native ACL/LLD requests       Fixed BIS opportunity planner
           \                    /
            component arbitration policy
            - deadlines and ACL maintenance budget
            - equal service for both audio channels
            - duplicate suppression / cancellation
                         |
             private native compatibility adapter
             - immutable event identity and context
             - prepare / publish / execute / retire
                         |
          retained native programmer + event queue + LLD/radio
```

There must be exactly ONE owner of global dispatch/timer decisions at a time.
During shadow/overlay stages that owner is native. Unknown events cannot be
silently sent to a second arbiter after takeover; handle them through a verified
common adapter, reject the unsupported operating mode before takeover, or abort
takeover while native ownership is still intact.

Keep software scheduling entries distinct from physical mapped activity records.
Twelve logical opportunities across current/next ISO intervals do not imply twelve
free hardware records: C3 initializes12physical records and native activities also
use them. Size a fixed logical pool from the supported profile; lease only the
independently verified physical contexts needed by in-flight programming. Never
copy H4's92-byte records into C3's90-byte activity backing.

## Implementation stages and gates

### 0. Capture the current failure at500us

- Use prepared default-off `ACL_STREAM_BOUNDARY_TRACE`: last64ACL start/frame
  entry/exit observations, native schedule/duration, queue/active/MMIO state and
  separately identified last BIS start/retirement. Freeze before task drain;
  report overwritten history explicitly. No ISR logging/allocation.
- Use one USB sender at a time. Begin with fixed test sound, then real Mac audio.
- Correlate ACL preparation, RF/programmer completion, BIS stop/pop and the last
  successful ACL interval before timeout. Measure callback costs separately from
  decode worker wall time (which includes preemption).
- Classify radio admission gaps, actual selected misses, encoded queue rejection,
  PCM drops and source starvation separately. Preserve failed-run identity.

Gate: a timed account of the failure or an explicitly bounded remaining unknown;
no priority/ownership relaxation based solely on an insert success or listening.
Pure model development can continue while runtime attribution is incomplete.

### 1. Close the native compatibility contract

Recover and document ALL producers/consumers of:

- insert/remove, conflict classification, pending/deferred lists and node+0 links;
- start/cancel callbacks, software cancellation ISR and priority aging;
- global arbiter pointers, programming timer/skip ISR, clock wrap and earliest
  insertion reference;
- direct branches, ROM veneers, IP function table/ECO replacements, startup/reset
  reinstallation and callers that bypass linker wrapping;
- sleep wake/kick operations and coexistence hooks at arbitration boundaries.

For every seam record argument registers, returns, field offsets, ownership
before/after, invocation context and evidence. Do not generalize a returned0 into
quiescence. Preserve raw callback/return shims until signatures are proven.

Gate before global takeover: every reachable seam in the supported mode has a
verified routing/compatibility rule; unresolved native bypasses block takeover,
not offline policy work. Existing docs are a starting point, not a complete ABI.

### 2. Separate event identity from shared radio state

Extend existing components rather than creating a parallel controller:

- `c3_iso_scheduler.*`: pure scheduling policy/generation state.
- `c3_acl_controller_noop.c` / `c3_acl_controller_rx.c`: evolve diagnostic nodes
  and qualified lifecycle receipts into a backend.
- Proposed `c3_arb_native.*`: isolate native arbitration adapter/ABI observations.
- Proposed `c3_radio_context.*`: fixed per-job descriptor/callback/token/record,
  RX result and cancellation state. Keep native declarations private.

Track at least PREPARED, ACCEPTED, PREPARING, PROGRAMMED, EXECUTING, EOF_SEEN,
RETIRED, CANCELED_BEFORE_PROGRAM and UNCERTAIN, with distinct arbiter and programmer
ownership. Event tokens include generation to reject stale callbacks.

First implement own held-successor behavior and safe late fallback retirement
with one physical context. Then qualify two immutable independently backed
contexts: preparation of next job may coexist with previous queue lifetime, but
must not overwrite record/descriptor/payload/timer state still referenced.

Gate: exact once-only pop/removal, no foreign global stop, successful skip,
missing-first recovery, late fallback and cancellation receipts. A callback
occurring is insufficient. Reset state only after all native references disappear.

### 3. Shadow scheduler and bounded resource model

Extend the existing fixed calendar to current/next opportunities without dynamic
allocation. Keep capacity separate from programmer outstanding count (native
ring has16slots, with earlier fullness checks; do not treat all16as safely usable).

Centralize units: controller HUS, coarse625HUS and modulo28-bit coarse wrap.
Represent RF anchor, preparation time, admission lead, receive window,
reservation and retirement deadline separately. Account explicitly for the
current250us RX-start offset: selection lead measured at packet anchor cannot be
compared directly with lead measured at descriptor start.

Replay native timing/priority/cancel decisions in shadow without mutations.
Use sanitizer/property tests for wrap, equal deadlines, stale tokens, unknown
ownership, canceled deferred callbacks, both BISes and deadline expiry. Tests
must check behavior/invariants, not merely echo layouts.

Gate: explained shadow mismatches, bounded runtime/stack/RAM and rejection of
ambiguous ownership. Deterministic tie order must prevent a BIS1-only lock-in.

### 4. Audio-first QoS within the policy overlay

Policy order:

1. Preserve a bounded ACL maintenance/control service budget with escalation
   before supervision/control deadlines; never intentionally disconnect ACL.
2. Required first usable payload for EACH selected BIS, ordered by actual delivery
   deadline and service deficit rather than permanently preferring BIS1.
3. Recovery of a missing payload, only while still useful for its deadline.
4. Ordinary ACL bulk/GATT throughput and redundant copies of delivered audio.

These are scheduling classes, not guessed native numeric priorities. Recover the
native mapping and aging before changing values. Native arbiter byte22 and
programmer descriptor byte20 are distinct inputs. Merely raising either cannot
bypass the current protected-ACL preflight gate.

Gate: both BIS channels meet a stated bounded quality target without ACL timeout,
zero native ownership/assert/watchdog faults, no PCM/input drops. Initial
engineering target: <=5%concealment per channel in20s tone and real-audio tests;
this is NOT Bluetooth qualification. Report distributions and startup/tail
separately. Current one-channel recovery results do not pass this gate.

### 5. Component control of BIS selection/preparation

Keep native global arbitration/timer ownership. Our policy owns BIS opportunity
ordering, cancellation of never-programmed duplicates, independent contexts and
stable programmer submission. Start with first/third copies; add middle copy
only after measured RX/retirement timing fits its actual subinterval.

Retain500us ACL baseline. Do not silently shorten PHY receive deadlines,
reservation duration or native programming guard to force a fit.

Gate: repeated two-BIS audio + one ACL with clean cancellation/reuse/restoration;
no unexpected native priority/cancel behavior in the supported mode.

### 6. Controlled arbiter takeover

Implement in a build-selectable adapter, first with no-radio own events. Then
one owned BIS event, two BISes, and finally one native ACL request source.

At the handover boundary serialize with the controller and prove no active
programmer entries, outstanding hardware record references or pending deferred callbacks.
Account for the previously armed preparation timer through the verified handover
path so that neither arbiter can dispatch the same event. Transfer any existing pending
ACL node exactly once with its native identity/callbacks; alternatively establish
ACL under the adapter after a verified ACL-idle handover. Do not clear live lists
or disable interrupts to manufacture a quiescent state.

Route native rescheduling/removal/cancel operations into the same ownership
manager. Provide verified native-compatible views wherever retained LLD consumers
read global arbiter state directly. Otherwise those consumers require explicit
reconstruction before takeover is possible. Only then own the shared preparation
timer through recovered services. Preserve sleep and coexistence notifications.

Gate: shadow agreement where intended, explicit policy divergences, exactly one
timer/dispatch owner, stable ACL control and two-BIS audio. Unknown activity or
uncertain publication aborts that transition and retains ownership for analysis.

### 7. Integrate, extend, and qualify

- Route the proven backend through existing official ISO receive callbacks,
  timestamps and session lifecycle; avoid private player dependencies.
- Keep current profile restrictions explicit; BIG/channel-map changes and
  reconnect/reacquisition need their own verified lifecycle tests.
- Test HCI/GATT traffic, deliberate first-copy loss, source disappearance, ACL
  disconnect, channel-map changes, clock wrap and teardown/restart.
- Only after bounded gates pass:120s runs, phase sweeps, resource measurements
  and longer listening. Preserve independently selectable baseline/diagnostics.

## H4 cross-check and direct Ghidra validation

Rechecked original bytes with Ghidra12.1.4, `RISCV:LE:32:AndeStar_v5`, compilergcc,
and objdump relocations. Pseudocode's overlapping global aliases and inferred
parameter counts are NOT native ABI facts.

| Area | C3/H4 evidence | Consequence for plan |
|---|---|---|
| C3 preparation dispatch | sch_arb start ISR stores selected node in arbiter+8 before callback; prog_timer subtracts preparation delay | Do not equate active arbiter with current RF/queue owner |
| C3 conflict/priority | insert+24a..25a; cancellation/aging consumes options and byte22 | Recover defer/aging before QoS displacement |
| C3 remove/deferred callback | mode1 exact active pointer; mode0 pending/deferred-list consumers; sw ISR invokes node+32 | Cancellation needs callback-quiescence proof |
| C3 completion | programmer head callback/token precede invalidation and consumer advance | Retirement must be an independent receipt |
| H4 immutable record handling |57.o Vli+1c4..26a, two low20-bit hardware reference checks and conditional92-byte copy | Independent staging/lifetime, no address/layout transplant |
| H4 record-indexed completion |57.o ixYr traverses associated contexts,4Xk updates selected ledger slot,eyQ3 selects later recorded pointer | Use per-event identity; exact flags/global-stop semantics remain unknown |
| H4 submission edge |57.o Vli ->60.o sKTD -> relocation jVs; sKTD normalizes record+64/+68 before tail-call | Additional preparation stage confirmed; full H4 arbiter/abort contract unresolved |

Original C3 sch_arb.o SHA256
`c7ff875fcb992124742bea70ae3928f341c654a501f6d6398ffd249cd7c7bb4c`.
Fresh seven-routine Ghidra export SHA256
`93709484a844e5984c1ba3bd112a024ab878059a597335aec5c3efb51110a3f5`.
Fresh focused Ghidra exports in `/tmp/c3-scheduler-plan-validation`; raw exports,
objects and logs remain outside Git. Other pinned archive/ROM hashes and exact
proofs: [native scheduler](custom_scheduler.md), [handoff](deferred_bis_handoff.md),
[H4 preparation](h4_iso_preparation.md), [QoS/capacity](bis_acl_qos.md).

H4 shared SDK configuration permits6total BIS across up to2BIGs,default2BIS.
Its header configures ACL/CIS/BIS counts separately. This is resource capacity,
not proof of six arbitrary streams plus ACL at their worst-case airtime.

## REA validation status — partial, explicitly blocked

REA6.7.0 is connected (207tools), Ghidra detected. Native `open_binary` rejects
C3 ET_REL and soft-float ET_EXEC; its admitted RISC-V lane requires fixed-address
ET_EXEC with double-float ABI. H4 relocatable objects are outside that lane too.
No original bytes/ELF flags were altered. Direct Ghidra validation above succeeded;
there is NO successful REA native decompilation Evidence for this plan.

REA recorded/exported these residual questions:

- `unk_7ac86271c1da25bcb0966d63c2d1116652ea952538e261543962b7abf38dd557`:
  original-artifact provider support. Mutation Evidence
  `ev_3615a2c1337cc9e551578e77100b025160b2a620c97c507e066890ae8e6343d2`.
- `unk_29c02d6bda746a95a3cf1b690f8020b56cf22b968c0d854d717e4ff25223e4e3`:
  complete global handover contract and latest ACL timeout. Mutation Evidence
  `ev_ea878220904fff01bc5d201b23bf701e00aab8552fd64c345eb15884febd8f0a`.

These records preserve analyst-entered questions, NOT independent artifact proof.
Bundle `/tmp/c3-scheduler-plan-validation/rea-plan-evidence.json` contains2records/
2unknowns. Re-run native REA validation only when its provider admits the original
ABI, or through another genuinely supported provider. Do not mislabel direct
Ghidra exports as REA evidence or treat tooling limits as a hardware blocker.

## Immediate next work

1. Identify one idle startup boundary before admitting ACL or BIS. Capture
   independent evidence for both disabled timers and sleep mirrors, empty
   programmer state, retired callbacks, and frozen producers. Resolve the
   pinned insert hook at offset 0x860 before permitting publication.
2. Rehearse the existing handoff sequence with the lifecycle provider in
   read-only preflight. After preflight qualifies, publish and read back the
   table, complete ownership transfer, bind and arm entries, verify again,
   then resume producers. Audit disable, reset and sleep/wake before sustained
   tests.
3. Qualify a no-radio timer event, then advertising, scanning, initiating,
   periodic sync and ACL independently. Record cancellation and retirement
   receipts for each family. Test one BIS, two BIS and finally two BIS with ACL.
4. Keep 500 µs clearance per side as the comparison baseline. Investigate
   playback tuning after mixed operation passes. Record scheduler misses,
   ACL supervision failures and SDU losses separately.

The first observation point is after successful `nimble_port_init()` and
before `nimble_port_freertos_init(host_task)` in the BIS player. The pinned
NimBLE port initializes and enables the controller, then initializes the host
before returning. This establishes ordering relative to the application host
task. Controller-side producers, timer mirrors, and outstanding callbacks still
need separate readback. Treat observations at this point as diagnostic until
the frozen boundary is proven.

The original CIS objective remains separate future work. The recovered ownership,
calendar and native adapter should be reusable there, but this plan does not
establish CIS LLCP, acknowledgements, encryption or standards compatibility.

### Implementation update: first/fallback storage

The initial Stage2 change adds two fixed component-owned storage records in
`c3_acl_controller_rx.c`: descriptor, plan, payload and raw RX words. Record0
survives fallback selection; record1 is selected only after the existing exact
native retirement check. These are our own structures, not native ABI layouts.
The physical activity and timer are still serial, as are current ownership and
receipt counters. Independent live event ownership and native backing remain
unfinished; separate arrays alone do not resolve the observed ACL timeout.

The following increment also moves node identity, publication/EOF/retirement
flags, native queue-pop receipt, removal status, callback/deadline/stop counters,
packet counts and selected copy/channel into each record. The timer's armed count
is recorded per event; the timer itself remains shared. Native end-wrapper
tickets encode the record index and fail closed if it changes before the matching
pop receipt. Session fault and stop-refusal evidence remain sticky across both
records. Pair summary counters remain group-level. No additional native queue
head is published concurrently and no hardware activity layout is changed.

### Offline contract update: timer and cancellation

See [arbiter timer/cancel evidence](arbiter_timer_cancel.md). Original relocations
resolve the time getter, HUS timer setter, software interrupt request and list
operations. A pure C `native_timer_target` model now reproduces the200us rearm
clamp, coarse delay and wrap policy. It does not own/program the live timer.
Deferred cancellation pops before node+32 callback and drains an initial bounded
count. Full option semantics, displacement routing, H4 cancel equivalence and
quiescence/sleep integration remain open. This advances stages1/3, not takeover.

### Offline conflict/priority shadow models

[Actual ROM/archive comparison](arbiter_priority_conflicts.md) now establishes
six conflict classes and one pairwise priority decision table. Component-owned
pure helpers reproduce these limited contracts;420000host differential cases
and explicit priority/active/mode tests pass. No live caller is enabled. The ROM's
fixed-mode active overlap exception is documented separately from pending-node
displacement; neither authorizes overlapping RF. Full-list option/deadline,
callback/sleep invariants and replacement routing remain unfinished.

### Whole-list shadow progression, 2026-10-26

The [bounded insertion shadow](arbiter_whole_list_shadow.md) now combines initial
lead checks, fine-preserving coarse shifts, raw latest-coarse checks, pairwise
priority decisions and transactional victim proposals. It handles a canonical
nonoverlapping pending-list subset with a separate active node. It neither
mutates native lists nor owns timers/callbacks. Next is generation-checked
proposal commit and deferred-cancel/retry lifecycle modeling, followed by live
shadow/native comparison when hardware is available.

### Shadow transaction lifecycle, 2026-10-29

Stage 3 now includes generation/revision-checked proposal commits and bounded
FIFO deferred-cancellation receipts. Victim state is retained until exact ack;
capacity/stale/receipt failures are transactional. See whole-list shadow notes.
These component-owned models have no native adapter caller and do not change
live ACL/BIS scheduling. Global takeover and continuous coexistence gates remain.

### Shadow cancel/retry progression, 2026-10-29

Added explicit pending cancellation and quiescent generation transitions.
20,000 mixed model operations preserve identity/conservation/nonoverlap; retry
uses fresh ID and proposal. No active/programmed cancellation or native timer
handover is enabled. Next: bounded comparison adapter for captured native
transactions, retaining the native owner and the 500 us ACL baseline.

### Native retry-scan model, 2026-10-29

Implemented one deferred node's pending-suffix scan using recovered ROM control
flow. It preserves fine phase, shifts rather than displaces blockers, and retains
failed latest-bound retries. Focused sanitizer/property checks and target build
PASS. It is not yet a whole-list/native callback dispatcher or live arbiter.

### Whole deferred-pass model, 2026-10-29

Stage3 now models one bounded original-list retry pass with identity-preserving
reinsertion and retained failures. Later retries account for earlier reinsertions.
This differs from the component cancellation receipt/new-ID retry lifecycle.
Remaining work includes callback-dispatch modeling, native snapshot comparison,
timer/sleep/coexistence contracts and controlled handover. No live ownership change.

### Cancellation-dispatch ownership, 2026-10-29

Offline stage3 calendar now retains a callback-owned event after FIFO pop and
until completion receipt, and bounds each pass by its initial queue count.
Callback-generated work is left queued. Native callbacks/timers are not routed
through this code. Next decisive integration evidence remains complete native
splice/pre-retry captures plus verified timer/sleep/coexistence boundaries;
model completeness alone does not permit takeover.

### Preparation timer intent, 2026-10-29

Added raw ROM head-readiness classification and read-only calendar timer plans.
787,500timing cases and target build pass; no live timer programming. Recovered
software late-head/next-head assertion path must be accounted for before replacing
dispatch. Native active pointer assignment precedes node start callback; programmer
retirement remains independent. Sleep/coexistence transitive contracts still open.

### Active-event lifecycle subset, 2026-10-29

Offline calendar now separates start callback, arbiter ownership and programmer
ownership, with independent identity/generation receipts and uncertainty retention.
Only one live event is admitted; concurrent publication/rescheduling is explicitly
unsupported and native runtime is unchanged. Next integration step must establish
actual receipt capture and physical context bounds before multi-event dispatch or
timer handover. This does not resolve continuous two-BIS+ACL coexistence by itself.

### First native receipt integration (no-radio only), 2026-10-30

Existing completed no-op task records can now feed a default-OFF lifecycle replay
adapter. It checks restricted ownership receipts without new native calls or list
reads; RX and delayed timing remain incomplete. Diagnostic ON build and focused
host tests pass; no live C3 capture yet. Full insertion comparison still requires
pre-retry victim observation; active RX requires separate publication/pop records.

### RX receipt replay contract, 2026-10-30

Added restricted single-job publication/removal/pop replay with exact tuple and
queue progression checks, tested at every ring slot. The subsequent capture
integration retains all raw stages behind the default-OFF recorder flag; no
fields are inferred from clean flags. No native RX agreement or takeover claim.

### Integrated dispatch and capture tooling — 2026-10-30

`c3_iso_shadow_step` now connects readiness, one-late-head deferral, DUE handoff,
next-head timer intent and cancellation-work indication in one transactional,
serialized iteration. Existing independent start/publication/removal/pop receipts
still govern release. A second late head is reported with no partial mutation;
this intentionally differs from the native assertion path. A live event or open
cancellation pass returns BUSY. The single-live-event limitation remains: this
core cannot yet replace native overlapping preparation/publication.

RX native capture is now implemented behind the default-OFF receipt replay flag,
including raw stage logs. `tools/replay_arbiter_rx.py` independently recomputes
lifecycle classification with the actual C model; missing stages stay incomplete,
duplicate records are refused. This advances observation and offline integration,
not live timer ownership. See [timer routing and sleep](arbiter_timer_routing.md).

| Gate | Current state | Required next evidence |
|---|---|---|
|bounded insertion/conflict/retry/cancel models|implemented, host tested|native complete splice/pre-retry comparison|
|serial dispatch and independent retirement|implemented, host tested|native callback timing and complete receipt matches|
|RX diagnostic capture and task replay|complete native single-RX MATCH at12.5ms Mac ACL; clean restoration|repeatability/perturbation and concurrent native workload|
|shared timer routing / sleep coupling|original ROM reads/writes mapped|live installed table targets, timer handover and restart ownership|
|multiple in-flight event contexts|first/fallback fixed records; physical context serial|backing-reference proof before concurrent programming|
|two-BIS + ACL continuous quality|experimental; prior quality gate failed|timed failure attribution, then source-controlled stereo/ACL runs|
|global scheduler takeover|disabled|all reachable seams, bypasses, sleep/coexistence and one-owner handover verified|

No amount of synthetic iteration establishes the last four hardware gates. Do
not enable takeover merely because this table's offline rows pass. The next C3
run should collect the new bounded receipts first, retaining 500us ACL clearance
per side and the current native programmer guards.

### First native RX receipt agreement — 2026-10-30

Local Mac ACL replaces remote Debian for radio testing. Corrected receipt-only
sampler workload to match the actual single RX submission; guards unchanged.
One complete native RX receipt independently replays MATCH at12.5ms ACL, clean
restoration and re-advertising after12s client-held connection. Earlier15ms run
also matched with25s ACL. See timer-routing notes for hashes, no-admission abort
limitation and exact scope. No real BIS payload or custom global scheduler was
executed; native insertion/victim-transfer and takeover gates remain open.

### Combined step now exercised by native receipt replay

The task adapters now run the combined step against native single-event receipts.
C3 run MATCH, clean release/re-advertising and measured logger spare stack760bytes.
Step local frame reduced896->144bytes, differential/sanitizer and target checks
pass. This is shadow/native lifecycle agreement, not global scheduler replacement.
Multiple in-flight contexts, insertion/victim-policy capture, installed seam
routing, sleep/coexistence handover and continuous stereo/ACL remain open.

### Resume checkpoint — 2026-11-13

Repository/source audit and focused host checks only; no flash, RF test or runtime
scheduler activation. Existing uncommitted work retained. Four actual-source
suites rebuilt with Clang AddressSanitizer/UndefinedBehaviorSanitizer and passed:
`iso_scheduler`, `native_conflict` (420000 differential cases), `arbiter_shadow`
(10000 transaction invariants), `arbiter_dispatch` (24000 starts/4000 cancellations
and 40000 compact-dispatch differential transactions). These do not qualify RF.

Resume the scheduler work independently of the nRF/Sony microphone investigation.
The latest recorded native RX MATCH remains a restricted single-event receipt;
global arbiter ownership has not transferred. Retain the user-selected 500us ACL
clearance per side as the experimental comparison baseline, not a qualified
production default. No C3 USB serial device was visible during this checkpoint.

Next sequence:
1. Collect complete insertion/pre-retry victim, cancellation and RX retirement
   records using existing default-OFF recorders, with native scheduling retained.
2. Replay those records against the model; account for missing/contradictory
   stages before modifying arbitration decisions.
3. Establish multiple in-flight backing/ownership and installed timer routing,
   sleep/coexistence and one-owner handover contracts before global takeover.
4. Requalify continuous two-BIS stereo plus ACL and later-copy recovery, then
   integrate that lane with normal official ISO callbacks and receiver lifecycle.

Stable BIS-only playback remains separate from the experimental ACL coexistence
lane. No new encrypted-CIS result on nRF demonstrates C3 scheduler functionality.


### Expanded end goal — 2026-11-13

User explicitly requests complete replacement of the native scheduler for all
Bluetooth packet types on C3. Treat this as replacing **global BLE event
arbitration and dispatch**, not just choosing BIS gaps around stock ACL. The C3
scope remains BLE; replacing a scheduler does not implement absent protocol
roles or replace packet/baseband engines.

Retain native event producers and their proven per-role LLD callbacks initially;
route every scheduling request through one private compatibility adapter. Cover:

| Producer / event family | Required adapter contracts | Qualification |
|---|---|---|
| Advertising, extended/auxiliary and periodic advertising | insert/remove, auxiliary chains, cancel, preparation lead | pending |
| Scanning, initiating and auxiliary follow-up | window shifts, chain deadlines, cancel/retry | pending |
| Periodic sync | recurring anchors, channel updates, loss/termination | pending |
| ACL central/peripheral events | mandatory anchors, retransmission/control timing, updates/termination | pending |
| Component BIS and BIG control | per-copy identity, dual-channel fairness, early end, complete queue retirement | bounded prior evidence only |
| Test/vendor/controller-internal users | inventory all insertion/programming bypasses; explicit coverage or refusal | pending |
| Future CIS/BIS TX producers | same scheduling contracts once their protocol engines exist | protocol work separate |

Do not model radio packets as independent RTOS jobs: event callbacks and the
baseband still handle packet/subevent timing inside a scheduled activity.
Native programmer bypasses must be inventoried before claiming complete global
coverage. Complete interception requires verified call sites, not symbol names.

Implementation order: (1) current timer-plan revalidation, (2) common producer
adapter/coverage inventory, (3) multiple in-flight records with separate arbiter
and programmer receipts, (4) callback/cancel dispatch and timer ownership lease,
(5) sleep/coexistence handover, (6) opt-in live one-owner replacement and staged
producer qualification. No flashing requested in this work session.

Added `c3_iso_shadow_timer_validate`: recomputes a captured timer intent against
current time and calendar generation/revision/head identity. Refuses active or
uncertain ownership, pending cancellation work, due/late heads, and stale/tampered
plans. Quiescent disable is admitted. This is pure model validation, not a live
hardware timer lease; the native timer remains untouched.

### Common event identity/ownership registry — 2026-11-13

Implemented `c3_sched_events`: eight preallocated component records, typed
producer family, opaque producer cookie, generation plus monotonically allocated
ID, and separate arbiter/programmer/callback ownership bits. Admission validates
timing, bounded capacity, duplicate live cookies and aliasing before mutation.
Retirement requires every owner to release independently; uncertainty remains
sticky even after all completion bits release. Generation advances only when no
records remain. Initialization is for fresh/quiescent storage only.

This is a component-owned identity/ownership foundation, not a native ABI, a
complete compatibility adapter, or multiple simultaneous radio authorization.
The existing shadow calendar still has its single-live-event restriction. No
native producer hooks or callback/timer routing were changed. Next connect
registry identity to calendar records and checked native observations, then
implement the event-family adapters from verified call sites.

Host test passed with `-Wall -Wextra -Werror` and ASan/UBSan: capacity refusal,
transactional unchanged output, independent owner release, recycled-slot stale
ID rejection, generation rejection and uncertain-state retention. Component
CMake and existing receiver host runner include the new module/test. No target
build, flash or RF validation in this step.

### Registry/calendar transaction bridge — 2026-11-13

Added `c3_sched_bridge`: admission uses caller-preallocated scratch to commit
registry identity and freshly recomputed calendar geometry atomically. Duplicate
cookies, capacity/policy refusals, aliasing and inconsistent ownership retain the
original state and output key. Committed adjusted geometry is copied from the
calendar, not an editable proposal result. Displaced entries remain registered
until their FIFO cancellation receipt; exact generation/ID acknowledgment releases
calendar and arbiter-held record together. No identities are reused in a generation.

The bridge currently admits only pending/deferred events with modeled arbiter
ownership. Active/programmed/callback-owned states and uncertain records refuse;
this deliberately preserves the existing single-live-event restriction rather
than claiming concurrent native programming. Producer cookies are opaque and
are never dereferenced. Native callbacks/MMIO and hardware timers are untouched.

Focused actual-source bridge test passed with strict compiler warnings and
ASan/UBSan: atomic refusal, conflicting-event rejection, stale/out-of-order
cancellation, workspace aliasing and uncertainty retention. Component build
sources and receiver host gate include it. No target build or flash performed.
Next implement identity-checked prepare/start/retirement bridge receipts, then
bind event-family adapters to verified native seams.

### Prepare/start/retirement bridge — 2026-11-13

Extended the bridge consistency contract to one active event. DUE preparation
moves the head and acquires callback ownership atomically. A start receipt drops
callback ownership and records confirmed programmer publication, no publication,
or sticky unknown publication in both tables. Separate arbiter-removal and
programmer-retirement receipts can arrive in either order; only their final
confirmed release retires the registry record. Wrong generation/ID, duplicate,
pre-start and unknown-publication release attempts cannot publish partial state.

Preparation is conservatively blocked while deferred cancellation remains.
Multiple in-flight contexts and cancellation callback dispatch remain separate
work; this does not change native controller execution or enable timer writes.

Strict-warning ASan/UBSan bridge test PASS for both retirement orders,
no-publication removal, unknown retention and repeated/early receipt refusal,
plus previous admission/cancellation tests. No target build, flash or RF run.

### Bounded cancellation callback bridge — 2026-11-13

Added begin/take/complete/end cancellation-pass transactions. TAKE removes the
original FIFO head and transfers registry ownership from arbiter to callback;
COMPLETE requires exact generation/ID before retiring callback storage. A pass
uses the initial FIFO count, so callback-generated cancellations remain queued
for a later pass. Early END, nested BEGIN/TAKE and wrong completion receipts
leave committed state unchanged. Preparation is blocked during a cancellation
pass; dispatch while an event is active remains conservatively unsupported.

Actual-source bridge test passed under strict warnings, ASan and UBSan,
including the prior admission/lifecycle tests and a callback-generated queued
cancellation that must wait for a second pass. No callback function pointer is
invoked here. Native ABI hooks and timers remain unchanged; no flash/target build.
Next establish a bounded per-event programmer lease model before lifting the
single-active-event limitation, and wire this foundation into captured producer
receipts before native replacement activation.

### Management surface and target compilation — 2026-11-13

Bridge now provides checked pending cancellation, idle-only generation advance,
copy-out event lookup, and revalidated timer intent. Tests exercise these through
the bridge rather than mutating cancellation lists directly. All admission,
lifecycle, bounded callback dispatch and management tests pass under strict
Clang warnings and ASan/UBSan.

Four actual C modules (`c3_sched_events`, `c3_sched_bridge`,
`c3_iso_arbiter_shadow`, `c3_iso_scheduler`) compile warning-free with pinned
C3 GCC, `-Os -march=rv32imc -mabi=ilp32 -fstack-usage`. This is standalone
cross-compilation, not a linked ESP-IDF application build. Bridge admission
reports208bytes local stack; prepare80, cancellation dispatch96, receipt48 and
timer intent64. These exclude callees/preemption and are not callback stack or
WCET bounds. Keep the bridge outside controller callbacks until qualified.

Located the original rev3 ROM ELF under installed esp-rom-elfs/20241011 and
verified its SHA-256 matches the recorded
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
Further native call-site recovery can use the original artifact; there is no
need to infer global interception completeness from the controller archive alone.
No runtime takeover or hardware result is claimed.

### Multiple programmer-observation leases — 2026-11-13

Added fixed16-slot `c3_sched_programmer` ledger based on the existing verified
queue-retirement geometry. Each publication observation binds an already
programmer-owned registry identity to exact slot, callback, token and backing.
Duplicate live event identities and shared backing refuse. Pop requires exact
head identity and independently supplied queue progression; it removes only the
ledger lease, never silently releasing arbiter/callback/registry ownership.
Unobserved native entries are not inferred to belong to this component.

Tests pass with ASan/UBSan and strict warnings for every ring start position,
including wrap, two simultaneous distinct backing leases, duplicate publication,
wrong-head retirement, repeated pops and retention of independent registry
ownership. Native token0 is admitted. The module cross-compiles with strict
C3 RISC-V warnings. This is an observation contract, not a live snapshot reader
or authorization for concurrent radio programming. The bridge calendar retains
its single-active limit. Physical backing identity and publication/retirement
seams still require native integration and eventual hardware qualification.

Component sources and host runner include the ledger. No flash, MMIO, callback
installation, live global handover or complete-replacement claim.

Privacy/address-renewal is now an explicit additional native producer in the
coverage inventory (original-ROM IP-table6b0 call verified at4001ff90..ffa2).
Registry and bridge strict-warning ASan/UBSan tests passed after adding the
family. Global takeover remains disabled; privacy renewals require maintained
callback/retry/priority behavior alongside ordinary link events.

### Native receipt replay through registry/bridge — 2026-11-13

`c3_sched_bridge_rx_replay` now replays the existing complete single-RX format
through registry ownership and bridge prepare/start/independent retirements.
The command-line RX replay tool uses it. It retains the prior captured-field
validation; that shared format gate is not an independent RF oracle. Observed
node geometry seeds the model without inventing insertion-time state.

Focused ASan/UBSan bridge tests pass at all16queue positions with contradictory
token and incomplete-stage rejection. Three replay-tool tests pass; updated
bridge cross-compiles warning-free for C3. These are test-fixture results, not
fresh replay of a retained hardware recording or new runtime evidence.

The capture format lacks a physical backing pointer/reference observation.
Therefore the adapter intentionally does not fabricate programmer-ledger input
from the arbiter object pointer. Integrating the multi-lease ledger requires an
extended verified native backing/publication capture seam. Existing MATCH
scope remains single-event lifecycle only, with insertion_compared=0.
No native callback replacement, hardware timer changes or flash performed.

The existing default-OFF RX receipt logger now invokes bridge replay rather
than calendar-only replay, using two dedicated static bridge objects. This is
normal-task diagnostic routing only; the recorder's controller/ISR paths and
retirement gates are unchanged. Extra static memory exists only when
`C3_CIS_RE_ARBITER_RECEIPT_REPLAY` is enabled. Diagnostic-ON linked target build
and runtime stack/RAM qualification remain required before flashing this change.

### Linked firmware validation — 2026-11-13

Built the real `examples/bis_player` against pinned IDF in two fresh external
build directories. Normal profile linked successfully; the full receiver host
gate against that build passed. A separate diagnostic profile retained all CMake
safety prerequisites and enabled controller RX plus arbiter receipt replay; it
also linked successfully. No guard was weakened to configure either profile.

Diagnostic ELF symbol inspection confirms `c3_sched_bridge_rx_replay`,
`c3_sched_bridge_prepare` and `c3_sched_bridge_receipt` survive linking. Dedicated
static replay scratch and workspace are1208bytes each (2416total), not task/ISR
stack allocations. The diagnostic profile has two unused-function warnings in
example main; no new scheduler-module warning was observed. Runtime logger stack,
WCET and RAM sufficiency remain unqualified. No image was flashed.

Normal ELF SHA256:
`2a617da9e25d60075f4b02af4dbf49b07d50cf6b851479eec452c6607e506954`.
Diagnostic ELF SHA256:
`9fe2a8d057265635372f303e1ce8c5df2bfcda7be64a949bb4d27128acc94e53`.
Artifacts/logs remain under `/private/tmp/c3-scheduler-{firmware,diagnostic}-check`
and `/private/tmp/c3-*-build*.log`, outside commits.

Build success is not native interception or global dispatcher completion. Still
required: verified per-family interception and producer ABI translation, multiple
in-flight calendar semantics with physical backing receipts, exact native timer
lease/handover, alarm/planner/slice contract coverage, sleep/coexistence policy,
and eventual runtime event-family qualification. Keep replacement inactive.

### Arbiter-active versus retained programmer contexts — 2026-11-13

Added explicit `c3_sched_bridge_detach_programmer` model transfer, only after
confirmed arbiter removal and completed start callback with known publication.
It retains the immutable event node and programmer ownership in bounded storage,
then frees the calendar's arbiter-active position. No programmer-retired receipt
is invented. Another event can now be admitted/prepared while earlier programmer
contexts remain held. Exact later pop receipt retires only its matched retained
identity, even when a different event is currently active. Unknown publication
cannot detach; live records still block generation advance and cookie reuse.

The retained-context count participates in consistency/capacity checks. Programmer
backing/queue validation is still a separate required observation; model detach
does not prove safe physical overlap. This changes the prior single-entire-
lifetime restriction into one arbiter-active plus bounded programmer-retained
lifetimes. Native compatibility adapters and radio authorization remain inactive.

Strict-warning ASan/UBSan bridge tests pass, including old programmer retirement
while a new event is active, early detach rejection, duplicate pop rejection,
retained-generation refusal and complete final cleanup. Existing RX replay tool
three-test suite passes. Both actual normal and diagnostic-ON IDF firmware builds
link after this change. No flashing or runtime scheduler handover.

### Native event prefix decoder — 2026-11-13

Added `c3_sched_native_event_decode` for caller-copied stable common-node
snapshots. Bytewise little-endian reads avoid casting native structs or requiring
host alignment. Only verified +4/+8 timing,+16duration,+22priority,+20raw options,
+24start callback and+32cancel callback fields receive labels; +23/+28 remain
opaque. Intrusive next pointer and latest-coarse raw value are preserved. No
callbacks are invoked, pointers dereferenced, or producer/BIS/token identities
invented. Range/length/alias refusal leaves output unchanged.

Strict-warning ASan/UBSan tests pass for unaligned input, maximum clock wrap,
all short-prefix lengths, invalid coarse/fine/duration, and opaque preservation.
Both actual normal and diagnostic-ON IDF firmware builds link with the decoder
included. The decoder is not yet attached to global native interception, and
option preservation alone does not implement all retry/shift semantics. No
flash or runtime activation.

### Timer ownership transfer protocol — 2026-11-13

Added `c3_sched_timer_owner` with epoch/ticket-checked begin/complete/unknown
states. Begin requires independently captured serialized quiescence: producers
frozen, timer disabled, sleep mirror disabled, IRQs/callbacks quiescent, and empty
programmer/calendar. Neither owner passes dispatch checks during transfer.
Completion additionally requires separately verified route installation and
fresh serialized evidence. Failed completion retains the transition; unknown
outcome is sticky. Epoch changes invalidate old owner checks/tickets.

This is software ownership protocol only. It performs no timer MMIO, function
pointer writes, native snapshot capture or sleep transition. Abstract evidence
flags are not native structure declarations and cannot authenticate themselves;
verified runtime serialization and observation must supply them. It therefore
does not close timer/sleep/coexistence handover gates by itself.

Tests pass with ASan/UBSan/strict warnings, independently dropping every
quiescence prerequisite, stale ticket/epoch, route-readback refusal, transition
exclusion, successful transfer and irreversible unknown retention. Both normal
and diagnostic-ON actual IDF firmware builds link. Nothing flashed or activated.

### Installed scheduler route evidence — 2026-11-13

Added `c3_sched_routes` to read the pinned 46 scheduler IP-table positions and
modules-table timer setter at+0x2dc. The offsets come from original `ip_funcs.o`
relocations, not a guessed C table layout. The pure decoder accepts stable
caller-owned table snapshots, checks lengths/aliasing and preserves output on
refusal. Optional target capture requires normal task context, aligned DRAM table
ranges and a stable table-pointer pair across an interrupt-masked read. It
publishes output only on success. This is advisory observation: the critical
section does not establish global high-priority callback quiescence or safe
handover, and captured targets are never called or changed.

`C3_CIS_RE_SCHED_ROUTE_SNAPSHOT` defaults OFF. With the existing controller-RX
diagnostic lane enabled, its normal-task report logger records one successful
snapshot per boot, outside controller callbacks. Snapshot storage is196bytes;
current bridge replay scratch/workspace are1536bytes each, superseding the older
1208byte figures above. Capture also uses one196byte temporary on the task stack;
stack high-water and capture WCET remain unmeasured. No snapshot was taken on
hardware in this step.

Added `tools/check_scheduler_routes.py`: compares a complete capture against
original relocation audit JSON and the linked ELF symbol table. Reports MATCH,
DIFFERENT (possibly intentional override), UNRESOLVED or INVALID. It rejects
partial/incompatible inventories, duplicate offsets and orphan rows, and never
merges captures across headers/boots. A match does not prove ABI compatibility,
producer interception, quiescence or safe patching. Input hashes accompany its
JSON report. No synthetic capture is presented as a hardware result.

Validation: normal and diagnostic-ON firmware builds PASS; diagnostic ELF links
`c3_sched_routes_capture` and the task logger. Full receiver host gate PASS
(radio not tested), four route-comparison tests PASS and three RX replay tests
PASS. Artifacts under `/private/tmp/c3-route-*`, outside repository. No flash,
controller state modification or global scheduler activation. Next: obtain
runtime route evidence when hardware testing resumes, and resolve native
producer/start/cancel, timer/sleep and planner/slice contracts before takeover.

### Native removal and self-reinserting cancellation callbacks — 2026-11-13

Implemented separate removal semantics in the serialized bridge, rather than
misusing cancellation notification. Pending/deferred unlink produces no
callback; pending-head unlink emits timer intent. Active removal can occur
inside start callback without freeing its immutable record; subsequent
publication and exact programmer retirement remain independent. Return0 from
native-style no-op paths never authorizes storage reuse.

Added explicit same-cookie successor admission from the current cancellation
callback, motivated by the original-ROM privacy-renewal callback. The successor
has a fresh key/fixed record and adjusted geometry; the old callback identity
survives until its own completion. Ordinary duplicate-cookie calls still refuse.
Remove-by-cookie chooses the arbiter-owned successor, not the popped callback.
Deferred-list mutation during an open cancellation pass and active unknown
ownership remain unsupported/refused. This is still an offline component core,
not runtime native interception. Evidence, exact addresses and test-contract
correction: `arbiter_timer_cancel.md`, latest section.

Validation after both removal and callback-successor changes: full receiver host
gate PASS (radio not tested), strict ASan/UBSan bridge tests PASS, normal and
route-diagnostic actual IDF builds PASS. The route parser's four tests are now
part of the host gate. No flash. Normal ELF SHA256 remains
`2a617da9e25d60075f4b02af4dbf49b07d50cf6b851479eec452c6607e506954`;
diagnostic ELF SHA256 is
`8daa76076838ae893c7134a8e1ef3936b5c81b35584ad2475910284d6cebb938`.
Unused new entry points may be linker-collected: compilation does not imply
runtime native routing. Native global interception remains OFF.

### Native admission and exact callback selection — 2026-11-13

Added `c3_sched_bridge_admit_native`: caller-stabilized36-byte common-prefix
snapshot enters the transactional bridge through the existing bytewise decoder.
Raw mode is decoded only from options bits14..15; latest coarse, priority,
requested timing and callbacks come from the recovered prefix. Event family and
producer cookie remain explicit caller evidence, never guessed from symbols.
The result retains submitted raw fields (including opaque values and intrusive
next value), exact event key/cookie/family and effective admitted geometry.
Requested versus adjusted times are separate; no native timestamp/list writeback
is performed. Raw token/BIS/copy identities remain unset rather than invented.

The same adapter handles the supported callback-only successor case, checking
current cancellation callback identity and unchanged family/cookie. Old and
successor results remain separate immutable caller-retained records. Ordinary
snapshot aliasing, malformed inputs, deadline refusal, duplicate identity and
wrong successor ancestry leave the bridge and output unchanged. Workspace is
scratch and can change on refusal. No new heap or global buffers were added.

Added `c3_sched_bridge_callback_select`: returns the raw start/cancel target and
producer cookie only while that exact key owns the relevant callback, and checks
family/cookie/effective geometry against the live component record. A zero raw
target is valid no-callback data; lifetime completion still needs its separate
receipt. Selection survives proven arbiter removal during a start callback and
stops after callback completion. An old cancellation record cannot select the
successor's start callback. No target is cast/called, no C callback prototype is
introduced, and this is not an authentication mechanism for untrusted records.

Caller must retain admission results in its preallocated per-event record pool
until exact final retirement. This increment does not install that native owner
or pointer routes. Full native retry-option/writeback semantics, producer-specific
tails, backing lifetime, route compatibility, dispatch execution, timer/sleep
handover and ISR timing remain separate unclosed gates. Task/offline bridge use
continues; these APIs are not qualified as live controller callbacks.

Validation for this adapter: full receiver host gate PASS, including new
ASan/UBSan native-admission/callback suite and existing lifecycle suites; RX replay
three tests and route-parser four tests PASS. Normal and route-diagnostic actual
IDF builds PASS. Incremental build logs show no new warnings. No hardware tests,
flash, native callbacks or route changes. Next adapter work must resolve actual
producer binding and guarded native timestamp/list writeback, then dispatch and
timer/sleep handover; accepting snapshots alone is not global interception.

### Guarded coarse-time writeback and owner-gated removal — 2026-11-13

Added `c3_sched_writeback` plan/commit for serialized caller-owned ordinary RAM.
The pinned ROM insertion shift at4002fe6a..9c computes a new coarse timestamp,
loads the original fine timestamp at4002fe86, and stores only node+4 at4002fe94.
The existing instruction evidence is in `arbiter_priority_conflicts.md`; this
increment does not introduce a native structure cast or callback prototype.

Plan requires an exact pending, arbiter-only component record and immutable
admission identity/family/cookie/effective geometry. It preserves all36 submitted
prefix bytes as an expected image, records calendar revision and timer epoch,
and permits only a coarse change with identical fine/duration/priority. Output
must not alias the node or component control records.

Commit requires the same still-valid plan, component timer-owner epoch, exact
aligned node address, unchanged36-byte prefix, and WAIT preparation timing. C3
build additionally checks DRAM boundaries. It writes only bytes+4..7; identical
timing skips the stores. All refusal paths precede the first store. A changed
node, callback/opaque byte, calendar revision, owner epoch or preparation phase
refuses; a successful changed-time commit makes the original plan stale.

This is a RAM mutation primitive, not a live native hook. Caller must independently
prove exclusive access, native node lifetime and actual timer-route handover
across compare/write. The software timer-owner object cannot establish those
facts, and byte stores are not an atomic cross-ISR compare-and-swap. No routine
installs routes, invokes callbacks, changes native lists/timers or acquires
serialization. It remains task/offline qualified and disconnected from live
controller execution. Unknown native ownership must never be overridden.

Added `c3_sched_owned_remove`: component-calendar removal additionally checks
owner epoch and expected revision, preserving raw0/2 outcomes and independent
callback/programmer leases. Native node/list bytes are not unlinked by this API;
pending-head timer intent remains a separate operation. Refusal leaves calendar
and output unchanged; workspace can change. Writeback refusal retains any prior
component admission and does not authorize fallback to native insertion.

No new global storage or dynamic allocation. Plans/workspace belong to the
caller's preallocated owner records. Full native insertion/removal interception,
list compatibility, retry writeback, dispatch execution, sleep/coexistence
handover and runtime qualification remain unfinished. No flashing.

Validation: strict-warning ASan/UBSan writeback/removal suite PASS, full receiver
host gate PASS (radio not tested), normal and diagnostic actual IDF builds PASS.
The132-byte fixture verifies that only coarse bytes change and every other
prefix/tail byte is preserved; all36 prefix-byte mismatch cases refuse without
writing. Ownership/revision/time and removal cases pass. No hardware execution
or flashing. Artifact logs `/private/tmp/c3-writeback-*` remain outside Git.

### Admission while an event is active — 2026-11-13

Removed a blanket software restriction in calendar proposal: an active event
no longer rejects every new insertion. Proposal now passes the active geometry
into the already recovered conflict logic while arbiter ownership remains held.
Higher candidate priority cannot displace the active entry. Ordinary compatible
pending work can be admitted while the active callback/programmer lifetime is
retained; no second prepare/start is authorized by that admission. Once arbiter
ownership is removed, programmer-only geometry is not treated as native arbiter
active, but separate physical backing/programmer retirement gates remain required.
Unknown active ownership continues to block admission. Commit recomputes through
the same proposal path and retains revision checks.

The motivating check did NOT establish a start-callback self-reinsertion route:
ROM `r_lld_rpa_renew_evt_start_cbk`4001fee0..ff74 stores an alarm at node+36,
sets its callback through IP+2a0 and tailcalls IP+70c at4001ff4e..58. Its body
has no direct insertion-slot call. Cancellation self-reinsertion remains the
separately confirmed case; no unsupported start-successor extension was added.
This reinforces that alarm routing is required for global scheduler takeover.

New bridge test covers admission during an active start callback, protected
equal-priority overlap refusal and the native higher-priority active exception
without active displacement, queued BIS while
ACL remains active, exact old programmer retirement after preparing the next
event, and unknown-publication admission refusal. This changes a component
restriction, not a native timer/route or RF reservation. No flash.

The first new host test incorrectly expected all higher-priority nominal active
 overlaps to refuse. Existing verified native relation3/4 exceptions deliberately
 admit some overlaps without displacing active. Corrected that test to cover
 equal-priority refusal plus higher-priority active preservation and explicit
 pending removal. This is not evidence of safe overlapping RF execution. No
 hardware failure occurred.

An older lifecycle test also expected proposal itself to be invalid whenever
active. It now checks a valid proposal with a non-ALLOW conflict decision and
unchanged calendar. Focused shadow suite passes10000 transaction invariants;
bridge sanitizer tests and both actual firmware builds pass. No test guard was
removed for unknown ownership, premature prepare or programmer retirement.

### Timer readback and handover checks — 2026-11-13

Added timer readback comparison and begin/complete adapters tied to the sleep
coarse mirror and the setter's raw register operands. Disabled requires both
mask800clear and sleep sentinelffffffff; programmed target requires coarse and
reversed fine consistency. Timer-disabled booleans are derived from supplied
readback, not copied from the quiescence flags. Other ownership/serialization,
IRQ/callback, queue/calendar and route gates remain independent.

This accepts captured values only; it adds no live reads/writes or native setter
invocation. Readability/echo semantics, pending interrupts and snapshot stability
on hardware still need evidence. A model object and complete/stable flags do not
prove actual handover. Failed completion preserves the transfer. See the latest
section of `arbiter_timer_routing.md` for contract and tests. No flashing.

Final validation for this increment: full receiver host gate and both actual
normal/diagnostic IDF builds PASS. No new warnings observed. No live observation,
MMIO, native timer invocation or firmware flashing was performed.

### Timer command service orchestration — 2026-11-13

Added `c3_sched_timer_service_apply`, a task-side component service interface
with caller-supplied now/set/read functions and opaque context. These are our
function signatures, not recovered native prototypes. No native backend is
provided or installed. The command record is caller-preallocated, initially
zero, unique per actual timer owner; no heap/global storage is added.

Before set, fresh valid controller time, component ownership epoch and a current
validated bridge timer plan are required. Busy state prevents reentry through
service callbacks. Missing/unwritten time outputs fail before any set call.
After set, the adapter requires complete/stable raw readback matching target,
another fresh valid time sample, unchanged timer plan generation/revision/head/
geometry, and unchanged owner epoch. Only then does confirmed output advance.
A false setter result can represent a partial write and is therefore UNKNOWN,
not a clean refusal. Failed readback or changed post-write state likewise latches
uncertainty in both command and owner. No retry, rollback, owner restoration or
native fallback is performed. Future owner checks refuse the uncertain state.

REFUSED before set preserves output/owner under the serialized service contract;
workspace is not used. Driver callbacks and opaque context are trusted internal
code and must obey exclusive access/lifetime requirements. Software owner state,
readback flags and service confirmation do not establish real route handover,
pending-IRQ absence, readable register semantics or radio/sleep qualification.
Actual driver binding, native timer calls and controller/ISR integration remain
unfinished. Current bridge timer policy also retains its conservative active/
callback exclusions; this is not native multi-dispatch equivalence.

Focused strict-warning ASan/UBSan tests PASS for enable/disable, setter failure
with possible partial write, read failure, mirror mismatch, elapsed-to-due time,
calendar revision mutation, service reentry, unwritten time, stale epochs and
handover exclusion. Tests use a fake service only, never device registers.

Final validation: full receiver host gate PASS and both actual IDF builds PASS.
Configure emits SDK dependency warnings; the new source compiles. No native
backend, device timer operation or firmware flashing was used in these tests.

### Default-off native timer service binding — 2026-11-13

Added `c3_sched_timer_native_bind` behind `C3_CIS_RE_SCHED_NATIVE_TIMER=OFF`.
Enabled configuration requires C3, ECO3 minimum build revision, and the existing
read-only installed-route capture. Binding requires normal task context, a
separately established component owner epoch and a supplied readback service.
It verifies installed modules timer-setter target equals the SDK linker symbol;
set rechecks route/owner/context and target range before invoking that symbol.
A different installed setter is refused rather than bypassed by a direct ROM
body address. This intentionally narrow binding does not support unknown ECO
patch targets. It performs no route installation, handover or IRQ serialization.

The native setter call passes coarse/fine in a0/a1 with explicit RISC-V caller
register clobbers and ignores return registers. No native C function prototype
is guessed. Invocation returning true means only that the call returned: the
outer command service must still confirm readback and current state. The time
service uses existing evidence-backed `c3_bt_probe_time_read` register capture.
The read service is supplied by the future qualified owner; no timer-MMIO reader
is introduced because readable/echo semantics remain unqualified.

Corrected evidence: public linker thunk400014cc jumps to ROM body4002f2a2.
4002f2aa is an interior store, not a callable entry. No production code had used
that interior address. The synthetic route parser fixture now uses the real
public thunk. See `arbiter_timer_routing.md` for the exact correction.

The context is caller-preallocated and immutable while bound. Controller init,
exclusive serialization, actual native routes and ownership must be established
independently; the software epoch object does not prove them. No application
calls bind or apply with this backend, and no default configuration enables it.
Enabling compilation is not activation or hardware qualification. Unknown native
readback, sleep/IRQ integration and live global takeover remain unfinished.

Validation: full host gate PASS, default-OFF normal build and enabled native
binding diagnostic build PASS. Enabled-object GNU disassembly confirms explicit
moves into a0/a1 and relocation-based call to the SDK symbol. Then diagnostic
option restored OFF and rebuilt successfully; final normal rebuild PASS.
CMake cache confirms native timer binding OFF. No binding function or native
timer call was executed and nothing flashed. Artifacts remain outside Git.

### Separate read-only timer operand experiment — 2026-11-13

Added `c3_sched_timer_native_readback` behind the independent default-OFF
`C3_CIS_RE_SCHED_TIMER_MMIO_READBACK`. It can be compiled without enabling the
native setter backend, allowing observation before takeover. Requires C3 ECO3+,
route capture, normal task context, enabled controller and caller-owned DRAM
output. Caller must additionally establish controller-awake/exclusive-access
conditions; public enabled status and route capture do not prove those facts.
No application automatically calls it.

The probe samples raw6003100c, rwip_env+4,600310ec and600310f0 twice with RISC-V
I/O fences around observations, then uses the new pure pair-comparison helper.
Both samples must be complete and all four operands identical; otherwise output
is unchanged. There are no writes, interrupt clears, timer calls, loops/retries,
heap allocation or ISR logging. Software route inspection precedes MMIO access.
It is service-callback compatible but is NOT yet a qualified readback driver.

Hardware read/echo semantics for the timer operands remain UNKNOWN: addresses
and setter writes were recovered, not silicon read behavior. Fences/order and
equal samples cannot exclude ABA, pending interrupts or changes outside the
observed fields, and do not prove sleep safety or native ownership. Do not use
complete/stable samples as automatic handover authorization. This is a bounded
read-only experiment for later hardware validation, not a claim of live takeover.

Focused pair tests pass with strict warnings/ASan/UBSan for disagreement in each
operand, incomplete records, alias refusal and unchanged output. Disabled target
binding/readback tests and full receiver host gate pass. No hardware sampled.

Native binding now preflights its supplied readback before exposing the setter:
it requires internally consistent current enabled target/mirror operands, or
disabled enable-bit/mirror sentinel. A disabled/stub or failed reader cannot
produce a bound setter service. This does not validate hardware read semantics;
that still requires the independent read-only experiment. Enabled C3 source
compilation passes after this change; no native bind was executed.

Validation: full host gate PASS; focused ASan/UBSan pair tests PASS after checking
all four mismatch operands. Native timer+MMIO-ON actual IDF build PASS; enabled
object disassembly confirms four operand loads, fences and pair-helper call.
Latest binding preflight also compiles with actual diagnostic target flags in
an isolated enabled object. Both options restored OFF and diagnostic rebuild
PASS. No device was read/written or flashed; code execution on hardware remains
unqualified. Objects/logs stay under `/private/tmp/c3-mmio-*`, outside Git.

### Independent alarm core — 2026-11-14

Recovered alarm node/ordering/clamp/dispatch/clear contracts and implemented
`c3_sched_alarm` with fixed8-record pending/callback state. Native alarm scheduling
uses modules+2d4 HS timer, separate from HUS preparation timer at+2dc. Do not
reuse HUS mirror/readback/dispatch as a complete alarm backend. Privacy renewal
needs the alarm path. Exact evidence, limitations and original-object hash:
`alarm_scheduler.md`.

Core preserves distinct400/500 remaining-fine thresholds, modular coarse wrap,
newest-first ties, pop-before-callback, same-cookie successor with independent
identity, no implicit timer disable when clearing the last alarm, and explicit
empty-program sentinel. No native node/list writes, timer calls or callback
execution. Focused sanitizer tests PASS; hardware behavior is not qualified.

Final alarm increment validation: full receiver host gate PASS and both actual
normal/diagnostic IDF builds PASS. No flashing or new controller mutations.
Native callback/HS service execution remains inactive and unqualified.

### Planner registry and callback convention — 2026-11-14

Implemented fixed-storage planner prefix decode, append/extraction and RV32
clock-wrap phase update. The archive's set_hack is append-only; conflict
processing is separate. Added pure notification selection after independently
observed offset-request result3. Selected callback gets raw zero-extended tag+20
in a0, NOT a node pointer. Event/alarm callback invocation cannot be reused blindly.
No callbacks execute and no native planner fields/lists change.

Offset/interval search and actual conflict detection are not implemented by this
registry/selector. Both native and patched entry semantics and remaining gates
are documented in `planner_scheduler.md`, including original-object hash.

Validation for this planner increment: full host gate and both actual IDF builds
PASS, including strict-warning sanitizer registry/selector tests. No firmware
flash, native callback execution or live planner/scheduler routing changes.

### Consolidated engine and native staging — 2026-11-14

No flashing or live route activation. The reusable scheduler now has a unified
fixed-storage engine joining arbiter/event lifetimes, separate programmer leases,
callback dispatch, deferred retry, planner, slice state and independent HS/HUS
services. Added raw native arbiter/planner staging, complete IP-table clone
staging, whole-queue publication/pop observers, optional task-only callback and
HS timer bindings. All native execution options remain OFF by default.

CONFIRMED by host checks: retry aging is retained even on failed reinsertion;
original submission snapshots stay immutable while committed current timing is
used for dispatch. Sparse queue retirement is accepted only from exact full-image
observations. Foreign descriptors, stale coarse values and missing exclusive-scope
proof refuse. No raw queue word is treated as an inferred physical backing pointer.
Planner interval/offset/conflict search and slice arithmetic are implemented in
bounded component cores; their native publication remains separate work.

Validation: complete receiver host gate PASS (including sanitizer scheduler
suites); normal and diagnostic pinned ESP-IDF C3 builds PASS. Native callback,
HUS timer and HS timer sources also compile with actual target build flags and
their execution/MMIO options enabled in isolated objects. Build defaults were not
changed. No hardware execution, ISR/IRAM timing or global takeover is established.
The target build caught two misleading-indentation warnings in new engine timer
wrappers; these were fixed before both builds passed. A new retry dispatch test
initially used native remove mode1 (a deliberate non-active no-op); changing the
fixture to mode0 corrected the test rather than changing recovered semantics.

The full scheduler replacement is **not complete or active**. Native raw-entry
frontends, global/list/active-pointer publication, real callback/backing context
binding, multi-preparation/kick-delay ISR behavior, IRQ/IRAM/sleep/coexistence
handover and reset/reinstallation still need implementation/qualification.
Native planner hooks/conflict lifetime and slice restart/configuration effects
also remain. These are software integration gates, not demonstrated silicon
limitations. The existing player path has not been switched to the engine.

Details: [engine](reverse_engineering/scheduler_engine.md),
[retry](reverse_engineering/scheduler_retry_bridge.md),
[planner](reverse_engineering/planner_scheduler.md),
[raw planner adapter](reverse_engineering/planner_native_adapter.md),
[slice](reverse_engineering/slice_scheduler.md),
[route image](reverse_engineering/scheduler_route_image.md),
[programmer observations](reverse_engineering/programmer_observation.md),
[callback binding](reverse_engineering/native_callback_dispatch.md),
[HS binding](reverse_engineering/alarm_native_timer.md).

Next experiment/work: implement and verify the native start-ISR integration,
including the archive's kick-delay path, before publishing any replacement table.
Do not interpret complete host coverage of event-family labels as native LLD
callback qualification. No new device crash/assert was possible in this offline
batch; absence of a crash is not a live stability result.


### Successive preparation and skip reconciliation — 2026-11-14

Implemented component active supersession with preserved programmer leases,
separate exact non-head state6 skip retirement, and next-timer authorization while
an active callback has returned. This replaces the earlier single-active-prepare
restriction; it does not publish native pointers or execute a skip ISR. Original
archive hashes, exact branch evidence, test scope and remaining integration gates
are in [start_isr_skip.md](start_isr_skip.md). The IP+6d0 entry is the skip ISR;
the end wrapper's +8fc/+904/+900 chain is different and remains preserved.

### Deferred dispatch / active-work compatibility — 2026-11-14

ROM-backed correction: pending deferred work does not block next preparation or
HUS timer planning, and deferred callbacks can drain while a returned active
callback's programmer work remains held. Implemented in component bridge/engine;
initial-count bounded passes and distinct successor identity are retained. Actual
SW interrupt installation and native publication remain incomplete. Exact body
addresses, test boundaries and next native gates: [deferred_dispatch.md](deferred_dispatch.md).

### Pending work / timer rearm persistence — 2026-11-14

Implemented `c3_sched_dispatch`: bounded HS/HUS/SW dispatch, callback/timer-time
reposts, stale epoch rejection, persistent timer intents and bound-service
confirmation. Original RWIP ISR/handler request/ack paths were cross-checked in
pinned ROM. This provides serialized component composition only, not an installed
or interrupt-safe native handler. Actual native entry/ack/IRAM/context, kick path,
publication and handover remain. Details: [scheduler_dispatch.md](scheduler_dispatch.md).

### Native entry/mailbox boundary — 2026-11-14

Implemented default-OFF own C3 HS/HUS/SW entry thunks, DRAM pending mailbox,
short saved-MIE serialization and task-side failed-transfer retention. Enabled
actual-target object audit confirms a closed IRAM entry path without engine/RTOS/
heap/logging calls. No route publication/installation or device execution. The
entry is not yet connected to a bounded real-time dispatch owner; native state/
context/IRAM/handover/reset gates remain. Details:
[scheduler_native_entry.md](scheduler_native_entry.md).

### Core IRAM placement and automatic-workspace reduction — 2026-11-14

Added default-OFF placement attributes plus linked retained-root dependency audit.
Direct code placement is verified in actual C3 ELF/ROM; eight supplied pointer
sites remain unresolved. Fixed the largest observed automatic workspaces using
prevalidated calendar commit and preallocated live retry staging/results. Own
frames dropped commit928->128B and retry1184->144B, without increasing ISR stack.
No native execution/route change. Aggregate stack/context/data/timing and native
handover gates remain; see [scheduler_rt_placement.md](scheduler_rt_placement.md).

### ISR clock candidate / OSI critical dependencies — 2026-11-14

Implemented default-OFF native clock binding with explicit ISR/MIE, owner, route
and data checks. Followed ROM's two OSI critical calls into pinned SDK source and
same-image ELF fields; added expectation-manifest extraction. Direct placement
checks pass for reader and critical wrappers. Clock is not wired into an installed
native owner, and does not promote remaining task-only timer/callback bindings.
Hardware/lifetime/sleep/context/aggregate stack gates remain. Evidence and matrix:
[scheduler_rt_clock.md](scheduler_rt_clock.md).

### ISR timer candidates — 2026-11-14

Implemented separate default-OFF HS/HUS native setters and paired readbacks in
one fixed context with the prepared ISR clock. Seven service sites now have
concrete candidates; native callback/context and actual composite-owner wiring
remain incomplete. Host/build/direct-placement checks pass; no installation or
hardware execution. Next qualify callback/backing, then owner execution and
publication with awake/lifetime, aggregate stack, sleep/coex and reset gates.
Evidence: [scheduler_rt_timers.md](scheduler_rt_timers.md).

### Callback operand evidence matcher — 2026-11-14

Implemented pure copied-prefix target/argument checking for all four recovered
callback domains. This does not establish live key/source lifetime, awake state,
backing ownership or actual entry context; those remain required before native
callback dispatch can be installed. See native_callback_dispatch.md.

### Engine callback ownership verification — 2026-11-14

Implemented a read-only engine-side ownership/operand verifier for START, CANCEL
and ALARM, including exact retained identities, current effective geometry,
callback lifecycle and independent HS/HUS epochs. Planner refuses explicitly.
This is not native backing/awake/lifetime authentication or an ISR execution
binding. Next implement producer-specific backing verification and actual native
entry/context composition; retain independent queue publication/retirement gates.

### ACL source/programmer binding and stale geometry — 2026-11-14

Implemented read-only agreement checks for copied ACL source and software/hardware
programmer operands, reusing existing tracked identity snapshots. Fixed the engine
callback verifier's missing comparison of copied geometry to committed current
geometry. Original ROM/archive confirm free-before-table-clear ordering: a table
pointer is not lifetime proof. No native invocation or route switch. Next protected
native capture/entry composition and independent backing/publication receipts.
Evidence: [scheduler_acl_source.md](scheduler_acl_source.md).

### Composed ACL callback/publication checks and lifecycle hooks — 2026-11-14

Engine/source predicates now compose with an explicit ACL-family requirement.
Exact publication observation chooses the corresponding hardware slot from the
software-queue transition. Existing default-OFF epoch observation now brackets
constructor and cleanup through linker-visible routes; compiled initial/reset
bindings are checked. These do not provide native lifetime locks or install a
scheduler owner. Actual protected capture/entry, backing/ISR execution and native
publication/handover remain. Evidence: scheduler_callback_composition.md.

### Native ACL capture candidate — 2026-11-14

Implemented actual default-OFF ISR read/copy logic with fixed storage, native
route/mapping checks, double sampling and current engine/source verification.
Separated allocation/cleanup epoch from broad frame/arbiter invalidation. Pure
decoder, default-OFF behavior, lifecycle and host/target placement gates pass;
enabled read path is not hardware-executed or installed. Next ISR callback
driver, bounded entry dispatch, post-start kick/skip and exact publication/
retirement, followed by other producer bindings and reset/sleep/coex handover.
Evidence: [scheduler_acl_capture.md](scheduler_acl_capture.md).

### ISR mailbox delivery and persistent post-start completion — 2026-11-14

Implemented serialized mailbox-to-dispatcher handoff plus a separate default-OFF
ISR/MIE-clear delivery adapter. Fixed the missing persistent post-start barrier:
STARTED ends the pass, retains later work and blocks callbacks/timers until exact
serial completion after independently qualified native kick/skip work. Radio
leases remain independent. Host/target/placement tests pass; no live entry or
callback execution. Next native driver, execution point and actual kick/skip,
followed by publication/backing/handover gates. Evidence: scheduler_entry_delivery.md.

### Native kick getter / skip normalization — 2026-11-15

Implemented default-OFF native ISR zero-flag completion; nonzero remains pending
without native mutation. Fixed two-to-one native skip producer normalization in
observer/lease matching. Host, enabled/default builds and direct placement pass;
no hardware execution. Recovered callback-driven reinsertion before old queue
retirement, exposing the missing frame-callback successor scope. Implement that
and per-retirement capture before invoking nonzero native skip handling. Evidence:
scheduler_kick_service.md and scheduler_frame_successor.md.

## Completion-scope update — 2026-11-15

Programmer-completion same-cookie successor scope is implemented and host-tested.
The old programmer/backing lease remains held until a separate retirement receipt;
one successor is allowed only after arbiter removal. Native callback invocation,
per-retirement skip capture and global scheduler installation remain pending.
Normal, diagnostic and opt-in retained builds pass; frame begin/end direct IRAM
closure passes (33 ELF functions, pinned ROM memset). No firmware was flashed.
See [current status](../status.md) for qualification limits.

## Completion driver update — 2026-11-15

Capture/scope/invoke/capture/close is implemented with preallocated command state.
Default-OFF `C3_CIS_RE_SCHED_RT_FRAME` adds the distinct a0/a1/a2 ISR adapter;
RT clock/placement and a separately qualified native verifier are mandatory.
Completion claims persist through callback return and clear only at exact native
retirement. No native capture/skip interception, hook or global handover is
installed. Host/sanitizer gates and three builds pass; direct IRAM placement
passes with five unresolved indirect sites, so complete ISR qualification is
still pending. See [driver contract](scheduler_frame_driver.md). Nothing flashed.

## Programmer capture / retirement update — 2026-11-15

`C3_CIS_RE_SCHED_PROGRAM_CAPTURE` adds default-OFF read-only, double-sampled
software/hardware queue capture. Requires C3 RT clock/placement and independently
qualified source/awake/exclusion verifier; installs no route. Frame commands now
remain pending until `c3_sched_frame_retire` verifies an exact per-entry pop/skip
receipt for the original completion ticket and held backing. No aggregate scan
receipt, callback return or elapsed time permits reuse. Native interception and
runtime verifier wiring remain pending. Focused sanitizers, full host gate and
normal/diagnostic/enabled builds pass; direct placement passes with unresolved
verifier/ISR qualification. No native queue writes or flashing. See
[capture/retirement contract](scheduler_program_capture.md).

## Removal entry integration — 2026-11-15

Disabled IP+6b8 native removal entry and publication/HUS rearm service are now
implemented, including final-head timer disable and retained physical leases.
Task-excluded clock/timer services are separately opt-in. This does not close
insertion/conflict/retry adapters, native lifecycle hooks or atomic takeover.
See [evidence and validation](scheduler_remove_entry.md).

## Insertion/conflict/retry follow-up — 2026-11-15

Implemented disabled ROM-profile insertion/conflict entries and publication,
coarse-writeback-on-refusal, head timer, bounded retry and SW request sequence.
Start/alarm/frame callback retry is tested with retained physical leases. No
source provider or global route installation is supplied. Remaining planner/
alarm/init/cancellation/preparation routes and reset/wake/takeover still apply.
See [evidence and validation](scheduler_insert_entry.md).
