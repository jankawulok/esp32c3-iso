# Preparation timer routing, sleep coupling and integrated dispatch

2026-10-30. Read-only original rev3 ROM disassembly plus fresh archive-member
relocations. IDF pin: `fff9895c82d744c7237be8847347bdd1b07c6643`.
This is static evidence, not a silicon execution result. REA MCP is available,
but its Ghidra provider still rejects the original RISC-V soft-float ABI. No
ELF flags were altered and no REA decompilation result is claimed.

## Artifact identity

- ROM SHA256: `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
- Fresh `ip_funcs.o`: `35bf1397b345490752f4417a38e86588f28ca6f8ae1fc6dfe072fac8afc0848f`.
- Fresh `modules_funcs.o`: `58b4631223944cbc217d163328ca93674e4c9c7cff50a2928359d85f1b2eb24a`.
- Fresh `rwip.o`: `5c1af9916c581472fd55ddbf96193d91cc5a0c6a87283062a5b3db453c83043b`.

Objects were extracted without changes from the pinned C3 `libbtdm_app.a`.
Generated objects/disassembly stay in /tmp. No native C declaration or layout is
introduced by these observations. Addresses below refer to this ROM, not H4.

## CONFIRMED instruction-level paths

| Site | Observed operation |
|---|---|
|`4002f2aa` inside timer setter (entry4002f2a2)|stores input coarse a0 to `rwip_env+4`, before sentinel check|
|`4002f2be`|coarse `ffffffff` selects disable branch|
|`4002f2c2..30c`|checks fine <=624 and coarse upper bits zero; assertion paths otherwise|
|`4002f312..34c`|writes coarse to `600310ec`, then `624-fine` to `600310f0`|
|`4002f350..372`|writes mask800 to `60031018`, optional `6003138c`, sets mask800 in `6003100c`|
|`4002f380..39c` disable|clears mask800 in `6003100c`; optional mask800 write to `6003138c`|
|`4002eade..af0` HUS handler|sets `rwip_env+4=ffffffff` and clears mask800 in `6003100c`|
|`4002eaf6..eb12`|optional mask800 write to `6003138c`, tail-call IP table+6a8|
|`4002ebdc..ec06` SW handler|clears mask1000 in `6003100c`, optional mask1000 write to `6003138c`, tail-call IP table+6bc|
|`4002efe8..f014` sleep|reads `rwip_env+4`; if not sentinel, constrains candidate sleep interval using wrapped coarse difference|

The optional mirror operations test `sdk_cfg_priv_opts+45` (hex offset).
Hardware register names and the option's public meaning remain UNKNOWN; the
operations/masks are confirmed without assigning speculative register names.
The sleep function also examines `rwip_env+0/+8`, prevent-sleep state at+16(hex),
platform callbacks and RF sleep entry. Those transitive contracts are not fully
recovered here.

Relocations independently resolve:

| Table | Offset | Target |
|---|---|---|
|IP|6a8|r_sch_arb_event_start_isr|
|IP|6b4|r_sch_arb_prog_timer|
|IP|6bc|r_sch_arb_sw_isr|
|modules|2dc|r_rwip_timer_hus_set|
|modules|138|r_ke_sleep_check|
|modules|2a0|r_rwip_half_slot_2_lpcycles|
|modules|2b4|r_rwip_prevent_sleep_set|

These are initializer relocations, not observations of installed runtime function
pointers. ECO patches/startup can replace targets. Direct ROM branches and
consumers of native list fields still require routing coverage before takeover.

## Consequence for implementation

LIKELY: retaining the existing timer setter/handler services is a smaller
compatibility surface than writing timer registers directly. The confirmed sleep
reader makes `rwip_env+4` part of timer ownership: programming only MMIO would
leave sleep decisions based on stale native state. This does not establish a safe
patch point, timer-set ABI for arbitrary callers, atomic handover, wake correctness
or H4 equivalence. No live writes or overrides were added.

The offline dispatcher now combines previously separate calendar primitives:

1. Validate and classify one time sample.
2. Refuse another start while a live event/cancellation pass owns state.
3. Transfer at most one late head to retained cancellation storage.
4. If another head is late, report DOUBLE_LATE and preserve the original calendar.
5. Otherwise take one DUE event or return WAIT/IDLE, expose next timer intent and
   whether cancellation work remains.
6. Require exact publication and independent arbiter/programmer retirement before
   another start. No callbacks or hardware timer calls are made by the model.

This transactional fault behavior is intentionally safer than emulating the
native partially-mutated assertion path. It is not claimed as byte-for-byte
native ISR equivalence. One-live-event serialization remains narrower than the
native multiple-preparation loop and is an explicit takeover blocker.

## Validation and resource limits

ASan/UBSan: 4,000 synthetic seven-opportunity rounds (two channels x three copies
plus ACL-shaped entry), 24,000 starts and 4,000 canceled redundant opportunities.
Tests cross clock wrap, alternate independent retirement order, reject stale
receipts, exercise late->DUE, late->empty, double-late, queue exhaustion, revision
exhaustion, invalid time and output aliasing. These tests prove model lifecycle
invariants; the geometry is synthetic and proves no on-air throughput or QoS.

Standalone pinned C3 GCC15.2 `-Os -march=rv32imc -mabi=ilp32 -fstack-usage` reports
896bytes for `c3_iso_shadow_step` itself. This excludes called frames, compiler
runtime helpers, task caller and interrupt preemption; it is not a measured task
stack bound or WCET. Shadow code remains task/offline-only. Fixed capacity is8;
no heap use or model calls were added to ISR paths.

## Native RX log replay

With receipt replay enabled, the existing normal-task drain emits identity,
timing, removal and four queue-stage rows, all tagged with attempt. There is no
new callback logging. Save a single boot's log and run:

```sh
python3 tools/replay_arbiter_rx.py /tmp/c3-rx.log --provenance native-capture
```

Use `--provenance synthetic` for fixtures. Labels supplied by the analyst are not
authentication. The tool compiles the actual C adapter, prints recomputed and
reported classifications, and returns0 for all MATCH,1 for any MISMATCH,2 for
incomplete/unsupported without mismatch. Malformed/duplicate records are refused;
missing stage rows stay incomplete. It never opens serial or writes a device.
Only single-job otherwise-empty queue receipts are supported. Foreign active
ownership/multiple jobs remain unsupported, not falsely declared hardware errors.

Next: bounded C3 diagnostic, raw receipt completeness and callback-cost checks,
then complete native insertion/victim-transfer evidence and installed timer
routing. Continuous stereo+ACL quality and full timer/sleep/coexistence handover
are still unqualified; native global scheduler remains the owner.

## Local Mac hardware receipt — 2026-10-30

CONFIRMED bounded run on C3 v0.4, BT MAC3c:84:27:af:3d:ea. Debian is reachable
only over VPN and is not a local RF peer; Mac CoreBluetooth/installed Bleak3.0.2
provided ACL. nRF firmware was not changed. The diagnostic remains a native
scheduler caller; the offline dispatch step is not installed as global owner.

A 25-second Mac connection retained ACL until explicit client disconnect,
re-advertised afterward, and produced one complete RX receipt: mask31,
classification2MATCH, publication/EOF/retirement true, fault0; exact ownership
release/restoration both1. Task-side offline actual-C replay independently
returned MATCH. This was a source-free RX window, not payload/audio reception.
No observed controller assert, watchdog or unexpected reset during that capture.
No-op replay returns INCOMPLETE for kind2RX intentionally; the separate RX
adapter supplies the meaningful classification.

Raw observation: object3fc9d76c, expected/published/popped callback4038697e and
token00531101; queue14/14/0/0 ->14/15/1/1 ->14/15/1/1 ->15/15/0/0
(consumer/producer/count/valid). Active identity clears from own object to0;
remove result0. Anchor1531602HUS; post-push sample2447,398HUS; prog_delay3.
The sampled callback is46HUS (23us) later than anchor minus3coarse ticks.
This is whole callback/publication elapsed positioning, not recorder overhead/WCET.

That image SHA256 was
`8f02e7d71c805da21bc99531913207a5bef747c8f2d3ad3af6ed7ceb4551dbee`.
Capture SHA256:
`8cb1003f493570b866d957056cd324f6da25f2e731822a629b44cbcb8274604d`.
Logs remain outside Git.

### Admission finding and diagnostic correction

The initial12.5ms Mac connection produced no native event: the diagnostic
preflight modeled seven opportunities although non-repeating RX `noop_try`
sets planned=1 and submits only slot0. Another run at15ms admitted the one event.
An experimental public GAP30ms request was rejected (raw status554); it did not
establish a30ms interval. A repeat at12.5ms remained connected12seconds but again
admitted nothing. This is conservative false exclusion, not evidence of a radio
failure. The interval-request experiment was removed from source.

The sampler now loads exactly one request only for receipt replay + RX +
non-repeating mode, matching actual native workload. Other diagnostics retain
seven requests, BIS retains its existing single-source behavior. No admission
lead, reservation, ownership or retirement guard is reduced by this correction.
The live result of this corrected image is recorded separately below.

A separate diagnostic abort limitation was observed in the first no-admission
run: constructor lease remained held because no batch ever retired; after client
disconnect, advertising recreation failed with raw status519/capacity. No lease
was force-released. The successful event run restored/released its lease and
re-advertised normally. Safe unstarted-disconnect cleanup remains a separate
lifecycle TODO; the diagnostic is not a production reconnect service.

### Corrected one-request diagnostic result

CONFIRMED one bounded run with initial ACL interval10units=12.5ms, unchanged
public interval behavior. Single slot0 was planned/called/accepted/retired; fault0,
RX publication/EOF/retirement true, one deadline and one stop request. Raw capture
mask31 and independent actual-C replay both return MATCH. Queue slot5 progressed
5/5/0/0 ->5/6/1/1 ->5/6/1/1 ->6/6/0/0; exact callback/token matched, active
removed to0, remove result0. Lease release/restoration both1. Mac client confirmed
connection still live after12seconds, explicitly disconnected, and the C3
successfully restarted connectable advertising. No observed assert, watchdog,
unexpected reset or HCI corruption in this bounded capture. Serial reader closed.

Corrected image SHA256:
`9ad2cc531052acbf1785e87513d918e8e4127a5e5c8d4f8a9c809cfaa93d0f78`.
Capture SHA256:
`0b9078b5a8bcec23169a07177d8830f70e025e718275c941c1071e1a1ced56c0`.
Diagnostic and normal playback builds PASS after the correction. The installed
image is silent and remains diagnostic; no normal-firmware restoration was done.
Native scheduler remains the owner; no real BIS payload, multi-event dispatch,
insertion/victim-policy comparison or sleep handover was exercised. Recorder
perturbation is still unmeasured. This closes the first complete native RX
lifecycle comparison, not continuous two-BIS+ACL quality or global takeover.

## Compact combined dispatch replay — 2026-10-30

CONFIRMED source and host tests: dispatch step now prevalidates all fallible
operations before applying bounded list/state changes, avoiding a full temporary
calendar copy. No callbacks occur during the transaction. Pinned C3 compiler
reports144bytes local frame instead of896 at-Os;144also at-Og/-fno-shrink-wrap.
These are local frames, not complete task-stack/WCET bounds. 40,000 differential
transactions against the prior copy/commit composition preserve live-state and
result behavior, including wrap, late/double-late, capacity/revision exhaustion,
invalid time and busy ownership. Unused array tails are not semantic state.
Existing24,000starts/4,000cancellations and full host gate PASS under sanitizers.

Both no-op and RX receipt adapters now use the combined dispatch step rather
than calling prepare_take alone. This is task-only shadow integration, never a
native ISR dispatch override. Native timer/programmer/list ownership is unchanged.
Normal capture-OFF and diagnostic capture-ON C3 builds PASS.

CONFIRMED bounded hardware: corrected single-request diagnostic repeated with
complete RX receipt MATCH and clean restoration. Then the combined-step image
was flashed and independently replayed MATCH: one event accepted/retired,
mask31, fault0, release/restored1. Local Mac ACL was15ms with zero latency;
client confirmed still connected after12s, explicitly disconnected, and C3
re-advertised. Logger minimum free stack760bytes, sampler840bytes, matching the
previous diagnostic measurements. No observed assert/watchdog/unexpected reset.
This measures one bounded task/RX lifecycle, not production stack headroom,
radio payload reception or continuous two-BIS+ACL scheduling.

Installed image SHA256:
`5f5188e4d26b2022ef261af6f67d71f61b790b7d4f62c64664454041419b057e`.
Capture SHA256:
`35f57405046a8d39fca4b82fabdad360e7730685a3f00f7ed47a55321ef70289`.
Raw logs/build artifacts remain outside Git. Serial and Mac ACL are closed;
installed firmware remains the silent diagnostic. Debian remains remote, not RF.

Unstarted-disconnect analysis: backing restoration validates a fresh original
ACL binding (`c3_coex_backing_stage`), including its LLD environment pointer and
manager shape. `c3_activity_guard_abort_acl_unstarted` also requires fresh radio
readiness. After ACL identity disappears, those guards intentionally refuse.
Removing them or clearing the lease would not prove backing quiescence. No
cleanup guard was weakened. This remains a SOFTWARE lifecycle gap requiring a
verified pre-disconnect teardown or separately proven post-disconnect restoration
contract; it is not evidence of a hardware limitation. No new cleanup path was
implemented in this increment.

## Timer readback adapter — 2026-11-13

Added `c3_sched_timer_readback` for caller-supplied complete/stable observations
of rwip_env+4 and raw6003100c/ec/f0 values. It performs no MMIO or native memory
reads. Disabled expectation requires mask800 clear and the sleep coarse sentinel
ffffffff; stale coarse/fine register contents are deliberately ignored. Enabled
expectation requires mask800 set, matching sleep coarse and raw coarse, and
fine_raw=624-fine for a valid28-bit coarse/fine0..624 target.

This is strict expected-value comparison against the statically recovered setter
operations, not proof that these registers have stable/readable echo semantics
on silicon. Live read semantics, IRQ pending state and temporal races remain
UNKNOWN. Complete/stable fields must come from independently justified capture;
they cannot authenticate themselves or establish serialization/ownership.

New transfer begin/complete wrappers derive the timer-disabled requirements from
this raw comparison instead of trusting the caller's two timer-disabled booleans.
All other quiescence requirements, exact tickets/epochs and separate route
verification remain enforced by the existing owner protocol. A mismatch during
completion retains the transferring state rather than restoring or claiming an
owner. No setter call, sleep write, timer disable, route installation or callback
is introduced. The original abstract protocol remains available for its existing
model callers; this does not establish a native handover implementation.

Focused strict-warning ASan/UBSan test PASS for1250fine/wrap target pairs,
reversed-fine mismatch, hardware/sleep disagreement, disabled stale targets,
incomplete/unstable samples, contradictory caller booleans, failed route readback,
IRQ-quiescence refusal and successful model transfer. No hardware sampled.

## Setter entry correction — 2026-11-13

CONFIRMED original ROM function header is4002f2a2;4002f2aa is the first store to
rwip_env+4, eight bytes into that function, NOT a callable entry. Public SDK
`r_rwip_timer_hus_set` resolves to thunk400014cc in esp32c3.rom.bt_funcs.ld;
original ROM400014cc is a direct jump to4002f2a2. Corrected the earlier table's
ambiguous entry label and the synthetic route-comparison fixture. No production
code used4002f2aa as a call target. Use the SDK linker symbol/verified installed
route, never the interior evidence instruction address, for any native invocation.
