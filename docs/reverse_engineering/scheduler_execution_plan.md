# ESP32-C3 scheduler replacement plan

The first milestone is a real takeover in `examples/scheduler_baseline`. The
host engine and handoff tests pass. The C3 has executed single HS/HUS probes,
an identical table swap and a changed-route callback. The latest isolated
stereo split capture retired 5,006 entries with 800 µs minimum submission lead.
The application installer, lifecycle provider and mixed ACL/BIS ownership are
still open. [Historical plan and evidence](scheduler_replacement_plan.md)

## First takeover

- Wire the existing handoff, service bootstrap and runtime before NimBLE host
  startup, with modem sleep off and no radio workload. Prove awake state,
  continuous producer exclusion, both disabled timer compares and sleep
  mirrors, empty programmer state and callback retirement across the switch.
- Preserve and qualify `IP+0x860` (`0x40001ce0`, `r_sch_arb_insert_hook`). An
  earlier static note misread GNU RISC-V objdump's `lw t1, 860(a5)` in
  `r_lld_con_frm_cbk` (`0x4001b608`/`0x4001b612`) as hex `+0x860`; objdump
  prints 12-bit signed immediates in decimal, so `+860` decimal is actually
  `IP+0x35c` (`r_lld_con_frm_isr` = `0x400010d0`). Full ROM and linked-app
  disassembly scans confirm zero ROM loads of `IP+0x860`, and the startup table
  snapshot points `IP+0x860` to `0x40001ce0` (four zero bytes). Preserve the
  slot byte-for-byte, verify the live pointer and bundle word stay unchanged
  before store/activation, validate all table words, and keep any canonical
  nonzero profile separate. Live no-radio takeover now qualifies this preserved
  slot for bounded startup operation; live ACL status-0/status-1 frame dispatch
  remains tracked separately against `r_lld_con_frm_cbk` (`IP+0x35c`).
- Use the installed routes for one HS alarm and two HUS no-radio jobs, including
  cancellation and rearm. Require exact callback counts, no programmer entries,
  both timers disabled on exit and full stock table/timer-owner restoration
  before native shutdown. Record the first refused preflight predicate. Retain
  ownership and stop if a store or activation has an uncertain outcome.

## Connect real producers

- Replace the advertising forwarding probe with component admission and
  dispatch. Require real programmer publication and retirement. Then exercise
  ACL connect, reads/writes, parameter update, disconnect and reconnect. Check
  direct insert, push, END and SKIP paths against the same owner. Record native
  node and allocation epoch, callback, token, slot, activity and exact pop.
- Bind the ordered ACL-preserving map `{2,3,8,4,5,6,7}` to the live ACL handle
  and generation. Qualify one BIS job and then both BISes plus BIG control.
  Count ACL and BIS retirements positively. Hold backing until exact retirement
  and test stale callbacks and disconnect between publication and restore.
- Plan current/next intervals in software and submit incrementally. Measure
  logical events, native queue entries and backing-record high-water marks
  separately. Size the eight-record engine pool from observed overlap with ACL
  and PA. Preserve native queue occupancy guards.

## Tighten timing and release

Trace prepare deadline, push, RF window, completion and pop on one clock.
Measure both sides of the 500 µs ACL clearance baseline. Track programmer
lead separately and change one guard or copy rule at a time. Preserve ACL
control and supervision, allocate a fair first opportunity to each BIS,
recover within the SDU deadline and cancel redundant unpublished copies.
Keep native ACL duration until measured evidence supports a change.

Run encoded stereo with real GATT at 300 ms ACL, then sweep relative phase at
50 ms. Require at most 5% steady-state loss per BIS during bring-up and zero
unexpected disconnects, ownership faults or unretired jobs. Compare the same
source and traffic under stock and replacement and demonstrate a recovered
opportunity or smaller reservation with equivalent delivery. Report scheduler
omissions, RF misses and SDU/PCM drops separately.

Qualify scan, initiate, PA, advertising, ACL, reset, sleep/wake and coexistence
under one scheduler owner before enabling the corresponding mode. Continue
with the [receiver release plan](../le_audio_receiver_plan.md).

## First hardware receipt

ESP-IDF v6.1, C3 v0.4. The standalone baseline built and the app-only flash
verified. Two pre-host samples agreed on insert 0x40001500 and the zero bytes
at hook 0x40001ce0, with both timers disabled, empty roots and programmer
queue, and no observed BLE IRQs. The new receipt reported
`rom_insert=1 rom_zero_hook=1 idle_pair=1`. This is a read-only startup
profile witness. Continuous exclusion, reachable hook callers, and actual
installation remain open. The board runs the silent baseline.

The direct-transfer audit now checks 0x40001ce0 even without a symbol annotation.
For baseline ELF SHA-256
`82ec0d03c1021865d367daee88b3dbcfd749a3e499776f3b18c810ea2cb4ae78`
and the pinned rev3 ROM ELF, it found zero application scheduler transfers,
39 ROM scheduler transfers, and zero direct hook transfers in either image.
This leaves indirect table dispatch open. The pinned `nimble_port_init()`
enables the controller before `esp_nimble_init()` returns, so the pre-host
boundary still requires a controller-side producer and IRQ exclusion proof.

### Controller interrupt routing

ESP-IDF v6.1 and C3 v0.4. Read-only interrupt-matrix probe built and flashed
successfully. Across controller startup, CPU interrupt enable changed from
0x0f0000bc to 0x0f0001bc and RWBLE IRQ mapped from input 0 to newly enabled
input 8. RWBLE NMI and BT baseband NMI both read input 0 before and after.
The two pre-host idle and ROM profile witnesses still passed. Input 8 is
the observed BLE route for this build. Its mapping and mask must be checked
again inside the takeover exclusion window. The samples do not qualify the
complete producer freeze or indirect hook reachability.

### Masked identical-table publication

ESP-IDF v6.1, C3 v0.4. With `C3_SAMPLE_SCHED_TABLE_SWAP=ON`, the
standalone example verified BLE input 8, masked it using the SDK CPU
interrupt helper, checked its mapping, mask and source status with the
identical table published, then verified stock table and interrupt-mask
restoration before restoring MIE. App-only flash verified and the boot
reported `identical table swap verified=1 restored_idle=1`.
This qualifies the measured publication window with identical routes.
The diagnostic did not bind replacement services or transfer HS/HUS ownership.

### Changed-route dispatch under the interrupt mask

ESP-IDF v6.1, C3 v0.4. With the changed-route and identical-table diagnostics
enabled, stock ROM planner dispatch reached the replacement IP+0x6ec handler
once while BLE input 8 remained masked. After correcting the probe's a0
register lifetime across the mask verifier, the rebuilt and flash-verified
image reported `verified=1 calls=1 args_ok=1 restored_idle=1`.
The test uses an explicit no-radio planner call before host startup.

### Combined timer and advertising regression

ESP-IDF v6.1, C3 v0.4, app SHA-256
`b6459c6d1a844188a8a16cd5170cee7928d763cdfd40c3dd1d2efaa909475ab3`.
One flash-verified boot passed the masked table swap and ROM dispatch,
one HS alarm at the exact requested coarse tick, two HUS preparations
each observed +7 HUS (3.5 µs) at callback entry, and verified restoration
after each probe. Subsequent bounded advertising completed via the
stock forwarding path, matched all six admission replays, and restored
an empty programmer queue (producer/consumer/count 5/5/0). No fault
was observed during the capture. The board runs this diagnostic.
The timer probes are sequential and retain stock interrupt handling.
Joint timer ownership and producer exclusion throughout installation
remain the first takeover gate.

### Both timer routes installed together

With HS and HUS probe options enabled, the HUS diagnostic now publishes
one table containing both timer callback replacements. It verifies both
timers disabled before publication, arms both before reenabling interrupts
on the first iteration, checks both disabled on exit, and restores the
full stock table before bounded advertising. The existing separate HS
model test still runs first.

ESP-IDF v6.1, C3 v0.4, app SHA-256
`af2d9463f37327739840856e8d9b75a0779a892529c7d6a0419509d90348630b`.
The joint HS callback fired once at 0x96f as requested. Both HUS callbacks
fired once at +7 HUS (3.5 µs) and both model entries retired. Stock idle
restoration passed and subsequent advertising completed with six stock
insertion calls and clean restoration. This probes joint timer callback
routing under stock IRQ handling. Full installer activation, timer owner
transfer and continuous producer exclusion remain open.

### Joint timer cancellation and rearm

ESP-IDF v6.1, C3 v0.4, app SHA-256
`210e762ee882dab2388473a0137e6c896ab6044cf0f4f48399ba57be8c76a383`.
The joint probe read back the first HS compare, canceled its head in the
component alarm model, programmed and read back the successor compare,
and armed HUS under the same two-route table. Exactly one HS interrupt
arrived at the successor deadline and its model entry retired. Both HUS
deadlines retired with +7 HUS callback delay. Stock table restoration and
six subsequent advertising insertions passed. No paired timer ownership
ticket was issued. Its continuous producer exclusion receipt remains open.

### Standalone exclusion profile

ESP-IDF v6.1, C3 v0.4, diagnostic SHA-256
`8f4eafaa827e1ae5d6589132fb40f0a97555c2bb72e850bb48bfb794b7a1e188`.
The standalone profile disables software coexistence and modem sleep.
Wi-Fi support remains compiled because the SDK symbol is hidden. The
standalone app does not initialize Wi-Fi. Confirmed the linked controller
coexistence registration wrapper is just `li a0,0; ret`. The linked
audit found one direct application scheduler transfer, the intentional
stock call from `count_advertising_insert`, which runs only in the
advertising stage. The masked table swap, ROM dispatch, joint timer
cancellation/rearm and advertising restoration all passed on hardware.
Use this profile for startup takeover qualification. The controller task
and indirect dispatch still need exclusion evidence across activation.

### ROM-profile candidate builder

Added explicit task-side ROM-profile build and verify helpers. For the
observed ROM insert baseline 0x40001500 they preserve IP+0x860 at
0x40001ce0 and require the other 37 target replacements. All 633 words
are verified, including the 596 preserved words. The existing canonical
38-change builder/verifier and the native installation gate remain separate.
The focused host ASan/UBSan test passed both profiles, single-word mutations
at every table position, canonical rejection of the ROM candidate, and
failure-atomic rejection of an unexpected insert route. RV32 compilation
passed on the pinned toolchain. This step did not flash the board or qualify
hook reachability, producer exclusion or native installation.

### ROM profile transaction

The shared transaction now carries explicit ROM-hook preservation mode.
It revalidates the 37-change candidate through publication, activation
and retirement, and includes the profile in the immutable configuration
comparison after every driver call. The native installer still selects the
canonical profile. Host ASan/UBSan verified one publish and one restoration
with exact stock image comparison, the preserved hook during publication,
and refusal before any store if the candidate is presented as canonical.
Canonical handoff fault-injection fixtures also passed. RV32 compilation
passed. This was a host/target-compile step with no flash.

### Native catalog discovery for the ROM profile

Added task-only native catalog discovery for the ROM profile. It verifies
the original insert and hook addresses, reads and classifies the four ROM
hook bytes, discovers the real resident replacement entrypoints, and
preserves only the original hook word in the returned replacement catalog.
It uses separate DRAM input/output ranges and leaves output untouched on
refusal. The enabled ESP32-C3 source compiled with the pinned SDK build
flags. The host sanitizer fixture passed the disabled-path preservation
check. This is catalog discovery. The native installer and bootstrap still
use the canonical profile pending producer exclusion and indirect dispatch
evidence. No hardware test or flash in this step.

### Native bootstrap wiring for the ROM profile

The default-off native handoff and binding bootstrap now accept the explicit
ROM profile. Preparation requires real ROM catalog discovery. Preflight
requires the zero-filled hook marker and the hook thunk disabled. The bound
catalog must still match every installed replacement target and the preserved
hook word. Native qualification requires an independent, executable hook
reachability verifier alongside the existing lifecycle and timer providers.
Canonical mode remains the default. The native-enabled C3 catalog and handoff
sources compiled with pinned SDK flags, and the host handoff sanitizer test
passed. No application installs this profile yet. Producer exclusion and
indirect reachability providers remain required. No flash in this step.

### Native evidence provider identity

Native preparation now records the exact lifecycle, ROM hook, timer and
binding callbacks, their context pointers, and engine/bootstrap identities.
The readiness checks reject a substitution before relying on a new
receipt, including after provider calls. The enabled RV32 source compiled
and the host handoff sanitizer suite passed. The provider identity check
still needs its first native execution. A stable callback identity does not
qualify its evidence. No firmware was flashed.

### Task and IRQ exclusion rehearsal

ESP-IDF v6.1, C3 v0.4, standalone exclusion profile, image SHA-256
`7b56c5c5bac0206999d9da67d700c4fb29caa0b9edf731d85246b5dca2e34d7d`.
The identical-table probe now requires one core and a running FreeRTOS
scheduler at entry. It suspends task scheduling, clears MIE, and masks
the observed BLE IRQ input 8 before publishing. It checks the suspended
scheduler, cleared MIE, awake controller, empty programmer queue and
both disabled timer readbacks while the copy is live and after stock
pointer restoration. IRQ and task scheduling restoration passed.
The joint timer cancellation/rearm and advertising checks passed on
the same boot. This supplies an exclusion rehearsal for the installer.
It does not qualify the broader activation callbacks or prove indirect
hook reachability. The board runs the diagnostic.

### First real native installer call on the C3

ESP-IDF v6.1, C3 v0.4, app SHA-256
`941dedc33be9c2c16b6b3ae33de43303647ec555c355c986a386cdf73d18b38c`.
The opt-in standalone app linked the full native installer and adapters.
It prepared the 37-change ROM candidate from live addresses, suspended task
dispatch, masked BLE IRQ 8, and called the real installer. The startup
predicate passed. The deliberately unavailable hook verifier returned
false at BEFORE_READ. No store was attempted and all 633 stock words
matched. Joint timer diagnostics and six stock advertising insertions
passed afterward. Initial preparation refusal was corrected by placing
the diagnostic provider entrypoints in IRAM, as required by the guard.

Also corrected the shared timer evidence adapter to preserve and validate
the actual matching owner pair across its readbacks. During retirement the
component remains the timer owner until the final stock-table readback.
This correction compiled for RV32 and the receiver host gate passed.
The board runs the refusal diagnostic. Affirmative hook reachability
proof, production lifecycle provider and activation remain unqualified.

### Live comparison before publication

ESP-IDF v6.1, C3 v0.4, app SHA-256
`4673ecd8c4a8dcfdf91542538779a6ad4dc390029480b4ba3ebf21abe4671a1c`.
The real installer compared the first complete live stock image against the
candidate's retained source under the startup exclusion window. It reached
BEFORE_STORE and deliberately refused the unavailable hook proof there.
The capture reported `prepared=1 startup=1 refused=1 stage=2 untouched=1`.
The joint timer diagnostic and stock advertising afterward passed.

The same-image direct-transfer inventory found no branch to 0x40001ce0.
The linked 0x860 low-immediate load/store matches were two PHY backup
accesses and two stock/candidate validation reads, with no hook invocation
in the application ELF at those sites. This bounded app-image search cannot
rule out computed indirect dispatch. The replacement table and paired
ownership remain unpublished. The board runs the BEFORE_STORE refusal
diagnostic.

### Pinned ROM indirect hook witness

ESP32-C3 rev3 ROM ELF SHA-256
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
The instruction audit now disassembles `r_lld_con_frm_cbk` rather than
counting only direct branches. It confirms two paths load `t1` from
`r_ip_funcs_p+0x860` and jump through `t1`: load/call PCs `0x4001b608` /
`0x4001b610` with `a2=0`, and `0x4001b612` / `0x4001b610` with `a2=1`.
This is **CONFIRMED** indirect dispatch from the ROM LLD frame callback for
those two statuses. It does not prove how often those statuses occur, identify
the pointed-to hook's runtime semantics, or establish that the zero-filled
target observed in the C3 table is safe to call. Therefore the current ROM
profile cannot be authorized from table preservation alone. The audit is
repeatable with `tools/audit_scheduler_direct_calls.py`; it pins the ROM ELF
hash and follows the local jump to the shared indirect jump. Other callers
and runtime reachability conditions remain open.

### Hook gate correction and live ACL evidence

The old plan treated proving that no reachable caller uses IP+0x860 as a
possible qualification. That cannot pass for this ROM profile: the pinned
`r_lld_con_frm_cbk` dispatches statuses 0 and 1 through that slot. A C3 v0.4
ACL-only trace now captured status 0 with live target `0x40001ce0` and stock
callback return `1`, while the separate data read still returned four zero
bytes from that ROM address. Thus status-0 target dispatch is **CONFIRMED** on
hardware, and the assumption that zero bytes mean it cannot execute is
**DISPROVEN**. The reason for the read/execute discrepancy and status-1 behavior
remain **UNKNOWN**. Do not replace the slot or use the no-radio timer-only trap
as evidence for the ACL path.

The ACL trace source samples the live target immediately before forwarding
statuses 0/1 to ROM, then logs from its task. A clean scheduler-baseline build
with the opt-in ACL probe linked successfully and was flashed to C3 v0.4. The
Mac CoreBluetooth central connected on handle 1. Multiple status-0 samples
reported `hook=40001ce0 -> 00000001`; status 2 showed no hook target. Trace
rings overflowed during the short connection, but the last-frame evidence was
captured and no reset/assert occurred in 35 seconds. The image SHA-256 and raw
samples are in [ACL lifecycle](acl_lifecycle.md).

The follow-up ACL-only run now uses loss-resistant status counters outside the
eight-record frame ring. A 30-second peripheral connection counted 2,462 raw
status-0 callbacks, zero raw status-1 callbacks, and 2,479 callbacks with other
raw status values. This bounds status-1 absence to that role and interval; it
does not show the status-1 branch is unreachable. The ring still dropped 210
frame samples, but not the aggregate status counts.

The identical-copy test is now implemented as
`C3_SAMPLE_SCHED_ACL_TABLE_COPY=ON` with ACL tracing. On C3 v0.4 it published
the byte-identical 633-word table for 1.5 seconds during a connected ACL, and
the frame wrapper observed the copied table base before forwarding to ROM.
The copy remained unchanged and the original pointer was restored. The
interrupt mask was held only around each aligned pointer store. The ACL
remained connected until the Mac central disconnected it; no reset/assert
occurred. Details and image hashes are in [ACL lifecycle](acl_lifecycle.md).

The captured IP+0x6b0 entry was already the link-time IRAM observer
(`0x40381fb6`), not the assumed ROM pointer. The first attempted publication
therefore refused without mutation. A corrected 1.5-second probe redirected
that one entry to the pinned ROM target (`0x40001500`) and restored the stock
table pointer; ACL remained active. The next probe replaced it with a distinct
component IRAM forwarder that counts calls and delegates the unchanged
candidate to ROM. C3 v0.4 reported `published=1`, `stable=1 restored=1
calls=133`; status-0 callbacks sampled the copied table during the window,
and no assert/reset occurred. This establishes a live call path through a
component-owned route function while preserving ROM scheduling decisions.
It does not establish independent insert ownership or component-controlled
arbitration. The next step is shadow evaluation: the component should parse
candidate timing/flags/callbacks without changing the object, compute a
separate admission decision, and compare it against the ROM result while still
forwarding to ROM. Only after stable comparisons should it be allowed to
decide or mutate an event. Keep queue, timer, and programmer ownership native.
Status 1 at the preserved hook remains open; the fail-stop installer must
stay closed.

An earlier attempt to reconfigure the existing `build-acl` player tree after
enabling the trace was refused by CMake because its retained diagnostic cache
requires a real-source triple live-RX configuration while its current Kconfig
dependencies hide live RX. Its prior `sdkconfig` was restored. The separate
clean scheduler-baseline build now provides the ACL-only trace path without
changing BIS player Kconfig or receiver diagnostics.

### No-radio hook reachability on hardware

ESP-IDF v6.1, C3 v0.4, app SHA-256
`f7dfdf31fded9e990bc4022754c6f2901f3c88a8df96234c6e001c7e7a7ba8d4`.
The opt-in `C3_SAMPLE_SCHED_HOOK_GUARD` verified the stock insert route,
the hook pointer and zero-filled ROM bytes. It then installed a resident
trap at IP+0x860 only in the joint timer diagnostic table. The alarm
cancellation/rearm and two HUS callbacks completed without reaching
the trap. Stock restoration and advertising passed. This bounds indirect
hook calls during the exercised timer callback routes. It does not
qualify the full engine callback graph, installer activation, or radio
producers. The real installer still refuses before publication.

### Bootstrap object graph on hardware

ESP-IDF v6.1, C3 v0.4, app SHA-256
`8213b77e57eb3a548af54c3eea7e4e5a443153b470c83dc57c15a1f0d14ea6ea`.
The standalone app now stages permanent C3 engine, runtime, entry adapter
and bootstrap service objects. Under task and IRQ exclusion it verified
the actual bootstrap pointer relationships and pinned ROM hook profile.
It captured the clock routes, arbiter roots and auxiliary publication
image and independently read the publication image back. The native
installer reported `stage=2 untouched=1 bindings=1`. The joint timer
probe, hook guard and subsequent stock advertising passed in the same
boot. This qualifies preflight relationships and source snapshots.
The service verifiers and no-radio producer callback bindings still
need runtime qualification before enabling activation.

### Live paired timer evidence before publication

ESP-IDF v6.1, C3 v0.4, app SHA-256
`6dfa176546ee2d68e09c4205cd66e55e7f9e8c3fadf9af6d2ba41ba3e02dc12f`.
The standalone pre-store path now calls the shared timer evidence adapter
against the real native owner epochs. Its diagnostic verifier checks the
stock pointer, suspended task dispatch, masked interrupt state, empty
programmer queue, empty native roots, and unchanged publication image
around the disabled HS and HUS compare/sleep-mirror readbacks. It refuses
replacement-live observations. The C3 reported
`stage=2 untouched=1 bindings=1 timers=1`. Joint timer cancellation/rearm,
the hook guard, and subsequent stock advertising passed on the same boot.
This is stock-window evidence. The hook gate still prevents publication
and no timer transfer tickets were committed.

### Retirement capture context

The installer runs retirement in an excluded task. Its empty-programmer
check previously reused the ISR-only reader and therefore refused before
retirement could start. It now uses the explicitly enabled task-excluded
clock gate for this read only. The source verifier still runs before and
after the double capture. Regular ISR capture, finish and queue writes
retain their IRQ context requirement. The app stages one consistent
task-excluded policy across removal, timer and publication services.

The native-enabled ESP-IDF v6.1 build passed. C3 v0.4 app SHA-256
`3beb64f3bd74a6ba09107b62d03db3a7589f97b7a3d43811b0e762634c81502a`.
On hardware the installer again refused before publication and the
joint timer, hook guard and advertising regression passed. Hardware
retirement remains unexercised because the installer is still gated.

### Live programmer mapping preflight

ESP-IDF v6.1, C3 v0.4, app SHA-256
`220f16170783b836e89d636992e38f5645886727e655c1f6e6004e2ce64cfff8`.
The pre-store path now validates the exact PLF mapper slot and calls the
pinned mapper in the excluded, awake task. The same read-only helper is
used by post-transfer capture preparation. The live mapping was
0x3fcbfe40 and the 256-byte span passed the range and alignment checks.
The ROM installer still deliberately refused before the pointer store.
Timer cancellation/rearm, the hook guard and stock advertising passed.
The host sanitizer test passed the native-OFF behavior. A valid mapping
is a prerequisite for programmer capture, not a live queue ownership
receipt or proof that the post-transfer service binding ran.

### Discovery scan admission policy

The component bridge rejects a discovery scan proposal if it would displace
a pending event or if its adjusted interval overlaps the active reservation.
This check runs before the calendar commit and uses the existing wrap-aware
conflict geometry. The policy protects reservations already known to the
component. Future ACL/BIS windows must be represented before admitting scans
if they are to be protected by this check.

The existing host scheduler bridge suite passed. Hardware qualification and
controlled ROM refusal parity remain open.

ACL and ISO admission can cancel an overlapping pending discovery scan
through the normal cancellation lifecycle. An overlapping scan already in
flight, including a detached programmer lease, blocks the proposed interval
until programmer retirement. The host bridge regression verifies refusal
without calendar mutation before retirement and successful admission after
retirement using the same modeled scheduler time. Hardware validation remains
open.

The tightened hook preflight was built and flashed on C3 v0.4 with ESP-IDF v6.1. App SHA-256 `22c38f0c750d10491c1e93af4757d766bd8fbdcdb0f084713ff47a7b6d209c2d`. Hardware reported stage 2 refusal with untouched table, valid bootstrap bindings, timer evidence and programmer mapping. The pre-store hook qualification remains open.

The pre-store diagnostic now compares IP+0x860 in the live source and
staged bundle under startup exclusion. ESP-IDF v6.1, C3 v0.4, app SHA-256
`70c78e33787527c25aaee590300ca9cf7eaf6ff46a5c4a54c3951829bd8565db`.
Hardware reported `hook_preserved=1 stage=2 untouched=1`. This verifies
target identity at the handoff boundary. Callback behavior with replacement
state and activation bindings still need qualification.

The startup diagnostic now runs the same permanent storage and service-link
checks used by activation preparation, before staging a route store.
ESP-IDF v6.1, C3 v0.4, app SHA-256
`2df2d9ac0d6b24b628516591761c6e6c5712aa266b0e546d63af46a3c5f4ae09`.
Hardware confirmed `bindings=1 timers=1 hook_preserved=1 stage=2 untouched=1`.
This verifies service wiring under startup exclusion. The live capture
verifier, driver binding under replacement ownership, and activation are open.

The pre-store programmer preflight now compares all 16 mapped slot control
words with the stock startup reader and rechecks mapping and idle state.
C3 v0.4, ESP-IDF v6.1, app SHA-256
`dc24a83ef6d45ee2831663411a17ba2b65650d023109fdcdabe8018a0d2ffa61`.
CONFIRMED: `controls=1 hook_preserved=1 stage=2 untouched=1`.
UNKNOWN: capture under replacement ownership or with populated slots.

The scheduler baseline now exposes `C3_SAMPLE_ACL_PROGRAM_TRACE` with ACL
hook tracing. It reuses the fixed-ring push observer with ROM forwarding.
C3 v0.4, ESP-IDF v6.1, app SHA-256
`be4a613005fcf74a89c29555f69b861779001227e7a25a54dbcab3dd0053e38f`.
CONFIRMED: the wrapper received stock advertising and recurring ACL push
calls, logged five input words and the raw return value 1 for sampled calls.
Trace ring drops occurred. UNKNOWN: which hardware slot was committed for
each push. Correlate the post-push queue cursor and slot control with the
same submission before treating the record as a publication receipt.

Stock ACL push tracing now correlates the pre-call producer slot with the post-call cursor, count and software validity byte. C3 v0.4, ESP-IDF v6.1, app SHA-256 `248306cc2a024453f0eae9c5353865358b406402b5cf47497ed0bbc91f250434`. Logged ACL samples included slots 9 and 13 with producer advance and count 0 to 1. These are read-only software queue observations. Hardware control and FIFO retirement correlation remain open.

The stock END hook now records read-only software FIFO head transitions. C3 v0.4, ESP-IDF v6.1, app SHA-256 `f897daf332611761525b83752250b82b8723682440f7c9b4f4dbdf4519dc6a64`. The capture observed count 1 to 0, validity clear, and consumer advance, including slot 15 wrapping to zero. The retained log prints separate push and END summaries, so slot numbers alone do not prove exact push-to-END identity when slots are reused.

Stock queue tracing now assigns diagnostic sequences to observed publications and carries them through observed FIFO head retirement. ESP-IDF v6.1, C3 v0.4, app SHA-256 `bfd507497dcfaab0c8600d4663dcbe3f61067dcb49012ce914d2346c3c3c79e6`. The ACL log paired slot 6 sequence 135, slot 9 sequence 234 and slot 10 sequence 331. Sequence 331 published and retired despite raw push return 2, so raw return 1 must not be required for publication. This covers retained software FIFO samples. Hardware controls, alternate retirement paths, and replacement ownership remain open.

### Mixed ACL and two-BIS run

The BIS player now has a clean-build preset (`mixed_acl_bis.cmake` and
`sdkconfig.defaults.mixed_acl_bis`) for the existing controller-paced
stereo diagnostic. C3 v0.4, ESP-IDF v6.1, app SHA-256
`2e6c094464990a9ecc0bb17d2b44dce750f335e66b922a26e0cae99140ddee7c`.
The Mac supplied a stereo tone and made 24 successful four-byte GATT reads.
The ACL accepted 300 ms interval. The final radio counts were 1468/1467
good receptions with 1/1 misses among submitted opportunities. Those counts
exclude scheduler omissions and cannot be used as playback loss rates.

The run failed the capture checker. At 17.378 s after boot, the retirement
guard latched a fault and retained nodes. Slot 4's receipt showed the active
pointer transition from its owned node to another address while the queue
changed from `000f0f` to `010100`. The exact identity of the successor and
the order of retirement versus new publication remain unverified. Separately,
the PCM worker stalled at 29 matched stereo pairs while its future-frame
counter and concealment increased. Stop this experiment at the retained
ownership fault. Analyze the slot transition and PCM sequence timeline before
attempting further mixed runs. ACL remains scheduled by the stock controller.

### Full takeover acceptance

The mixed diagnostic above is a stock-ACL baseline. The acceptance run must
schedule ACL and both BIS streams through the replacement scheduler. The
component owns admission, arbitration, and timer/dispatch decisions.
Espressif's link layer, baseband, and ROM queue publisher may execute those
decisions. Require positive replacement receipts for ACL and each BIS,
exact queue retirement, successful GATT reads during stereo reception,
and zero stock scheduling decisions during that interval.

The pinned `r_sch_prog_push` publisher is permitted because current evidence
shows it can queue the selected events. A component-owned publisher is an
optional later decision if timing or ownership measurements expose a gap.
Use `--require-no-app-transfers --allow-rom-publisher` for the direct-call
audit. This allowance approves only the pinned publisher entry and tracks
those references separately. Runtime ownership evidence is still required.

The current example lacks a replacement-live timer verifier and an activation
binding provider. The preserved ROM hook is also gated before publication.
The installer must first activate and retire a replacement-owned no-radio
workload on hardware, then qualify the radio producers under that owner.

The direct-transfer audit now has a strict application check,
`--require-no-app-transfers`. On the mixed diagnostic ELF it fails with
14 application transfers, including `submit_node` to ROM insert,
`start_locked` to ROM push, and `remove_own` to ROM remove.
The 39 reported ROM transfers in this scan are named entry veneers
tail-jumping into ROM bodies. Their presence does not establish which
producers reach them. Static acceptance must be supplemented by route and
runtime ownership evidence.

The strict audit now also recognizes the adjacent constant-load and register
jump sequence used by the replacement programmer guard. The installer ELF,
previously reported as zero direct app transfers, fails with one transfer
from `push` to ROM veneer `0x40001540` (`r_sch_prog_push`). The guard
still delegates native queue publication through that veneer. This finding prompted the clarified acceptance policy above: ROM publication
is permitted while component ownership of scheduling decisions is required.

The opt-in `C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES` build sends the mixed
BIS node insert and removal calls through installed replacement entries.
The adapters require the matching live table entry and bound service.
BIS frame start uses the replacement programmer guard, which may invoke
the approved ROM publisher. A missing binding refuses without stock fallback.
ESP-IDF v6.1 built both the installer and the opt-in mixed player. The mixed
ELF audit still reports seven unapproved references in the insert observer,
END/SKIP and state-reset wrappers, and the epoch remove wrapper. This
diagnostic has no player-side activation provider yet and was not flashed.

The opt-in mixed build now also routes the insertion observer and ACL epoch
remove wrapper through the guarded replacement entry adapters. Build and
linked audit confirmed that the two direct stock arbitration references
disappeared. Five unapproved references remain: one END, one SKIP, and three
event-state reset calls. END/SKIP still need replacement dispatch while
preserving the mixed receiver's retirement observations. Qualify the reset
calls by their actual hardware and software effects before classifying them
as permitted radio execution or scheduler ownership. No hardware run used
this build.

The mixed replacement build routes explicit END and SKIP wrapper calls to
the armed runtime after verifying the installed table target. The wrappers
retain their before/after observations around those explicit calls. Dispatch
directly through the replacement table needs its own receiver-side receipt
validation. ESP-IDF v6.1 build passed. The linked audit leaves three
unapproved calls, all inside the event-state reset observer.

In this ELF, the reset body at `0x4039f36e` reads the consumer/count and
mapped slot status, can rewrite the slot state field, and loops through
indirect IP+0x6d0 (SKIP) or IP+0x904 (END) dispatch with raw a0=255.
The body is not simply a baseband reset. Keep it outside the approved
publisher exception until its completion and retry policy is integrated
with component ownership. No hardware run used this build.

The opt-in replacement reset wrapper now reconciles already terminal slots
through the component END/SKIP services. Each iteration requires a verified
queue snapshot matching the engine and a decrease in occupancy. It accepts
an empty queue, bounds the pass to 16 retirements, and fails closed on
nonterminal hardware states or uncertain progress. It does not reproduce
stock forced hardware state transitions. The ESP-IDF v6.1 mixed build
passed the strict linked audit with four approved publisher references and
zero unapproved application references. This is static evidence only.
The reset path, route activation and mixed runtime still need hardware proof.

Installer preflight now stages permanent END/SKIP service storage and checks
that the runtime, frame callback, clock, engine and capture refer to the
same service instances. C3 v0.4 passed this wiring check
(`bindings=1 controls=1 hook_preserved=1 stage=2 untouched=1`).
Live frame verification, replacement timer verification and actual binding
activation remain pending.

The startup timer evidence provider now supports the replacement-table
phase within the frozen idle installer transaction. It requires an actual
installer store attempt, the prepared bundle pointer, empty programmer,
awake controller, suspended tasks, masked BLE IRQ and unchanged root images.
The stock-table phase passed again on C3 v0.4 at stage 2. The replacement
branch remains unexercised because the hook gate still prevents publication.

A bounded C3 v0.4 diagnostic exercised the replacement-table timer branch (ESP-IDF v6.1, app SHA-256 `b155213d01a99ed04789eb59716ef3f83de2aeb829b3b98ae530e860775a71ce`). After stage 2 installer refusal, the diagnostic temporarily published the prepared table under the same idle exclusion, read both disabled timer compares and sleep mirrors, then restored stock before unmasking. Boot reported `replacement_timers=1`. The installer itself did not store, and the final stock table matched. No timer owner transfer or replacement callback execution was exercised.

The frozen hardware diagnostic now stages HS/HUS handover tickets on
scratch owner records from the stock-table readback, then completes both
against the replacement-table readback. C3 v0.4 reported
`replacement_timers=1 timer_tickets=1`. Both modeled owner epochs advanced
together. The original table was restored under exclusion. Live engine
timer owners were not modified and no replacement callbacks ran.

### Live no-radio scheduler takeover

The pinned ROM hook blocker was disproven against `esp32c3_rev3_rom.elf`
(`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`): in
`r_lld_con_frm_cbk`, GNU RISC-V `objdump` prints `lw t1,860(a5)` at
`0x4001b608`/`0x4001b612`, which is `+860` **decimal** = `IP+0x35c`
(`r_lld_con_frm_isr` = `0x400010d0`), not `IP+0x860` (`+2144`, outside a
12-bit signed immediate). Full disassembly scans (`audit_scheduler_direct_calls.py`)
confirm `rom_ip_0x860_loads: []` and only the diagnostic pre-store hook check
in the application ELF.

With `C3_SAMPLE_SCHED_LIVE_NO_RADIO=ON`, `examples/scheduler_baseline` wires
the permanent activation bindings (`c3_sched_bootstrap_services_prepare`,
pre-read NVDS tag 23, `C3_PLAN_SET_ARCHIVE_APPEND` vs `C3_PLAN_SET_ROM_COMBINED`
selection against `r_sch_plan_set_hack`, IRAM deny stubs and alarm source/cb),
installs the replacement table via `c3_sched_route_handoff_native_install`,
transfers both HS and HUS timers to `C3_TIMER_COMPONENT` (epoch 2), arms one
no-radio HS alarm through `IP+0x70c` (`target_hs = coarse + 160`), lets
`IP+0x710` fire into the IRAM callback `live_no_radio_alarm_cb`, and cleanly
retires via `c3_sched_route_handoff_native_retire` back to epoch 3 stock
ownership and the exact original route table.

Three defects resolved on bring-up:
1. `c3_sched_runtime_native.c` (`entry()`): IDF `_interrupt_handler` sets
   `MSTATUS_MIE=1` before C ISRs; `entry()` now saves/clears `MSTATUS_MIE`
   around `guard()` / `c3_sched_runtime_native_run()` and restores it on normal
   return.
2. `c3_sched_runtime_native.c` (`c3_sched_runtime_native_disarm()`): sets
   `s->disarming = true` around `c3_sched_runtime_pause()` so `guard()` accepts
   `!xPortInIsrContext() && c3_sched_rt_clock_excluded_ready()`, while all
   prepare/arm/run/entry/finish/reconcile entrypoints reject `s->disarming`.
3. `c3_sched_bootstrap_services.c` (`c3_sched_bootstrap_services_prepare`):
   added `IRAM_ATTR` (linked at `0x4038225c`) so `c3_sched_route_handoff_native`
   `executable()` accepts `s->prepare_bindings`; in `examples/scheduler_baseline/main/main.c`,
   `live_after_routes` / `live_after_receipt` were moved off the 3584-byte main
   stack to static DRAM.

Hardware receipt on ESP32-C3 v0.4 (ESP-IDF `fff9895c82d` `v6.1-dirty`,
controller `[51d9dfd]`, live build ELF SHA-256
`d5f1bdfd4b5078fb37e67b352e474a4fb458b0e75463631f590556a8f4b43d2b`, `.bin`
`a4ac9350d89497d244d4a612b3fa2eefe27f91990f1f2c437d07a529a4ece3c4`):
`live no-radio takeover pass=1 live_wired=1 prepared=1 installed=1 live_ok=1 clock_ok=1 armed=1 cb_calls=1 cb_in_isr=1 cb_arg_ok=1 cb_clock_ok=1 target_hs=0000090c fired_hs=0000090e/568 delta_hs=2 engine_alarms=1 runtime_passes=1 cb_returns=1 starts=0 cancels=0 fault=0 hs_disabled=1 hus_disabled=1 queue=0/0/0 retired=1 can_disable=1 restored_exact=1 owners=1:3/1:3 post_idle=1 step=9/9 rel=1/1 stack_hwm=1440`,
followed by `after_live_retire awake=1 mie_clear=1 captured=1 irq=00000000/00000000 queue=0/0/0 timers_disabled=1/1 roots_empty=1 controls_idle=1 hook_read=1 hook_bytes=00000000`
and clean `app_main()` return with zero panics or resets. Refusal variant
(`C3_SAMPLE_SCHED_LIVE_NO_RADIO=OFF`) ELF SHA-256
`3ffb72c41be6cb66e678d7622931fccf651f05fb53b217d07991259761213cb7`, `.bin`
`3affe0c395b125443217b9cef57f76654d72bc641d0ee4bf875f9ff58b6fa981`.

### Live ACL + GATT scheduler takeover

With `C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON -DC3_SAMPLE_SCHED_LIVE_ACL=ON`
(`-O2`, `CONFIG_FREERTOS_ISR_STACKSIZE=3072`), `examples/scheduler_baseline`
runs NimBLE GATT (`0xFFF0`/`0xFFF1`) and peripheral GAP connections under
full replacement-scheduler ownership (`IP+0x6b0` insert, `IP+0x6b8` remove,
`IP+0x6f4`/`IP+0x6ec`..`IP+0x708`/`IP+0x72c` plan/slice, start/cancel/frame/finish/runtime),
then retires cleanly and restores exact stock routes and `C3_TIMER_NATIVE`.

Hardware bring-up resolved four real controller/RT blockers:
1. `DUE`/`LATE` head timer clamping (`c3_sched_timer_service.c`): clamped targets
   to `now + 400 hus` matching ROM `r_sch_arb_prog_timer` with `target_ahead()` post-check.
2. ISR stack overflow (`MCAUSE=0x1b`): raised `CONFIG_FREERTOS_ISR_STACKSIZE=3072`
   (`sdkconfig.defaults.exclusion`), enabled `-O2`, and isolated `select_callback`.
3. Advertising IWDT storm (`MCAUSE=0x18`): replaced software 64-bit divisions
   (`__udivdi3`/`__umoddi3`) with 32-bit `split_hus()`, removed 1.5 KB
   `c3_sched_bridge_t` double-copies, deduplicated validation/capture/publication
   passes, and switched aligned paths to 32-bit word accesses across the RT
   scheduler modules (`C3_DIV64_REFS 0` verified in `c3_sched_*`/`c3_iso_*`).
4. In-place `duration_min` update during LLCP Data Length Update
   (`r_lld_con_evt_time_update` / `r_lld_con_evt_time_update_eco` writing
   `+16..+19` before calling `IP+0x72c` `slice_native_per_add`): added
   `c3_sched_engine_sync_acl_duration()` and `absorb_acl_duration()` in
   `c3_sched_engine.c` / `c3_sched_publication.c` (strictly scoped to
   arbiter-owned `C3_SCHED_ACL` nodes with non-overlap and other-field
   verification).

ESP32-C3 v0.4 live receipt (`/dev/cu.usbmodem1101`, `build-live-acl` ELF
`b3c1c527deb1ce8485a00a2e0f443b57e142720e6c8d854dca6fd9959beb7c93`, `.bin`
`7775a6979becd7eb148899a3c13b597d8e747d48c63fa9aa2fab10c206b85173`):
- Central (`bleak` on macOS, `BLE_OWN_ADDR_RANDOM` peripheral address):
  `LIVE_ACL_CENTRAL PASS sessions=2 reads=31 writes=30` (initial read, 24 write+read
  cycles across peripheral conn-param update `0 -> 36`, reconnect + 6 write+read cycles).
- Peripheral serial receipt: `live ACL takeover pass=1 synced=1 sync_idle=1 live_wired=1 prepared=1 installed=1 live_ok=1 adv_rc=0 connects=2 disconnects=2 gatt_reads=31 gatt_writes=30 param_upd_req=1 param_updates=1 upd_status=0 conn_itvl=9 adv_inserts=32 con_inserts=261 removes=295 pushes=293 starts=293 cancels=0 alarms=0 finish_completed=293 frame_returns=293 slice_completed=18 plan_completed=7 runtime_passes=586 cb_returns=293 fault=0 pre_retire_idle=1 hs_disabled=1 hus_disabled=1 queue=5/5/0 retired=1 can_disable=1 restored_exact=1 owners=1:3/1:3 post_idle=1 step=9/9 rel=1/1 stack_hwm=1384`.
- Host gate (`check_receiver_host.py`), direct-transfer audit (`unapproved_app_transfers: []`,
  1 approved `push -> r_sch_prog_push`), and 39-root IRAM closure audit (276 functions /
  83,134 bytes, 0 failures) all pass.

Mixed `ACL + two-BIS` execution under the replacement scheduler remains the next hardware stage.
