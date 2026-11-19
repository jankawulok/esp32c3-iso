# Raw slice entry adapter — 2026-11-15

CONFIRMED source: pinned C3 ECO3 ROM instruction ranges and table relocations
listed in [slice reconstruction](slice_scheduler.md). Read-only Ghidra output
corroborates them. It does not supply trustworthy prototypes for every function:
periodic remove's apparent extra parameters come from its invalid-type assert
branch, not supported normal inputs.

`c3_sched_slice_entry_apply` translates captured RV32 a0..a3 register values into
the existing slice core for these seven entries:

| IP offset | Operation | Used normal inputs |
|---|---|---|
|714|background add|a0 ID|
|718|background remove|a0 ID|
|71c|compute|none|
|720|foreground add|a0 type2, a1 raw deadline|
|724|foreground remove|a0 type2|
|72c|periodic add|a0 type3/4, a1 backed row, a2 raw period, low16(a3) duration|
|730|periodic remove|a0 type3/4, a1 backed row|

Raw register values must fit RV32 before any narrowing. Unsupported full-width
IDs/types/rows refuse without model/output mutation:258 is not accepted as type2,
259 as type3 or256 as row0. Periodic duration intentionally truncates to16bits,
matching ROM400313a0 `sh a3,16(a0)`. Remove preserves duration and opaque row data.
All seven supported native entries have no established return-value contract;
adapter boolean success is NOT an invented native a0 result.

Receipt records generation, before/after revisions, exact route offset and
whether state changed. Compute does not increment revision. Foreground remove
retains the explicit scan-restart intent corresponding to IP+42c. A future
native wrapper must publish auxiliary state and service that intent under a
qualified route/context before returning. The adapter does not call scanner
restart or guess its ABI.

This adapter consumes caller-owned snapshots; it dereferences no captured raw
address, installs no route, changes no native global and invokes no callback.
Caller serialization/lifetime remain required. Source code and tests are plain C,
fixed storage, allocation-free and log-free on the execution path. Native INIT
is deliberately excluded: parameter lookup and controller reset/wake handling
belong in a separately qualified lifecycle transaction.

Focused strict-warning ASan/UBSan tests pass: seven operations, eight background
IDs, ten backed periodic rows, duration truncation/preservation, scan restart,
unsupported raw widths/types/indices, exhausted revision, alias and atomic
refusal. Full host and target-build results are recorded in status/validation.
No firmware flashing or native execution.

Remaining: live register-entry thunks, publication/restart composition, task/ISR
serialization and full route installation. Seven raw codecs are not seven
installed native routes and do not increase the claimed live coverage mask.

## Scan-restart ABI follow-up

CONFIRMED by the full normal body in original ROM40026d00..6db0 and archive
`.text.r_lld_scan_restart`: no incoming argument register is consumed. a0 is
initialized to12 before the empty-environment branch and set to0 after walking
two scan slots. The normal installed target therefore has a no-input machine
contract and returns12 when the scan environment is absent,0 otherwise. This is
not a declaration that both statuses are suitable for every caller.

The routine is not just a notification: for eligible slots it obtains native
time through IP+264, removes the scan node through IP+6b8(a0=node,a1=0), writes its
coarse anchor at+4, and reinserts through IP+6b0. It filters nonzero byte+60,
byte+62==1 and modular remaining time outside(60,0x08000000]. Thus calling it
requires working arbiter remove/insert interception and producer lifetime proof.
A no-input ABI alone does not make the restart route safe for installation.
No live call was made. This dependency is preserved for the eventual wrapper.

Target validation: normal player and enabled retained-symbol builds PASS. The
linked adapter closure reaches12 ELF functions, has no indirect sites and passes
direct IRAM placement. This does not qualify caller context, data residency,
aggregate ISR stack, timing or native route installation.

Full receiver host gate: PASS, including the new slice-entry suite. Radio untested.

## Native entry/publication service — 2026-11-15

Implemented `c3_sched_slice_service` and default-OFF
`C3_CIS_RE_SCHED_SLICE_ENTRY_NATIVE` wrappers for all seven listed entries.
The service stages the model operation before any driver call. Invalid raw inputs
invoke no driver and leave the model intact. It then verifies the source context,
publishes/read-backs current state, commits the staged slice, publishes/read-backs
its result and, for foreground removal, performs qualified scan restart followed
by another publication. Nested entry, generation/state drift, failed publication
or failed restart latches uncertainty. Committed state is never rolled back.
Comparisons cover fields explicitly, avoiding C padding-byte assumptions.

Native bindings require preallocated disjoint DRAM engine, clock, arbiter and
auxiliary publication state/drivers. Driver code and the independent context
verifier must be IRAM/ROM with qualified resident transitive data. Both component
timer owner epochs and full producer/route/reset/awake ownership are external
prerequisites. Scan restart verifies live IP+42c against the exact linked native
symbol before/after its recovered no-input call; only observed statuses0/12 are
accepted. Its arbiter remove/insert dependencies still require installed adapters.
Native failure now stops with a resident trap; a validated owner first faults
the engine and both timer owners. Invalid/unbound entries no longer silently
return to their controller caller. Successful entries retain saved-MIE behavior. There is no unbind,
forced reuse, route installer, native INIT replacement or automatic activation.
Task-only discovery/binding merely returns ordinary thunk addresses.

By default execution remains ISR/MIE=0. Every thunk saves/clears/restores MIE,
including callers which already entered with interrupts disabled. An additional
explicit `allow_task_excluded` policy, compiled only with default-OFF
`C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY`, permits separately qualified task callers.
Both native publication drivers must also explicitly opt into this policy; it
is not inherited from the slice binding or enabled in the player. Unsupported
context or unconfirmed state fails closed. All verifier/driver work must remain
bounded and nonblocking inside the excluded region.

See [excluded task gate](scheduler_rt_clock.md#excluded-task-entry-gate--2026-11-15)
for source/ELF evidence and qualifications. This does not convert the ISR-only
clock reader, callback executor or timer services into task-compatible APIs.

Validation: focused strict-warning ASan/UBSan tests cover all seven service
operations; publication-before/after order; restart only when requested;
pre/post-commit failures; restart/post-restart failure; reentry; revision drift;
stale generation; counter exhaustion; and native-OFF output/state preservation.
The full receiver host gate and normal/diagnostic/enabled C3 builds pass.
Selected native service closure reaches92 ELF functions (15976 function bytes),
passes direct IRAM/ROM placement, and leaves16 indirect sites unresolved. These
are selected graph figures, not complete scheduler coverage or RAM consumption.
Measured RV32 static frames: entry runner48bytes, service32, guard32, restart16,
excluded-clock gate16. These are per-function measurements, not aggregate ISR
stack bounds including native routines or indirect services.

Remaining: actual full-route takeover/restore, independently qualified providers,
remaining arbiter/alarm/planner APIs, native reset/wake handling, and hardware
context/timing validation. No native route was installed and nothing was flashed.

Final retained ELF SHA256: `b3894dc377e4131ab661739ac8a440215372acc42db977e721c78a4cdf839f21`. Closure roots include all seven native entries and their publication/restart/gate services.
