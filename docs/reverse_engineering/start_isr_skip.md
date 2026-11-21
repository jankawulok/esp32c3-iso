# Successive preparations and native skip retirement

2026-11-14. Read-only original-artifact analysis plus component implementation.
No flash, native route installation, live callback, MMIO or skip-ISR execution.

## Original artifacts and confidence

CONFIRMED static instruction/relocation evidence from pinned IDF controller
archive SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`:

| Original member | SHA256 |
|---|---|
|sch_arb.o|c7ff875fcb992124742bea70ae3928f341c654a501f6d6398ffd249cd7c7bb4c|
|sch_prog.o|f9be03726a80abebd5e3a92a3d4b9d53dd0e468b40d89496b51d472ffef1039c|
|ip_funcs.o|35bf1397b345490752f4417a38e86588f28ca6f8ae1fc6dfe072fac8afc0848f|

Fresh GNU extraction/disassembly is outside Git under
`/private/tmp/c3-start-skip-audit`. Native-provider limitations previously recorded
remain; no new Ghidra/REA decompilation or runtime observation is claimed.

## Start loop and active pointer

`sch_arb.o:r_sch_arb_event_start_isr_hack`:

- +0x110 loads popped node+24; +0x112 writes that node to env+8; +0x116..118
  conditionally invokes the callback with the popped node still in a0.
- +0x11a calls `ble_evt_kick_delay_get`. When nonzero, +0x124..12a calls
  `ble_evt_kick_delay_update` with a0=0, then +0x132..13a calls IP+6d0 with a0=255.
- +0x13c..140 reloads the pending head and loops back to preparation checks.
  It does not wait for the former active programmer descriptor to retire.
- The routine samples time at +0x1e..30 and retains it in this native pass.
  Component event steps deliberately resample per call; they are not a claim of
  instruction-identical ISR replay or live interrupt timing.

`ip_funcs.o` relocation identifies +6d0 as `r_sch_prog_skip_isr`. It is NOT the
ordinary end handler. The separate patched end wrapper invokes +8fc hardware
reset try, +904 end handler, and +900 state reset. Do not substitute that wrapper
for the skip path merely because both can eventually retire queue entries.

## Skip routine: a non-head retirement is possible

`sch_prog.o:r_sch_prog_skip_isr`:

| Relative instruction range | Observed operation |
|---|---|
|+0x1c..3e|load count at env+258; zero count reaches software assertion line506|
|+0x40..58|start scan at consumer+256; bound scan by producer+257 and count|
|+0x84..94|select software slot using index*16 and check slot+12 validity|
|+0x96..ac|read selected hardware halfword via platform+bc; test `(word>>3)&7 == 6`|
|+0xb0..c0|if callback present, a0=slot+0 coarse, a1=slot+8 token, a2=4; invoke slot+4|
|+0xc2..ce|advance consumer to `(selected+1)&15` only if callback left it equal to selected|
|+0xd2..de|clear selected slot+12 validity and decrement count|
|+0xe2..e6|advance scan index and continue|

The scan can pass an earlier valid slot whose hardware state is not6 and retire a
later state6 slot. Thus requiring every retirement to pop the consumer is an
incorrect generalization for the skip path. State6 is a raw tested field value;
its broader RF meaning is UNKNOWN here. The incoming literal255 is not used as
an unconditional "retire everything" command by the analyzed body.

The native routine also has producer adjustment and empty-queue software-request
branches. The two-to-one producer adjustment is now recognized (2026-11-15, see
scheduler_kick_service.md); these are not generic queue pops. Callbacks may alter queue
headers; a final snapshot alone cannot recover each callback's internal lifetime
or rule out ABA. Those paths remain integration work.

## Implemented component transitions

`c3_sched_bridge_prepare_next` atomically stages a DUE pending head and the
active-pointer supersession. It releases only the former arbiter lease. A former
programmer-owned record moves into retained storage; an event with no remaining
owners retires. Callback-in-progress, uncertainty, WAIT/LATE and invalid scratch
refuse without changing target/output. The legacy idle-only prepare API remains.

The engine uses this transition for successive preparations. It does not write
native env+8 or native next pointers. The next timer may now be validated while
an active record remains, provided its start callback returned and no open cancellation pass or
uncertain state blocks dispatch. This is not timer ownership transfer or proof
of radio completion. Old timer checks unnecessarily treated any active record
as a reason to stop next-event timer programming.

`c3_sched_program_observe_skip` recognizes exactly one state6 retirement with
unchanged producer (or the recovered two-to-one scan-end normalization), preserved
slot bytes except selected validity, a count reduction of one, and the documented
consumer update. It checks full pre/post
queue geometry. Callback-driven header changes, multi-retirement final images,
unknown phases and malformed transitions remain UNKNOWN. Observations where the
native consumer temporarily points at an invalid hole are outside this subset.

`c3_sched_programmer_skip_observed` and `c3_sched_engine_skip_observed` apply that
receipt to the exact key/callback/token/coarse/backing lease. The engine requires
independently controlled exclusive scope and a pre-image matching **all** held
leases. Neither a kick flag nor hardware state alone authorizes retirement. The
hardware halfword's actual selected-slot identity and capture time remain caller
proof obligations; this code never reads it or calls the native skip routine.

## Validation

Focused strict-warning ASan/UBSan tests PASS: three successive preparations with
three distinct outstanding programmer leases; the no-publication case; WAIT
preserving current active state; exact skip of the middle lease; wrong-state and
missing-scope refusal; later head pop across the resulting hole; independent
final cleanup. Timer tests prove an in-progress callback refuses a setter call,
while its confirmed return permits arming the next pending event without dropping
current arbiter/programmer ownership.

Observer tests cover 13,312 skip-phase cases across all16consumer positions,
depths2..14, every selected offset and all8raw state values, plus forbidden byte
changes and distinction from ordinary pop. These are synthetic fixtures, not
live skip receipts. Full gate/target build results are in `../validation.md`.

Remaining before native activation: actual skip callback-boundary interception
and per-retirement evidence, native active/list publication, IRQ/cache/IRAM
closure, live deferred-cancel/start-loop routing, timer/sleep/coexistence handover,
reset/disable/reinstallation and hardware qualification. No native scheduler route
has been replaced by this work.

The split-BIS start observer now compares the accepted node coarse/fine
pair and the sampled controller time against the component preparation
decision. The raw-time entry reuses the ROM-derived comparison and avoids
64-bit time conversion in the callback. WAIT, LATE and malformed results
increment an advisory disagreement count. The sample is taken after the
native pop, whereas the archive handler uses its earlier time sample. It
cannot prove which head the component could safely pop before native dispatch.

A scoped replacement still needs to resolve native head ownership before
mutation and service the post-start kick and rearm paths. The archive
pops through modules+0x40 before writing the active pointer. Its late path,
deferred list and repeated starts can change both the head and timer intent
within one IRQ, so an unrecognized case must return to stock before any
component action. Host arbiter fixtures and the C3 application build passed.
No new target run in this pass.

### Scoped split-tail programmer route

The split RX deferred-tail callback used a direct stock programmer call,
which would bypass IP+0x6c8 during a component-owned start. With the native
programmer guard compiled in, the callback now routes its descriptor through
the bound guard. The guard checks the active capture, backing lease and
publication receipt. Only an unbound guard permits stock submission. A bound
guard that refuses or cannot confirm the push stops the callback path
without a second native push. Existing queue publication and retirement
receipts still apply. The first RX descriptor path still needs its own
compatibility review for custom ownership, including its wrapper side
effects. No new hardware run.

For the first split RX descriptor, replacing IP+0x6c8 would otherwise cause
the reconstructed RX start to skip the existing preparation wrapper.
The guarded route now invokes that local wrapper for the supported deferred
split profile and applies the guard only at the final push. Unsupported
profiles and unprepared descriptors are refused. A missing or failed guard
receipt cannot fall through to the stock push. The same queue advancement
check and job commit still determine whether RX reached the published state.
No machine return value is used as an ownership receipt. Both guard-on and
guard-off source builds passed for the split RX configuration. This code
does not yet install a custom start route on the live BIS receiver.

### One live split-BIS start

The default-off `C3_CIS_RE_SPLIT_ONE_HUS_START` experiment admits only the
first owned split node of one group on the pinned archive start route,
with idle ACL. The HUS entry restores and reads back the stock callback
first. It checks the current head, active and deferred roots, callback
identity, policy publication and DUE timing before using the native list pop.
It then verifies the resulting roots, sets the active node and invokes the
existing RX start callback. It services the archive's post-start kick when
needed and returns remaining arbitration and timer rearm to stock. A failed
preflight enters stock without popping a node. Unconfirmed post-pop state
stops the attempt.

C3 v0.4 / controller 51d9dfd, nRF two-BIS source, ten-second playback.
The final run reported attempts=1, starts=1, fallback=0, installed=0,
token=17 and released=1. It verified all 6012 split starts and releases,
6019 queue retirements and clean shutdown. The minimum confirmed submission
lead across the run was 1608 HUS (804 microseconds), with zero late queue
publications. The decoder reported zero errors. Native programming remained
in use. The run does not independently identify an over-the-air payload for
token 17 or validate simultaneous ACL.

App SHA-256
`513fb7e5dafd227e43b5ac2f67b333e41ea4674378e2218b18e865e816921502`.
The capture checker verifies this receipt with
`--one-hus-start --dispatch-receipt --submit-timing --min-groups 900`.

The same experiment now accepts a bounded `C3_CIS_RE_SPLIT_HUS_START_LIMIT`
of 1–64, default 1. Each attempt targets one group head. A matching prior
retirement is required before arming the next group, and a stock fallback
ends the series. The original route is restored on every intercepted start.

C3 v0.4/nRF two-BIS, ten seconds, limit 16. The checker confirmed 16 attempted,
16 custom starts, 16 matching retirements, zero fallbacks, and stock route
restored. Overall, 6012 starts matched 6012 releases and 6019 queue
retirements. Queue submission lead was at least 1605 HUS (802.5 us), with
zero late publications. Playback decoded without LC3 errors and stopped
cleanly. This verifies repeated group-head handoff. Dispatch of multiple
heads within one group and active ACL remain open.

Application SHA-256
`0089ee3779346e6e7e0a7eeaad6b794fb1993de28e09d62e8a5c6e7c0043eb34`.

With `C3_CIS_RE_SPLIT_HUS_TAILS=ON`, the bounded HUS experiment can
rearm for a verified later node in the same group after the stock handler
services the remaining list and timer. Each custom node has its own token
slot until its retirement, including when a previous descriptor stays live.
The handler checks the armed slot and current active owner before the pop.
Native radio programming remains in use.

C3 v0.4/nRF, ten seconds, limit 16. All 16 attempts started and retired,
with 13 tail starts, all 13 while a prior reservation still awaited release.
The checker confirmed no fallback, stock route restoration, 6012 balanced
native starts/releases, 6019 queue retirements and clean shutdown. Minimum
confirmed submission lead was 1584 HUS (792 us) with no late publications.
No ACL was active. Checker flags:
`--hus-starts 16 --hus-tails --dispatch-receipt --submit-timing --min-groups 900`.

Application SHA-256
`870d87a089d09e5bdf5ee2e3763ad6fe110b132a8e81db815ba328cb56729aaa`.

### Left-channel loss comparison

Three ten-second runs with 16 custom starts including tails concealed
51/3, 66/6 and 47/6 left/right frames. With the custom HUS hook off and
the same bounded split policy and source, the comparison concealed 6/5.
The instrumented tail run recorded 239/21 queue offers beyond the four-SDU
counter window, with zero phase rejects and zero occupied-slot conflicts.
These are offer counts and can include multiple copies of one SDU. All
scheduler ownership receipts still passed with zero late submissions.
The losses continued after the 16-start quota ended. The run establishes
where offers were rejected and an association with the tail experiment.
It does not identify why the left counter moved ahead of the queue cursor.
The SDU window and admission policy were not changed.

### Stereo queue cursor at rejection

The queue now retains its first and largest out-of-window offer per BIS.
The receipts capture the offered counter, queue cursor, both anchors and
the controller time at admission. They are printed from the receiver
task after playback. The queue admission policy is unchanged.

CONFIRMED on C3 ECO v0.4, ESP-IDF v6.1, with the nRF 2M two-BIS source.
In the complete ten-second run, the offered counter was five events
ahead of the cursor on both BISes. The anchor difference was 99,996
half-microseconds, within 2 microseconds of five 10 ms intervals. The
incoming frame was only 4.56–4.70 ms old while the queued cursor anchor
was 54.55–54.70 ms old. An earlier short acquisition reproduced the
same pattern at four events ahead. These samples establish cursor lag
at rejection. The counter and anchor advanced consistently.

The complete run concealed 22 left and 7 right frames and recorded
82/9 out-of-window offers. The scheduler checker passed 1,002 groups
with 6,012 starts and releases and all 16 custom HUS starts retired.
Minimum submission lead was 807 microseconds, with zero late
submissions. Cleanup passed.

UNKNOWN whether the cursor lag starts during startup, packet draining,
or stereo decode. The receive loop drains incoming offers before
polling the stereo cursor, with a budget of one decoded pair per pass.
The next experiment is to measure time between polls and age at each
poll before changing the admission or decode budget.

### Stereo poll cadence

The example now records poll cadence, time from receive-loop entry to
poll, and elapsed wall time of synchronous stereo decode and output.
It also snapshots the time since the previous poll and previous decode
duration at the first out-of-window offer. The measurements cover both
the direct and component-encoded paths and logs are emitted at shutdown.

CONFIRMED on ESP32-C3 v0.4 with ESP-IDF v6.1, build SHA-256
`0851c836ea8cf46def6086429f50e2d9ae377ba7c51e752497430a7eaa5e2449`.
The ten-second run recorded 1,005 polls and delivered 998 stereo pairs.
Worst poll separation was 42,452 us. Worst pre-poll work was 722 us
and worst synchronous decode and output was 9,446 us. At the first
rejection the previous poll was 9,814 us earlier, including 8,575 us
in decode and output and 220 us in the current receive-loop pass.
The first rejected offer on BIS 2 was four events ahead, so the cursor
was already behind before that pass. The run concealed 115/5 frames
and recorded 287/31 out-of-window offers.

Scheduler checks passed 1,001 groups, 6,006 starts and releases, and
16 custom starts and retirements with zero late submissions and clean
shutdown. The first boot of the same image acquired no audio and
retired cleanly. The earlier image omitted these timing counters in
the component-encoded build and is excluded from the timing result.

LIKELY the one-pair synchronous path has too little spare capacity to
recover promptly from a long pause with the observed stereo processing
times. UNKNOWN which work caused the worst 42.45 ms poll gap. Compare
the existing static decoder worker against synchronous playback under
the same tail scheduler and record poll cadence, output queue depth
and per-channel concealment.

### Separate LC3 worker under split scheduling

The stream adapter passes encoded frames to a static decoder task through
a four-slot single-producer/single-consumer queue. The decoder owns the
codec state and publishes progress counters atomically. Its receiver
checks capacity before taking a stereo pair, so a full worker queue
defers delivery and leaves the packet drain running. The worker and
receiver both use priority 5 in the new image. I2S uses priority 6.

ESP32-C3 v0.4, ESP-IDF v6.1, 48 kHz two-BIS nRF source, 10-second
sessions. The first two adapter tests retired on worker overflow after
4 and 9 offers at decoder priorities 4 and 5 respectively. A priority 6
trial completed 1,005 decoder offers with peak depth 1 and 9.44 ms
maximum elapsed work. The receiver still had a 42.04 ms poll gap,
205/29 left/right losses and 13 I2S underruns. The existing split
capture checker did not accept the adapter's receipts. The adapter
also accepted radio-copy cancellation, so this is not a controlled
decoder-only comparison with the earlier legacy path.

The priority 5 capacity-gated image was built and flashed. SHA-256
`8058108dbf4453137c22ccb98f16b88ff75341a75565e336288ca996abd15d14`.
The first acquisition delivered no audio. A retry printed the idle
task watchdog while bis_decode was running, then FSMERR 2 and
`BLE assert rwble.c 513, param 00400020 00000000`, followed by an
interrupt watchdog reset. This signature also appears in the earlier
guard incident, but that does not establish a common trigger. The
automatic reboot completed 1,003 worker offers and clean retirement,
with 5,917 delivery deferrals, a 97.06 ms maximum receiver poll gap,
322/245 losses and 39 I2S underruns. No more RF runs were attempted.
The cause of the baseband fault and the time spent preempted during
the long task gaps remain unknown. This image is experimental and
has not qualified as a stable speaker build. Host payload ownership,
mono, PLC, backpressure capacity and overflow checks passed.

### Shared scheduler retirement evidence

Both the player and imported component stream path now emit the same
split scheduler, descriptor retirement and optional submission timing
receipts after shared radio/session cleanup. The component emits these
only in split reservation builds, from the receiver task after the
finish call has confirmed cleanup. This is a radio/session receipt.
Application output drain and official ISO detach have their own results.
The bounded-run checker also rejects a bare BLE assertion and an explicit
native completion failure, even if earlier scheduler counters look clean.

CONFIRMED offline with the pinned ESP-IDF v6.1 checkout. The split player
application built with the stream adapter enabled. The previous 1,001-group
capture passed. Injecting either fault line into that capture failed the
checker. No new radio run or flash. The earlier FSMERR 2 remains unresolved.
The same status word was previously seen with a different ACL guard
configuration. That observation does not identify the active descriptor
or prove a common trigger in this run.

### Fault-time programmer queue identity

The existing BLE error IRQ recorder now saves the first two outstanding
software programmer entries before invoking the stock handler. It saves
all four raw words of each entry and checks the callback/context against
the existing queued-job token matcher. Queue indices are sampled before
and after the entry reads. Invalid indices prevent entry reads. A changed
index sample means the entry evidence is provisional. Even matching
indices and a matched token identify a software queue entry only. The
hardware-current descriptor still requires separate evidence.

The checksum-protected RTC record grows from 372 to 416 bytes and its
version changes from 8 to 9. New firmware does not print a version-8
snapshot. The ISR performs bounded reads and writes only the recorder
storage. Logging remains in the normal task.

CONFIRMED offline on pinned ESP-IDF v6.1 commit
`fff9895c82d744c7237be8847347bdd1b07c6643`. The split player build passed.
ELF inspection placed the error recorder, queue copy, and token matcher
in IRAM and the record in .rtc_noinit. Image SHA-256
`b28e2638bbecc51199c41c9520774d1c9c546cd8da89989ddaf08bc8c78ea7c5`.
No flash or RF run. Reset survival and queue identity at the previous
FSMERR 2 remain to be verified on hardware.

### Fault-time exchange-memory descriptors

The fault recorder now saves both 16-byte exchange-memory descriptors at
the same two slot indices as the software queue entries. The pinned C3
rev3 ROM LUT at `0x3ff1f518` maps offset zero to selector zero with zero
residual offset. The mapper body reads `0x60031204`, compares its upper
field with the LUT offset, and forms the base from the low address field.
The recorder reproduces that verified read and range check directly. It
does not call native mapper or error hooks in the fault IRQ.

The record includes selector values before and after the copy. Evidence
from invalid software indices, an invalid mapping, or changing indices
or selector is incomplete. Equal index and selector samples keep the
slot mapping interpretable, but hardware contents can still change
between individual halfword reads. The record does not identify which
entry the radio was executing. This increases the version-10 retained
record to 456 bytes. Older formats are ignored.

CONFIRMED offline for pinned ESP-IDF v6.1. The ECO3 ROM disassembly and
first LUT entry were rechecked and the split player built successfully.
ELF inspection places the recorder in IRAM and the record in RTC noinit.
Image SHA-256
`c11ac392b382e5730e86a15d589dfcc001bb3b4acea38ceb3116f878cf64a62b`.
No flash or RF run. Hardware validation of the fault-time evidence
remains pending.

### Fault-time slot-state correlation

The pinned `rwble.o:r_rwble_isr_hack` archive body handles indication
register `0x600312d8` at +0x34, +0x7e and +0xe4. The optional log at
+0xa2..+0xac extracts bits 5..9 and 1..4 from separate reads of that
register. The baseband-error branch at +0x118..+0x13c instead uses
`0x60031060` as its callback input. This audit did not find a path
that uses an indication field as the hardware-current programmer slot
during that error. The earlier fault value `0x0004003e` yields raw
field values 1 and 15, while the recorded software consumer was 3.
Do not use either field for scheduler ownership decisions.

The version-11, 476-byte retained record samples raw header bits 3..5
of all sixteen hardware slots before and after the detailed queue copy.
It also samples the indication a second time. States are packed low-slot
first, four bits per slot. The all-ones sentinel means a read was skipped
because the software queue geometry or EMI mapping failed its check.
Prior live two-entry snapshots correlated raw 2 with execution and raw 1
with staged work. The expanded fault record can test that correlation
while also exposing raw 2 outside the first two entries. Sequential
samples do not prove continuous state or grant global stop permission.

CONFIRMED offline for pinned ESP-IDF v6.1. Split player build and IRAM
placement check passed. Image SHA-256
`07578381209fe2b7da174be43f95aeca8bf7400dc6f45ff1389c806628c46914`.
No flash or RF run.

### Encoded ISO receiver and armed-tail cancellation

Tested the new recorder and shared scheduler receipts with
`examples/iso_receiver`, two BIS channels, ten-second sessions, and
bounded custom HUS starts. ESP32-C3 v0.4, ESP-IDF v6.1 commit
`fff9895c82d744c7237be8847347bdd1b07c6643`, nRF 48 kHz two-BIS broadcast.
LC3 and PCM output sources were excluded from the receiver build.

The first image (`c680966e68d9f11874c4dea3336b67f8581828d88f7edbd83098080d30501318`)
received 1,000 valid SDUs and 3 lost indications per BIS, with clean
official ISO detach. All 5,006 starts across 999 groups released.
The custom start gate stopped at 4 starts and 1 fallback. Copy cancellation
could remove the pending tail for which the one-shot HUS hook was armed.
That left the hook installed for the next head.

The cancel path now restores the stock route before removing the exact
armed job, under the existing callback exclusion. A disarm does not
consume the custom dispatch quota. Other cancellations retain the
existing retirement checks. An unexpected invocation still falls back to
stock and logs the observed head and canceled mask. The fixed image
SHA-256 is `eda3c677480d17ccfe6b98deb53120efbfc67ed728f5c59b12736d48a13d05ea`.

The fixed image logged 3 disarms and completed all 16 custom starts and
retirements with zero fallbacks. Twelve were tails started while an
earlier lease remained outstanding. All 4,998 starts across 999 groups
released, with 5,005 matched descriptor retirements, no late submissions,
and 807 us minimum confirmed submission lead. Each channel reported
1,000 valid SDUs and 3 lost indications in the final ISO receipt.
No watchdog or baseband assertion occurred in these runs, so the fault
recorder's hardware capture remains unexercised.

A fresh boot with the same fixed image reproduced the result: 3 disarms,
16/16 custom starts/retirements, 12 overlapping tails, and no fallback.
All 4,999 starts across 999 groups released, with 5,006 matched queue
retirements and 804 us minimum lead. Both channels again reported
1,000 valid and 3 lost. Host serial was closed. The C3 retains the
bounded encoded receiver image.

### Encoded 64-start qualification

Raised only the encoded receiver's custom HUS start quota from 16 to
64. The test still uses two BISes, a ten-second session, the same
deferred split policy, and the same nRF source. ESP32-C3 v0.4,
ESP-IDF v6.1 commit `fff9895c82d744c7237be8847347bdd1b07c6643`.
Build and verified app-only flash passed. Image SHA-256
`284785bd12ea37053492192c2c8f9a0f975f1eba709c6219bf66ba1a46083c1c`.

The first run passed with 64 matched custom starts and retirements,
48 overlapping tails, 15 canceled targets disarmed, and zero
fallbacks. All 4,996 starts across 999 groups were released.
There were 5,003 matched descriptor retirements, zero late submissions,
and 1,615 half-microseconds minimum confirmed submission lead.
Both official ISO receive channels reported 1,000 valid and 3 lost.
The ISO owner and stock HUS route retired cleanly.

The capture checker can now independently require an encoded example's
ISO owner teardown receipt with `--iso-owner`. A known-clean log
passed. An injected detach failure and a missing owner receipt failed.
This checks the application-facing teardown alongside radio retirement.
It does not qualify continuous custom HUS dispatch beyond the quota.

A fresh boot reproduced all 64 custom starts and retirements, 48
overlapping tails, 15 disarms, 1,615 HUS minimum lead and zero late
submissions. It released all 5,006 starts across 999 groups, with
5,013 descriptor retirements and clean ISO owner teardown. The final
per-BIS counts were again 1,000 valid and 3 lost. Neither run showed a
BLE assertion or watchdog. Serial was closed. The C3 retains the
64-start encoded image. The next scheduler gate is a bounded run
where custom HUS dispatch remains active through the session.

### Sustained encoded HUS dispatch

Raised the opt-in start quota ceiling to 7,000, enough for all seven
potential jobs in each of 1,000 groups. The default quota and native
fallback rules stay unchanged. Added a last-custom-group counter and
checker switches for minimum custom coverage and execution in the final
committed group. The checker handles multi-digit values in single-field
receipts and rejected simulated early stop and below-floor captures.

On C3 v0.4 with pinned ESP-IDF v6.1 and the same encoded-only nRF stereo
source, the ten-second 7,000-quota run reached its final committed
group. Custom HUS started and retired 4,006 of 5,000 jobs (80.1%),
including 3,007 overlapping tails. The 994 stock starts matched the
994 cancellation disarms. There were zero fallback invocations, late
submissions or controller faults. Minimum confirmed lead was 1,611 HUS.
All 999 groups released and ISO teardown was clean. Each BIS reported
1,000 valid SDUs and 3 losses. Image SHA-256
`c18ae0c762dc21f763b2d32dacf738d477ab0ae89a24855b8d0fe96c71859927`.

With opt-in `C3_CIS_RE_SPLIT_HUS_REARM_CANCEL=ON`, exact cancellation
retirement now rearms the normal bounded hook for the next qualified
head. The radio still processes stock timer rearm and remaining callbacks.
Two ten-second C3 runs with the same encoded profile and higher quota
reached 100% custom HUS coverage through group 999. The first started
and retired 5,000 jobs (4,001 tails, 3,007 overlapping prior leases,
994 disarms). The repeat started and retired 5,006 (4,007 tails,
3,019 overlaps, 988 disarms). Both had zero fallbacks and late
submissions, 1,613 HUS minimum confirmed lead and clean ISO teardown.
Each BIS reported 1,000 valid and 3 lost in each run. Image SHA-256
`769c510efcd144b9c932a5cb4b98697e2326e3269a71912bb2fb9903aa1c84e6`.

This validates custom HUS starts for the admitted split BIS jobs.
It does not replace the native radio programmer, stock timer rearm,
or scheduling of other BLE activity families.

A subsequent 30-second encoded run used the same rearm policy with
a 21,000-start ceiling. All 15,217 starts across 2,999 committed groups
were custom and retired, including 12,218 tails and 9,441 overlaps.
The run recorded 2,777 cancellation disarms, 15,224 matched queue
retirements, 1,611 HUS minimum confirmed lead, and zero fallbacks,
late submissions, or controller faults. ISO teardown passed. BIS1
reported 2,999 valid and 4 lost SDUs. BIS2 reported 3,000 valid and 3
lost. Image SHA-256
`38178e42dcc1f8ad6cf625e4af99af6b260017140fe3a1c966ad97a48e4eb4d4`.
The serial monitor was closed and the C3 retains this bounded image.

### Stock timer rearm readback after custom BIS starts

Rechecked the pinned archive. The HUS start handler calls deferred work
through modules+704 when the deferred list is populated, then tail-calls
IP+0x6b4. The timer body samples controller time, clamps close or past
heads to now plus 400 HUS, and tail-dispatches the computed target through
modules+732. An empty head supplies `UINT32_MAX,0`. These are instruction
and relocation observations. See scheduler_layout.md for the raw ABI.

Opt-in `C3_CIS_RE_SPLIT_HUS_TIMER_OBSERVE` reads compare registers,
enable bit and the sleep mirror twice after stock returns. It compares
the exact target for an unchanged, owned and unclamped head or the
empty sentinel. Near/clamped heads are skipped because the native
sample was earlier. It performs no timer writes and changes no route.
An initial image matched 4,108 head and 999 empty observations, but two
comparison helpers linked into flash. Those helpers now use IRAM in
the observation build. Direct observer calls resolve to IRAM in the
final ELF.

C3 v0.4, pinned ESP-IDF v6.1, ten seconds of the encoded two-BIS nRF
source. Final image SHA-256
`6ef5e43de1c2b05207859c7ae48e8738e61a02017bf3324c3a45e2f9ed92ff03`.
All 4,998 custom starts matched stock readback (3,999 pending-head,
999 empty, zero skipped or mismatched). Every start retired through
group 999. Minimum submission lead was 1,613 HUS, zero late. Both
channels reported 1,000 valid and 3 lost, and ISO teardown passed.
Timer target and readback host fixtures passed with ASan/UBSan.
No timer ownership transfer or replacement write was attempted.
The C3 retains this bounded encoded observation image.

### Component rearm through the native timer setter

Opt-in `C3_CIS_RE_SPLIT_HUS_TIMER_REARM` permits at most 64 post-start
timer decisions. The existing custom start must succeed. Deferred roots,
pending kick, mismatched installed timer routes, foreign heads, and
clamped targets retain the complete stock continuation. The qualified
branch computes the target for the next owned head or the empty sentinel
and calls the verified native HUS setter under the existing interrupt
exclusion. Stable compare/enable/sleep readback is required immediately
afterward. A failed post-write check traps before any second writer can
run. This test transfers no global HUS timer ownership.

The pinned ROM linker symbols resolved to `0x40001504` for stock rearm
and `0x400014cc` for the setter. Linked component rearm, target selection,
and readback helpers were checked in IRAM. The encoded-only C3 v0.4
build and app-only flash passed. ESP-IDF v6.1 commit
`fff9895c82d744c7237be8847347bdd1b07c6643`, image SHA-256
`85d60628154d268a85d0e2ae737498f793425f638ad39f98c9d8c6cced9bdf68`.

In the first ten-second run the component performed 52 confirmed next-head
writes and 12 confirmed empty disables. The remaining timer decisions
used stock. All 5,012 custom BIS starts across 999 groups had matching
timer readbacks and retired. Minimum submission lead was 1,611 HUS,
with zero late submissions or fallback starts. ISO teardown passed.
The capture checker requires both custom rearm branches, the exact
quota, and overall timer readback accounting. Synthetic missing-branch
and wrong-count receipts were rejected.

A fresh boot reproduced 52 next-head writes and 12 empty disables.
The second run accounted for all 5,015 custom starts and readbacks,
5,022 matched queue retirements, 1,610 HUS minimum lead, zero
mismatches or late submissions, and clean ISO teardown. Both runs
ended with 999 valid/4 lost on BIS1 and 1,000 valid/3 lost on BIS2.
No baseband fault or watchdog was observed. Serial was closed and
the C3 retains this bounded test image.

### Sustained component timer rearm

The opt-in timer rearm quota is configurable with
`C3_CIS_RE_SPLIT_HUS_TIMER_REARM_LIMIT`, default 64, maximum 21,000.
The ten-second qualification uses 7,000 for both start and rearm limits.
This changes the test quota only. Ownership checks, the verified ROM
setter, readback, and refusal rules are the same as the 64-write run.
The capture checker adds `--hus-rearm-all` to require a component rearm
receipt after every custom start. The earlier 64-write capture passes
the exact-quota check and fails the full-coverage check.

On ESP32-C3 v0.4 with pinned ESP-IDF v6.1 and the same nRF two-BIS
source, the ten-second encoded run completed component timer rearm
after all 5,006 custom starts in 999 groups. That includes 4,007
next-head targets and 999 empty disables. Every write matched the
hardware and sleep-mirror readback. All starts released, with 5,013
matched descriptor retirements, zero late submissions and 1,611 HUS
minimum confirmed submission lead. ISO owner teardown passed. BIS1
reported 999 valid and 4 lost, BIS2 reported 1,000 valid and 3 lost.
Image SHA-256
`d483f757232810aeec18cff06c9d6aadd9a92ca7401778dded030fbd613e6a15`.

A fresh boot repeated full coverage across 999 groups. All 5,021
custom starts and rearms confirmed and retired, including 4,022
head targets and 999 empty disables. The run recorded 5,028 matched
descriptor retirements, zero late submissions, 1,611 HUS minimum
lead and clean ISO owner teardown. Both channels repeated the same
final valid/lost counts. Neither run showed a BLE assertion or
watchdog. Serial was closed and the C3 retains the bounded encoded
test image. Stock still handles other rearm callers, deferred work,
and clamped targets. The native timer setter and radio programmer
remain in use.

The 30-second follow-up used the same encoded profile, with both
custom start and rearm quotas set to 21,000. On C3 v0.4 with pinned
ESP-IDF v6.1, the component started, rearmed, and retired all 15,107
jobs across 2,999 groups. All 12,108 next-head writes and 2,999 empty
disables matched timer and sleep-mirror readback. Descriptor retirement
count was 15,114, with no late submissions, minimum lead 1,611 HUS,
no controller faults, and clean ISO owner teardown. BIS1 delivered
2,998 valid SDUs and reported 5 lost. BIS2 delivered 3,000 valid SDUs
and reported 3 lost. Image SHA-256
`93a417fbe8e3f5989dd3069f592f0d85c9b31867015ea3929620517d8b57c8c8`.
Serial was closed. The C3 retains the bounded encoded test image.
No other activity family or concurrent ACL was exercised.
