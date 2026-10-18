# ACL/BIS coexistence audit — 2026-10-17

SDK/controller pin: ESP-IDF `fff9895c82d744c7237be8847347bdd1b07c6643`,
controller 51d9dfd, C3 revision 0.4. This audit changes no controller code.

## Findings

| Classification | Evidence | Consequence |
| --- | --- | --- |
| CONFIRMED | `c3_native_receiver_start_rx()` requires `acl_idle()` before opening RX. Discovery recovery/rearm also require idle ACL. | Current player deliberately excludes simultaneous ACL reception. |
| CONFIRMED | `c3_bis_handoff_prepare()` waits for all manager activity states to be zero; if not idle, it can call `ble_hs_startup_go()` via `c3_bis_handoff_controller_reset()`, only after ACL-idle and scan checks. | Existing startup/reset fallback cannot be retained for a live ACL session. Do not bypass the idle checks. |
| CONFIRMED | `c3_rx_owner.c:replacement_constructor()` creates the fixed `lld_test_env`, changes shared mode `0x60031000`/control `0x600310d0`, programs the mapper-selected activity record and inserts the scheduler object. | A scheduled object exists, but event-scoped restoration of shared state alongside ACL is not qualified. |
| CONFIRMED | `c3_radio_callback_probe.c:complete_owned()` and group release write zero to `0x600310d0` before arbiter removal. | Current completion is qualified only for the exclusive receive path; other activity ownership must be considered before sharing. Do not blindly replace this with guessed saved-register restoration. |
| CONFIRMED | Paired recovery reserves 9 ms per 10 ms interval. The reservation includes six audio opportunities plus BIG control in the two-BIS profile. | Only 1 ms remains outside the reservation; phase, event duration and setup/exit guards matter. Reservation is not continuous on-air TX/RX. |
| UNKNOWN | Whether event-scoped shared mode/control handling can preserve ACL with the current receive constructor/callbacks. | Need comparison with normal ACL start/end register consumers and scheduler dispatch boundaries. Shared addresses alone do not prove incompatibility. |
| UNKNOWN | Simultaneous ACL/BIS stability, loss rate, LLCP/security and power behavior. | No live coexistence claim or hardware no-go conclusion. |

The H4 source/archive evidence remains in `h4_timing_and_c3_peripherals.md`:
ISO software enters the shared controller scheduler. ISO-associated modem writes
are not evidence of an independent radio. C3 needs scoped ownership and timing,
not just an added FreeRTOS task or removal of its admission checks.

## Timing model

`tools/analyze_coexistence.py` enumerates ideal periodic phase orbits on an integer
microsecond grid. ACL occupancy is supplied by the caller; it is not inferred
from PHY or MTU. It ignores clock drift, scheduling jitter, variable ACL event
extension/retries, setup/exit time except supplied edge guards, and LL procedures.
It does not configure the controller or prove an ACL can negotiate the chosen
anchor/occupancy. Examples:

```sh
python3 tools/analyze_coexistence.py --acl-interval-us 30000 --acl-occupancy-us 500
python3 tools/analyze_coexistence.py --acl-interval-us 48750 --acl-occupancy-us 500
python3 tools/tests/test_coexistence.py
```

With 9 ms/10 ms reservation and no guards, a hypothetical 500 us ACL event at a
30 ms interval has 501 safe initial phases on the 10000-phase grid (9000..9500).
A 48.75 ms interval repeats eight phases across 390 ms; none keeps all events
outside that reservation. These results concern **every** ACL event fitting;
real controllers can miss some events, which needs separate supervision/loss
analysis. Even a 1 ms event at 30 ms has no slack before adding real guards.
Reducing the reservation may help, but does not resolve shared-state ownership.

## Read-only hardware check

C3 USB was reconnected; serial identifies BT MAC `3c:84:27:af:3d:ea` and the
existing continuous player. At approximately 14 seconds it reported 1199 valid
frames per BIS, zero lost frames/decode errors, recovered copies 11/5, nonzero
PCM peak 23876, I2S drops zero and one unchanged startup underrun. No assert/panic
was observed in this short capture. This is a BIS baseline, **not** coexistence.

Debian SSH worked; MT7925 hci0 was available with no connected devices. A short
LE scan did not report the C3 address, consistent with advertising suppressed
while playback owns the radio. Scan was stopped afterward. No connection was
attempted against an undiscoverable device; no firmware was flashed. Captures
remain outside Git. Serial is closed.

## Next experiment sequence

1. Recover shared control/mode ownership across normal ACL event start/end and
   compare with the replacement receive callbacks. Determine which operations
   are global startup actions versus event-scoped programming; use recovered
   call sites/offsets, not guessed register meanings.
2. Add a separate opt-in no-reset startup and activity allocator path that can
   refuse incompatible ownership without disturbing ACL. Preserve default
   exclusive playback and all queue-retirement checks.
3. Begin with one bounded, no-TX receive activity in a measured free ACL gap;
   trace arbiter start/end, ACL event counter, shared-state transitions and HCI.
   If no safe gap or retirement receipt exists, reject the experiment.
4. Then attempt one-BIS first-copy reception with a controlled central interval,
   progressing to recovery/two BIS only after shared activity handling is stable.
   Initial low-duty reception is an experiment, not a replacement playback profile.
5. Measure concurrent ACL+BIS over longer runs before BASS/Assistant control.

Do not turn off idle checks in the existing handoff, reset a controller holding
ACL, or resume advertising during exclusive RX merely to force a connection.


## Shared control follow-up and no-reset preparation

CONFIRMED static evidence from the same pinned C3 archive and revision-3 ROM:

| Location | Observation | Boundary |
| --- | --- | --- |
| Archive `r_lld_con_evt_start_cbk` +0x20..0x6a | Reads identifier +142, scales by 90, uses platform mapper slot +188 with argument 0x400, and updates per-link record counter at +80. Later constructs a scheduler-program record. | This is per-link programming; it does not establish shared control restoration. |
| Archive `r_lld_test_frm_isr_hack` +0x36..0x3a | Loads 0x60031000 and stores zero at +208 (0x600310d0), before its stop-state branch. | Our exclusive completion follows an actual stock test-path action, not an invented clearing operation. It remains unqualified alongside ACL. |
| ROM `r_sch_prog_ble_push` 0x40030d78..0x40030d88 | ORs queue index with bit31, then writes to 0x60031100 after filling a mapper-selected queue record. | A common BLE programmer exists. This write is not proof of test-control save/restore. |
| Archive `r_sch_prog_hw_reset_try` +0x16..0x3a | Reads 0x60031060, masks 0x20001; on nonzero branch sets bit31 of 0x60031000 and polls until clear. | Shared scheduler hardware recovery exists. Do not disable it or assign full status-bit semantics from this sequence. |

No direct 0x60031-base load was found in the inspected archive ACL start/frame
functions; indirect mapper/table calls remain, so this is not evidence that ACL
has no shared-register dependencies. No new private ABI or MMIO declaration was
added. ROM ELF SHA256:
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
Controller archive SHA256:
`2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
Disassembly stays outside Git.

Added default-OFF `C3_CIS_RE_HANDOFF_NO_RESET`. It disables **the fallback reset
inside handoff prepare**: after the existing bounded manager-idle wait, a non-idle
controller is refused with the plan and output clock untouched. It does not
remove the separately callable diagnostic reset helper, the ACL-idle requirement,
or the current constructor/control assumptions. It is not a coexistence switch.
The idle-ACL callback is now checked on entry as well, even when the raw manager
snapshot appears idle; it was previously checked only on the reset branch here
(and later before RX open).

`python3 tools/check_handoff_policy.py` compiles the actual task handoff source in
both reset-policy configurations against explicit OS/clock/host substitutes.
It checks busy ACL refusal before wait/reset/plan operations, already-idle success,
non-idle refusal without reset/plan/clock mutation under the new option, and the
existing default reset branch. This does not emulate controller hardware.
Default playback behavior is preserved when the option is OFF. A no-reset
non-idle failure is expected until activity release/ownership can be handled
without the reset; it is evidence to inspect, not permission to force reuse.


## Activity identity and native allocation follow-up

CONFIRMED current two-BIS recovery uses scratch/template radio record0 and seven
live program records1..7 (`c3_rx_param_probe_dual_specs/dual_backing`). Those
records are copied only after checking all `lld_con_env[0..9]` are NULL and each
logical state is zero. The job core also formerly restricted record IDs to1..N.
A normal ACL start derives its radio-record address from the link identifier
(times90); the earlier baseline used link1. Therefore removing only the ACL-idle
check could alias the current record1. This is a software ownership conflict,
not evidence that the radio cannot share events.

With eight configured records, the current scratch-plus-seven layout leaves no
additional independent record for ACL. Keeping that layout would need at least
nine records plus nonoverlapping assignments. SDK C3 Kconfig permits1..10 maximum
activities (help text estimates828bytes per instance). This is configuration
capacity evidence, not qualification of record8/9, a RAM measurement, or proof
that increasing the setting alone enables coexistence. Reducing the concurrent
record footprint is another route, requiring queue-lifetime analysis.

Recovered native free-slot boundary, without calling it or adding a prototype:

- `ip_funcs.o` relocations+0x4ac/+0x4b0 identify activity_free_get/free_set.
- Revision3 ROM get0x4002c5a8 scans manager records at stride68, statebyte64,
  against the configured count from platform optionsbyte13. It writes the
  selected index through its input pointer, zeroes24bytes at logical+40,
  initializes halfwords and clears a per-index MMIO word. It calls module-table
  entries+472/+512. Return0/7 follows in-range/exhaustion in the inspected body.
  Crucially, that body does not write a nonzero logical statebyte64.
- Archive PA-create-sync handler+0xde calls the slot through the verified IP
  table and passes a stack-byte address. After success it explicitly stores14
  at the selected logical record+64 (handler+0x100). This establishes a separate
  caller publication step;14 is evidenced for that PA operation, not a valid
  new custom activity type.
- ROM free_set0x4002c698 clears the per-index MMIO word and statebyte64, then
  tail-dispatches through IP+1780 with logical record+12. It is not a harmless
  bitmap operation. Other state/helper side effects and serialization remain
  to be recovered before reuse.

Thus activity_free_get is **not** a read-only query or, by itself, a reservation
primitive for our component. Do not call it from application/ISR code on the basis
of its name. Current zero-state checks also do not reserve records against later
native allocation; a coexistence path needs proper serialized publication and
release. No undocumented state value was invented.

### Component job mapping boundary

Added `c3_radio_jobs_prepare_mapped()` for explicit record IDs with an externally
provided allowed mask(bits1..9). It validates/stages only component-owned job
metadata; it does not allocate/claim logical controller state or access MMIO.
Existing legacy producers still validate their original1..N mappings and never
call this entry point. Callback token indices remain independent of radio IDs.
Zero/template0, duplicate/disallowed/out-of-range IDs, outstanding RX claims and
unretired jobs remain rejected transactionally.

A seven-job host test uses records2..8 while leaving record1 unused, exercises
program byte24, exact RX identity claims, EOF/native retirement and full group
release. This is an offline model of a possible layout, not proof those records
are free or mapped on the current eight-activity device. AddressSanitizer and
UndefinedBehaviorSanitizer pass. The live backing writers still hardcode1..7;
remapping them is deferred until native ownership is understood.

## Controller task dispatch and legacy signal conflict

The earlier allocator investigation already exists in `c3_activity_ownership.md`;
its allocator/helper conclusions are corroborated here, not new allocator ABI
coverage. Further publication evidence: archive extended-create-connection
handler calls IP+1196 with a stack-byte pointer at+0x1a4, then on its successful
path publishes request pointer at selected logical+0 and state5 at+64
(+0x23c/+0x24a). PA create-sync instead publishes state14. Neither is a generic
custom-radio ownership state. State values are procedure-specific.

A new task-dispatch audit found a conflict in an older diagnostic:

- SDK C3 `bt.c` declares vendor offload registration/post and uses signal0 for
  sleep/wakeup. Its local enum only lists signal0 and NUM=1.
- Archive `task.o` registration/process admit signals0 and1. Register directly
  stores the callback into the indexed pointer word; it does not reject a previous
  owner. Process tailcalls the selected pointer, with the parameter in a0.
- `btdm_controller_task` +0x160..0x16e dispatches event13 to platform slot+276;
  relocation+0x114 identifies `r_btdm_vnd_offload_process`.
- Crucially, controller task +0x1a4..0x1ae registers `coex_schm_process` as signal1
  on its coexistence-initialization branch. Signal1 is **not** unconditionally
  unused. This changes the safety assessment of our historical task-handoff probe.
- `task.o` exports `btdm_ol_task_env` as a12byte object. Register/process accesses
  establish the first two pointer words only. Remaining bytes are not interpreted.

The current player has TASK_HANDOFF_PROBE disabled, so this finding is not an
observed playback regression. No signal/table patch was executed on hardware.
The legacy diagnostic now depends on `!ESP_COEX_ENABLED`, with an explicit C
compile error for manually forced conflicting profiles. In admitted diagnostic
builds it additionally refuses ISR/no-task/repeated startup and any existing
signal1 callback before registration. Read/store is serialized on the single-core
C3 using a short critical section around the evidenced nonblocking registration
body. It preserves all occupied table entries and starts its logger only after
successful registration. This does not authorize using it alongside another
future owner, or establish safe native activity-allocation serialization.

Tests compile the real C3 source in three profiles (disabled/coex, enabled/coex
expected rejection, enabled/no-coex). Host substitutes exercise empty-slot
registration/post, occupied-slot preservation, repeated-start refusal and ISR
refusal, preserving adjacent raw table words. No controller code runs in tests.

The controller dispatch route still merits investigation: `btdm_rw_run` calls
`rw_schedule`; `rw_schedule` invokes module slot+644, relocation-confirmed
`r_rwip_schedule`; that body conditionally tail-dispatches module+260,
relocation-confirmed `r_ke_event_schedule`. This identifies a normal controller
execution path, not a new extension hook. Calling allocator functions from the
application owner task or commandeering an offload slot is not justified by it.
Next recover a bounded command/serialization boundary that preserves native
coexistence dispatch, then qualify activity publication/release in that context.

## Bounded normal controller-poll observation — hardware check

Added default-OFF `C3_CIS_RE_CONTROLLER_POLL_PROBE`. With the existing periodic
trace reader/drain enabled, it wraps the relocation-backed `r_rwip_schedule`
entry, delegates the stock no-input/ignored-return call exactly once, then can
publish one requested raw manager snapshot. No allocator call, custom command,
LLM state write, MMIO write or offload callback replacement is added. The existing
manager reader still validates pointers/ranges and returns at most20state bytes.
A snapshot is an observation, not a coherent reservation or ownership receipt.

The first installation attempt wrapped `rw_schedule`, but final disassembly showed
`btdm_rw_run` still called its same-object definition directly. Merely retaining
a wrapper symbol in the ELF was insufficient. Corrected the installation to the
module-table entry: `modules_funcs.o` relocation+0x284 references
`r_rwip_schedule`, whose inspected body consumes no input argument; its caller
ignores the return register. The observer uses that evidenced call convention.
Final ELF check reads the **actual linked bytes** in `r_modules_funcs_ro+0x284`
and requires the wrapper target, distinct from the stock ROM function. On the
flashed image: wrapper0x40381cf0, stock0x400014a4. No runtime table overwrite.

The trace has eight write-once preallocated records, no per-call allocation or
logging. A normal task drains records and rearms capture; an atomic four-state
request prevents rearming a producer still writing. ISR/cache-disabled/null-task
contexts skip observation while preserving the native call. Later captured tasks
must match the first handle. After eight publications the probe remains inert
apart from delegation/context gates. Task naming/logging occurs in the drain.
The initial version failed the target FreeRTOS include-order check; fixed include
order. Cache gating uses the SDK's `spi_flash_cache_enabled()` with an explicit
private spi_flash dependency. Both are build fixes, not radio behavior changes.

Reproduce configured opt-in build and link check:

```sh
idf.py -C examples/bis_player -DC3_CIS_RE_CONTROLLER_POLL_PROBE=ON build
# Use the active ESP-IDF Python environment (pyelftools):
python tools/check_controller_poll_link.py examples/bis_player/build/c3_bis_player.elf
python tools/check_controller_poll.py
```

CONFIRMED bounded hardware on C3rev0.4, USB MAC3c:84:27:af:3d:e8:
image SHA256 `16944ce85caac1d53e20785f14b4c73819d2bcf45c110332e7e2411fa6ec4cfc`.
All eight samples logged task3fcbc6f0, name`btController`, table3fcb7178,count8.
First raw state vector was allzero; the following seven were `07 00 00 00 00 00
00 00`. These samples occurred during startup/discovery, before BIS ownership;
no state7 semantic or concurrent ACL allocation is inferred from them.

In the same approximately22second capture, continuous playback subsequently
reached1800valid frames per BIS, lost0/0, recovered15/12, decode_errors0.
I2S pushed1803/consumed1801, drops0/errors0, startup underrun count remained1.
Nonzero PCM observed. Exactly eight sample records were logged, no assert/panic
seen. This qualifies the observation route and a short installed-probe playback
baseline, **not** activity publication safety or live ACL/BIS coexistence.
Capture/image copies remain outside Git; serial closed, probe image left running.

Host tests use real observer code with explicit OS/cache/manager substitutes:
stock delegation once per invocation, cache/ISR/null/foreign-task exclusion,
request gating, consumer rearm during an in-progress write, exact eight-record
quota and no further snapshots/log records. Warnings-as-errors, ASan/UBSan PASS.
The host check is included in the full receiver gate. Next sample across PA
release/BIS ownership, then qualify a bounded serialized command boundary and
its interrupt interactions before any logical activity publication experiment.

## Stopped scan state versus radio ownership (2026-10-17)

CONFIRMED static evidence: controller archive
`f_lld_scan_end_ind_handler_hack` at offsets0x4c..0x56 and0x13a..0x144 stores
state6 at logical activity+64 on scan-end paths. ROM `r_lld_scan_end` at
0xae..0xb8 frees the scan environment through module+272 and clears
`lld_scan_env`. These offsets refer to the pinned binaries, not a portable ABI.

CONFIRMED bounded read-only C3 observation after PA/scan release: logical states
06/00/00/00/00/00/00/00, scan_env NULL, arbiter+0/+8/+12 NULL, program
consumer/producer6/6, all16 entry valid bytes(+12) zero. Same result after the
existing approximately200ms wait. Thus retained logical scan configuration is
not itself proof of active radio ownership. It still must not be overwritten
using a guessed allocator state.

LIKELY: the all-zero-state requirement causes an unnecessary controller reset
in this exact stopped-scan case. Added a default-OFF candidate accepting only
this evidence-backed shape with a10ms second check, no ACL/link/test/PA ownership
and no pending scheduler entry. Host policy and classifier checks pass. UNKNOWN:
whether subsequent BIS construction and cleanup tolerate this warm state.
Hardware execution pending: selected port was C5, so esptool refused the image.

Lifecycle poll capture separately confirmed all eight tags on btController,
including post-reset/RX tags. It preserves native dispatch and provides no
command serialization or allocator ownership guarantee. Actual ACL coexistence
still requires record mapping/publication and event-scoped baseband ownership.

### Downstream HCI receive-test admission, 2026-10-17

CONFIRMED static chain in the pinned controller archive: relocation at IP table
+0x50c resolves to `r_llm_no_activity`. `f_hci_le_enh_rx_test_cmd_handler`
+0x10 loads that slot, +0x1a calls it, and +0x1c..0x1e selects status12
(Command Disallowed) when it returns zero. The constructor slot+536 is reached
only later at+0x66..0x6e. ROM `r_llm_no_activity` at0x4002b944 reads configured
count from platform getter+56/result+13, then logical table via p_llm_env+8,
stride68/state+64; any nonzero state exits with false at0x4002b972..0x4002b994.
Thus stopped state6 is sufficient to fail this stock gate even if no radio job
is active. No prototype, state write or global admission override was added.

LIKELY explanation of source-present no-reset stream-stage6 refusal: HCI RX
start is rejected before the replacement constructor. Existing stream receipt
does not distinguish listener, owner installation and HCI failure in its log.
Added task-side failure-only logging at those three boundaries, including
submit/confirmed/result and existing constructor counters. Hardware confirmation
is still required; do not describe the inferred live status as observed.
Any future bypass must be scoped to the owned experimental startup and preserve
ordinary HCI/ACL admission; globally returning true from no_activity is unsafe.

Live corroboration: failure-only RX-open log reports submit0 confirmed1
result0x810c0000 (RX-start event with status12); owner installation succeeded
but constructor step/acquired/completed remain0 and lld_test_envNULL. The
source-present no-reset path therefore reaches native HCI rejection before the
replacement constructor. Final linked handler additionally verifies the call at
f_hci_le_enh_rx_test_cmd_handler+0x1a and return+0x1c, IP-slot load+0x10;
link relaxation shifts later calls, so any caller filter must validate final
instruction bytes rather than assume archive-relative offsets are universal.

## Scoped native admission exception implemented, 2026-10-17

Pinned ABI evidence supports a no-argument integer-boolean wrapper: ROM body
4002b944 consumes no incoming arguments, returns0/1 in a0; the enhanced RX-test
handler branches on zero. Link wrapping installs the exception in the
relocation-backed r_ip_funcs_ro+0x50c entry; a final-ELF checker verifies actual
bytes, not symbol presence. Runtime arming validates handler+0x10 bytes
83a7c75006ceae842a848297b145 and limits caller return to handler+0x1c. Changed
binaries fail closed. Native function is always called exactly once first.

A fixed one-use atomic token is armed by the serialized owner immediately before
HCI RX-start19/2M, and disarmed on return. Only the observed btController task
may consume it, within100ms, with the same fresh stopped-scan/no-link/test/PA/
scheduler-idle predicate. Cache-off/ISR and unrelated callers retain stock
behavior. No allocation/logging in this callback, allocator call or state6
write. No other HCI receive-test submission is permitted during this internal
bootstrap window; this does not provide arbitrary concurrent host commands.

CONFIRMED bounded C3 result: no controller reset, successful audio reception
through998valid frames/BIS with zero lost/decode errors before stop, clean
BAP/frontend/native session retirement after10s. Final drain totals1002/1001
valid and1/2 missing include the stop boundary; no sustained zero-loss claim.
I2S underruns2 during playback,3 at stop, drops/errors0. This validates removing
the reset for this stopped-scan profile only. Static record mapping and shared
baseband ownership still prevent claiming ACL/BIS coexistence.

## Explicit backing identity propagation (2026-10-17)

Code audit found three remaining positional assumptions: dual backing lookup
used record i+1, tail packet metadata used job+1, and native tail-program byte24
used job+1. They now follow each spec.activity, including native logical-state
lookup, mapper offset0x400+90*ID and identity validation. Dual job preparation
now uses prepare_mapped; its available mask only reflects checked candidates,
not an allocator reservation. Default first job/factory still selects1..7.

A pure fixed snapshot validator checks all seven addresses and IDs before the
backing copy begins, including physical range overlap with the template and
other targets. Snapshot fields are component-owned, not a new native layout.
Native stride68/state64 and record stride90 remain the previously recovered
offsets. Existing14-halfword copy set is unchanged. No native logical state is
modified; ACL/link-idle guards remain. Next work is serialization/publication
and qualification of additional initialized records, not simply selecting2..8
while ACL is active. Host success cannot establish allocator exclusion.

## Allocation freeze and complete no-reset rearm, 2026-10-17

CONFIRMED ABI corroboration: linked allocator symbol40001348 jumps to ROM
4002c5a8. Archive implementation and ROM both receive writable output-byte
pointer a0 and return0(success)/7(exhaustion); exhaustion output equals count
from platform accessor+56/result byte13. IP table relocation+0x4ac targets it.
Selection initializes LLM+40..63, halfwords48/58=1650, clears MMIO
6003132c+4*ID, invokes module+472/+512, but does not publish logical busy state.
Calling this as a harmless reservation would corrupt existing backing.

Added default-OFF ACTIVITY_ALLOC_GUARD. During owned BIS it returns the native
exhaustion result through this allocation entry, with no native record/MMIO
initialization. Outside ownership it delegates exactly once. Acquire publishes
the freeze then checks an in-flight counter and repeats stopped-scan quiescence.
Sequentially consistent entry/recheck prevents an allocator slipping between
observation and freeze; an already entered allocator causes refusal. Owner-
matched release occurs only after confirmed queue retirement/HCI end/static
owner cleanup. Wrapper and atomic helper callees are in IRAM. No invented
logical busy value, free_set call, dynamic allocation or callback logging.

This is conservative exclusion of NEW allocations via IP+1196, not a per-record
reservation or proof every alternate allocation path is intercepted. No existing
activity is stopped by the guard. It still requires ACL idle; concurrent ACL
and arbitrary new host activities remain unsupported. Hardware tests observed
zero blocked allocation attempts; denial behavior is host-tested, not yet
exercised by a competing live HCI allocation.

Repeat test exposed a separate reset in c3_bis_reacquire: stopped player
advertising retained logical state1 alongside scan6. No-reset rearm now removes
its owned advertising instance using NimBLE ble_gap_ext_adv_remove (exact SDK
source declaration; returns EALREADY for unconfigured, rejects active). It then
uses the stopped-scan predicate twice10ms apart. Unknown/nonquiescent states
refuse under NO_RESET instead of resetting. Default reset policy is unchanged.
Two5s sessions subsequently started, retired, removed advertising configuration
and reacquired without any startup/reset log. Each ended501valid/BIS, lost0/0,
decoder errors0, clean1; second session recovery1/0. This is not ACL coexistence.

## Ninth record and record1-preserving dual mapping (2026-10-17)

CONFIRMED local SDK: BT_CTRL_BLE_MAX_ACT accepts1..10 and documents828bytes
per activity. Normal SDK configuration changed8->9 for these experiments, not a
manual backing-allocation patch. Read-only audit now covers every configured
record in dual recovery. Hardware reports count9, record8 at3fcbd2c8, ID0008,
logical state0; other logged initialization fields zero. The original1..7 map
then completed501valid/BIS with lost0/0 and clean retirement.

Added opt-in DUAL_RECORD_BASE=2, requiring nine activities, allocation guard,
dual recovery and first native ID2. Component mapping is2,3,8,4,5,6,7 for the
six audio opportunities/control. Record8 carries BIS1 third copy, not just an
empty control slot. Metadata/program IDs and native destination validation follow
the explicit specs. Default base1 remains1..7. Existing ACL-idle checks remain.

A normal-task witness captures all90bytes of record1 after allocation freeze
and compares after confirmed native radio cleanup, before guard release. Any
change fails the receipt and retains ownership. A byte of component ring metadata
now carries activity ID; normal task counts copied record8 payloads. No new
callback allocation/log or native layout. The witness proves memory preservation
only during this exclusive RX interval, not a live ACL or RMA/MMIO preservation.

CONFIRMED shifted-map tests: two5s sessions,501valid/BIS each, lost0/0, decoder
errors0, clean no-reset reacquisition, zero changed record1 bytes each. A separate
5s copy-counter test delivered499 copied payloads through record8, kept record1
unchanged and completed501valid/BIS lost0/0. This qualifies actual RX data use
of native record8 in the tested profile. Existing shared constructor mode/RF
changes and admission guards still prevent claiming ACL/BIS coexistence.

## Normal-mode constructor qualification (2026-10-17)

CONFIRMED: resolved rwip_rf+4 via archive initialization/module relocation,
linked module+488=40001408, and ROM target4002e074=ret. This specific retained
call is not an RF lifecycle mutation in the pinned image; other RF/coexistence
paths remain separate. See receive_constructor_reconstruction.md.

Default-OFF RX_CONSTRUCTOR_NORMAL_MODE removes constructor setters for mode
bit14/control bit27, refuses inherited test/stop bits, and adapts the first-start
format guard to require normal mode. ACL-idle, allocation, retirement and record
witness guards remain. No active ACL test is authorized by this result alone.

Host gate and all three link checks passed. Two consecutive5s live sessions
without controller reset each delivered501valid/BIS, decode_errors0, clean1.
Record1 changed_bytes0 both; actual record8 payloads499/500. Running snapshots
at198and398frames/BIS had lost0/0; final shutdown statistics had lost2/2 each
session, so this is not a claim of zero total missing frames. PCM peak1675
confirms nonzero decoded content. No observed panic/assert/watchdog. Native
stop/EOF still modify global mode/control; shared-radio ownership of those
operations remains the next blocker before live ACL/BIS coexistence.

## Global lifecycle changes and remaining admission boundary (2026-10-18)

CONFIRMED: normal-mode completion can omit its whole600310d0 clear in the
exclusive profile (two bounded sessions501/502valid per BIS, lost0/0, clean1).
The next image additionally reconstructs retired-only HCI stop without mode14
or control-register writes. Its first two5s sessions delivered501valid/BIS
and clean1 each. Completed stop count2, bad0; mode0010070f unchanged and
control0 unchanged across each stop. Completion omission count1002, every
observed value0. This does not qualify the behavior of nonzero control values
or a live ACL. See validation for shutdown-count artifacts and follow-up.

The native initial IP+540 ROM pointer is overridden by ble_dtm_funcs_reset
with archive stop_hack. Archive and ROM differ in control-clear placement;
reconstruction follows the archive's inactive branch with exact call-site
arguments. Original active branch is not used for component static ownership.
Unrelated native test environments still use the saved stock handler.

First-event normal mode now omits its redundant mode write and refuses an
unexpected test-control bit27 instead of clearing it. Packet-triggered bit26
stop additionally verifies its exact queue-head token and the dispatched owner;
timer stop retains its existing queue-head/event ownership gate. Bit26 remains
a required owned hardware end request, not an unscoped task-side stop.

UNKNOWN / next experiment prerequisites: existing ACL identity must actually
match the backing excluded from the BIS map. Keeping idle record1 unchanged
does not prove a newly connected ACL will use1; allocator/advertising order can
change identity. Existing all-link-idle admission and allocation predicates
remain. The90-byte idle witness cannot be reused unchanged for live ACL state,
whose native counters/queue fields legitimately advance. Recover and validate
a coexistence admission/ownership snapshot before relaxing those guards; do not
turn the idle witness off and assume memory separation. Reservation remains9ms
per10ms, so collision/timing qualification is still separate work.

### Next shared-RX qualification (2026-10-18 code audit)

The owned drain in c3_radio_callback_probe.c uses the native descriptor checker
with an explicit activity ID, then the native free function. The checker tap in
c3_dtm_probe.c retains the native result and captures component metadata only
inside the matching owned callback. Global cursor is p_lld_env+216, extent10,
descriptor stride20. The component claim tracks token, cursor and activity;
retirement observes the cursor advancing exactly once. Pool-size preparation
only reads p_ble_util_buf_env+440 and sets component copy limits.

These checks are necessary but not hardware proof of safe mixed ACL/BIS drain.
Before overlap, verify the native checker rejects a foreign activity at the
shared ring head without advancing it; then verify native ACL callbacks retain
check/free ownership while component tokens are pending. The free wrapper always
calls native free and only observes a component receipt when a claim exists:
therefore a component claim must never span an unrelated native descriptor free.
Keep the startup/program idle guards until this ordering is qualified. Do not
replace native check/free with fabricated descriptor layouts or global resets.

## 2026-10-18 — Shared descriptor check/free boundary

CONFIRMED by instruction data flow in both pinned implementations:

- ROM `r_lld_rxdesc_check`4002022c reads consumer env+216, maps EMI1000,
  uses ten20-byte records, checks head+0 bit15, compares `(halfword+12)>>11`
  with incoming a0, then returns `1-(halfword+2>>15)` only on a matching tag.
  The mismatch edge400203b0 returns0 at40020292 without consuming the head.
- Archive lld.o `r_lld_rxdesc_check`+174..1aa has the same comparison and
  return, with an explicit boolean mask at+7e. This is not inferred from names.
- Both first inspect env+257. When zero, the checker calls IP+256, may advance
  producer env+217 modulo10, store a buffer at descriptor+18 and clear bit15
  on that producer record. Therefore the complete checker is NOT a read-only
  predicate, even when the requested activity does not match the ready head.
- Archive `r_lld_rxdesc_check_hack` forwards activity in a0 to that checker,
  then conditionally calls `lld_le_pkt_err_set(activity,consumer)` only if the
  checker returned true and its private enable byte is set. That wrapper also
  must not be assumed side-effect-free on a positive result.

Added a default-OFF passive ring probe. Mapper188 is checked against40000ccc
and called once at task initialization; callbacks read only the cached200-byte
ring and env offsets216/257, and append compact before/after records. Native
check/free calls are forwarded once. A task drains/classifies records. The64
record ring deliberately drops observations on overflow; counts are samples,
not a complete packet census or proof that no foreign packet occurred.

A bounded extra-check experiment was built, but no trial executed: its required
nonzero env+257 gate was not observed on eligible ready descriptors. Removed
that unexercised extra-call path; no native flag was forced to manufacture it.
The activity mismatch behavior is statically confirmed but not yet a live
mixed-ACL/BIS qualification. Ordinary BIS and ACL observations are sequential.

The audit also found a receipt ambiguity: the descriptor-free wrapper used
only the saved token/cursor when crediting component retirement. Added an exact
callback-context predicate (in callback, same generation token, pending native
job in QUEUED/FINISHING, same claimed cursor). A foreign native free is still
forwarded normally but cannot consume the BIS claim; ambiguity retains the
claim and increments the existing bad-retirement counter. Host cases verify
foreign callback, wrong cursor/token, null pool and EOF FINISHING behavior.
This closes a potential false receipt; it is not evidence that such a collision
occurred in playback and does not enable ACL/BIS overlap.

## 2026-10-18 — Native refill closure and live foreign-ID check

CONFIRMED: IP+256 relocation names `r_ble_util_buf_rx_alloc_in_isr`.
ROM4000322e..2a8 and the relocation-bearing archive body enter the existing
OSI critical section, pop module+64 (`r_co_list_pop_front`) from
`p_ble_util_buf_env+8`, leave the critical section, and return the node's
halfword+4 EMI offset after mapping validation. A null list returns0. No heap
allocator is called in this inspected path. This is the controller's existing
fixed RX pool, not a proposed new allocator or proof about unrelated helpers.

The earlier no-refill-only test was unnecessarily restrictive for a normal
native checker invocation. New default-OFF `RX_RING_RECHECK` verifies the
installed allocator/list-pop/mapper targets, then makes at most one extra native
check per activity in ISR context under a nested supported critical section.
It supplies a different activity ID, never frees or writes a descriptor and
allows native fixed-pool refill to retain its usual behavior. Ten dedicated
result slots publish records independently of the lossy passive trace ring.
Unexpected result or head change disables further trials. This is an active
native-function diagnostic, not a purely passive probe.

CONFIRMED hardware: activity0 scan, audio activities1/3/4/5/6/7, and ACL2 all
returned0 for a foreign ID; consumer, producer, head/status/tag fields stayed
unchanged in each trial. Both diagnostic images completed BIS retirement and
then maintained the Debian ACL. Control activity8 had no eligible received
packet and is not covered. These are sequential role tests, not simultaneous
ACL/BIS proof; refill pointer/list behavior under actual mixed load remains
separate qualification.

BIS claim retirement now happens solely in `owned_rxdesc_free`, called by the
owned drain. Snapshot/native-free/receipt is serialized in a short critical
section. The global native free wrapper only delegates and optionally observes;
it cannot retire or otherwise alter a component claim. This strengthens the
previous callback-context guard against a foreign free while a claim is pending.
Full mixed-interrupt timing is still UNKNOWN; no startup/program idle guard was
removed by this change.

## ACL start follow-up

The earlier direct-base-load observation is narrower than the complete ECO
callback: it computes indexed MMIO addresses via a shifted constant. See
[ACL start ownership](acl_start_ownership.md) for the corrected instruction
evidence, independent arbiter/radio identity model and new read-only timing
capture. No live guard was relaxed.
