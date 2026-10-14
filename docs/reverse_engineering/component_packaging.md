# Reusable receiver component

Current target: ESP32-C3 revision0.4, IDF
fff9895c82d744c7237be8847347bdd1b07c6643, controller51d9dfd.
This is an experimental controller extension; compatibility with other binaries
has not been demonstrated. Do not transplant undocumented entry points across
versions solely because symbol names match.

## Component boundaries already available

- `c3_bis_acquisition`: one fixed object, initialization/startup and owner lifecycle helpers.
- Component GAP publication, fixed queues, parsing/selection and resident drain task.

- `c3_native_receiver_client`: fixed application storage/callback adapter and
  transparent OUTPUT path admission using actual SDK types.
- `c3_native_receiver`: owner-task attach, announcement, sync, configuration,
  frame delivery, poll, disconnect and clean detach.
- `c3_bis_receiver_owner` / service: fixed lifecycle adapter, start/stop/rearm,
  failed-ownership retention.
- `c3_bis_handoff`: selected transport/BASE/plan refresh transaction and qualified
  controller clock rebase after exclusive acquisition release.
- `c3_adv_sync_assembly`: task-owned report fragmentation and sync-epoch rejection.
- Existing scheduler/baseband, copy recovery, SDU delivery and codec modules.

## Remaining extraction

The baseline still owns whole BIS receive-session/radio/decode wiring, application
ACL-idle/restart hooks, optional diagnostic observers and metrics, and integration
with the native receiver lifecycle. Acquisition callbacks, queues, parsing,
selection, static drain startup and owner adapters are now component-owned.
A minimal separate application and production configuration/version guards still
need implementation before this is a drop-in receiver in another project.

## Application contract

Initialize caller-owned address-stable storage on the owner task. Receive data is
borrowed for callback duration. Copy encoded frames to a fixed queue if needed;
decode/playback belongs in normal task context. No callback allocation or logging.
Do not free/reuse storage until clean detach. A failed retirement retains state
for investigation; it is not permission to restart the radio.

## Packaging completion gates

1. Minimal application only initializes NimBLE, selects source, supplies callbacks,
   and runs the component owner entry point.
2. No test-probe functions linked in the normal receiver build.
3. Component contains all undocumented declarations and ABI requirements.
4. Validate expected controller/IDF evidence before enabling experimental backend.
5. Build and reacquire two differently configured streams without reset.
6. Document compile options, fixed-memory costs and unsupported native API calls.

Native `esp_ble_iso_common_api.h` interoperability is the final goal, not a claim
that every native function currently works. One unencrypted/unframed BIS with
10ms frames/2M and three copies is the working subset. Tight spacing for200-byte
payloads, decoder optimization and I2S remain deferred.

## Pending request storage
`c3_bis_sync_request_t` is a zero-initialized fixed mailbox for selected address/SID. Publish and take do not wait or allocate. Reset only with producer and consumer excluded. Acquisition cancellation, pause receipts and GAP execution remain caller-owned. Hardware migration passed stereo-to-mono reacquisition on2026-10-07; see sync_mailbox_hardware evidence.

## Acquisition owner storage
`c3_bis_acquisition_owner_t` groups the host/receiver shared atomics and fixed
pending request. Applications allocate one static instance before task startup.
The object must remain address-stable until host producers, logger/drain and
receiver owner are all stopped. `c3_bis_acquisition_owner_state()` returns the
borrowed cancellation view; NULL produces a view rejected by existing validation.
Do not memset/reset the whole owner during operation. GAP publishes sync status;
logger/drain owns reset/pause receipts; receiver owner serializes handoff,
cancellation and recovery. Callback error/report counters remain diagnostics.
This extraction moves the state definition, not the GAP event dispatcher or task
creation; those are the next packaging boundaries.

## Periodic report publication
`c3_bis_periodic_reports_t` owns four fixed255-byte records and SPSC indices.
`c3_bis_periodic_reports_publish()` copies a public NimBLE periodic report into a
free slot, recording caller-supplied sequence, epoch and ESP timestamp. Full queue
increments dropped without overwriting unread data. Missing borrowed data sets
copied=0 so task assembly rejects an incomplete local copy. Sequence must advance
for every callback, including queue drops. The GAP host is the single producer;
the acquisition drain is the single consumer. Drain loads head with acquire,
parses/logs the record, then releases tail. Quiescent reset may discard the queue
by advancing tail to head. The callback wrapper, extended-report queue and drain
task are still in the baseline. API definition is based on public NimBLE fields.

## Extended announcement publication
`c3_bis_announcements_t` stores four fixed announcement records.
`c3_bis_announcements_publish()` copies public NimBLE EXT_DISC metadata and
complete AdvData up to192 bytes. Longer, missing or fragmented data produces
copied=0, retaining the existing selection policy. Queue overflow increments
dropped without overwriting unread records. GAP host is sole producer, logger
sole consumer. Reset/discard requires producers excluded. This does not add
extended-AdvData reassembly or broaden source admission. The baseline now owns
only callback routing/counters for publication, but still parses/selects in its
logger and performs acquisition orchestration. Compile gate remains the existing
PERIODIC_SYNC_TEST configuration pending packaging simplification.

## Periodic sync event adapter
`c3_bis_gap_sync_t` binds one fixed acquisition owner and periodic queue, with
atomic status/report counters. `c3_bis_gap_sync_event()` handles public NimBLE
sync/report/lost events. It queues the optional native GAP snapshot before sync
publication, resets report sequence/increments epoch on successful sync, and
marks lost-sync recovery pending without performing recovery inside the callback.
Caller must bind pointers before host startup and keep them alive through clean
shutdown. The logger still owns quiescent reset, parsing and request execution.
`sync_epoch`/`fragment_sequence` now reside in the acquisition owner object.
The adapter retains the existing c3_sync_probe establishment integration; this
name represents the recovered acquisition backend, not a removed dependency.
No logs, allocation, cancellation or scheduler insertion occur in the adapter.

## Scan callback policy
`c3_bis_gap_scan_event()` shares the fixed callback context, now including an
announcement queue and extended report/candidate counters. Normal selected-source
mode publishes records only; the drain task parses IDs and requests sync. The
optional existing first-candidate diagnostic mode retains its three-attempt gate
and fixed pending mailbox. `sync_attempts` now belongs to the acquisition owner;
logger/drain increments/resets it. Both example GAP callbacks are thin wrappers.
Controller commands, task-side source selection and drain lifecycle are still
external. This does not add a generic full NimBLE GAP dispatcher.

## Drain acquisition control
`c3_bis_acquisition_drain_poll()` runs only on the sole acquisition drain task,
with fixed references to GAP context/queues and report assembly. It processes
quiescent reset requests, pause receipts, recovered controller candidate drain,
pending public CreateSync, and post-establishment scan cancellation. Error and
scan-cancellation state live in its fixed object. CreateSync registers the
component sync callback with the same address-stable GAP context; the example
no longer supplies that callback. Existing reset gates and command behavior are
preserved. The function itself adds no waits/allocations, but invokes retained
host/controller functions in task context; it is not an ISR API. Parsing,
selection, diagnostic logging and task creation remain in the example. This is
an incremental extraction, not a complete independent acquisition service.

## Task-side parsing and selection
`c3_bis_acquisition_parse_report()` runs on the sole drain task while its periodic
queue record is borrowed. It performs epoch-aware assembly, pairs complete
AdvData with recovered BIGInfo, and offers BASE to the existing candidate gate.
False means no complete pair and preserves result outputs. Candidate storage is
written only for ACCEPTED, as in the underlying candidate API.
`c3_bis_acquisition_select_source()` parses complete announcement AdvData, applies
the existing runtime source filter, acquisition-enable gate and retry policy,
then publishes the fixed request. It returns parsed ID and selection receipt for
optional application logging; it issues no controller command. The example still
iterates queues, releases tail and logs result records. Poll/parsers must share
the same sole drain task; no concurrent reset/parse calls are supported.

## Queue-drain service and optional observers
`c3_bis_acquisition_drain_records()` snapshots each queue head, processes at most
four current records, parses/selects even when observers are NULL, and releases
tail only after parsing and optional observer return. Sole drain task only; poll,
parse and reset cannot run concurrently. Report/announcement observers precede
parsing as existing diagnostics did; candidate/source observers follow parsing.
All record/result pointers are borrowed for callback duration. Observers must not
reenter lifecycle/reset/drain or retain pointers. Logging is permitted here in task
context, but lengthy observers can overflow queues and should be omitted in the
minimal application. The example now supplies logging observers and task metrics,
not parsing/queue iteration. Static task startup and scan-start wiring still need
extraction. Diagnostic payload throttling now samples task time per observed
record rather than once per drain iteration; RF scheduling is unchanged.

## Resident static acquisition task
`c3_bis_acquisition_task_start()` creates the fixed component task once, with the
baseline20ms cadence, idle+1 priority, static TCB and StackType_t[2048] backing;
2048 is passed unchanged to IDF task creation (do not assume upstream FreeRTOS
stack-depth units). Optional metrics tick and observers run in the drain task.
Their context and all referenced storage must remain address-stable. Repeated
start with the same drain/context/tick reuses the task; observers are copied on
first creation and not rebound. Call start from one serialized caller. No stop/
delete API yet: task remains resident while acquisition is disabled, processing
reset/pause receipts between sessions. Failure sets task.failed, disables
acquisition and suspends; do not resume/reuse without analysis. The baseline now
supplies optional logging/metrics, while component owns task creation and loop.
Scan-start wiring and whole-receiver startup/session adapters remain outside.

## Acquisition startup entry point
`c3_bis_acquisition_start()` validates task/host state and address type, enables
acquisition, starts/reuses the resident fixed drain task, and starts the existing
passive1M extended scan (interval0x20/window0x10, duplicate policy supplied by
application). It registers the component callback with fixed GAP context directly
through public NimBLE API. This replaces the native parameter-only scan wrapper
for this acquisition path; its effective radio parameters are unchanged.
Returns NimBLE status; task startup failure disables acquisition and returns EOS.
`scan_started` lives in task storage; existing recovery/rearm clears it after
confirmed old scan/PA release. Scan-start failure does not automatically cancel
or release unrelated host activity; owner must retain its existing lifecycle
checks. Normal selected-source behavior still parses announcements in the drain.
Both GAP callback registrations are now component-owned. Whole BIS session/radio
handoff/decode orchestration and minimal app packaging remain incomplete.

## One fixed acquisition instance
`c3_bis_acquisition_t` aggregates owner, queues, assembly, callback context, drain
and static task. Application zero-initializes it, calls `init()` once before host
startup, then `begin()` after NimBLE synchronization. Internal pointers are bound
inside init; begin validates address-stable self-references. Copying/reinitializing
an active instance is invalid. There is no teardown API for the resident task.
Internal fields remain exposed for transitional owner/diagnostic adapters.

Measured C3 ELF static symbol size is0x12c8 (4808bytes), including queues and task
storage, excluding controller/codec/other receiver pools. Source evidence in
FreeRTOS-Kernel/portable/riscv/include/freertos/portmacro.h defines portSTACK_TYPE
uint8_t and StackType_t accordingly; tasks.c uses depth*sizeof(StackType_t).
Therefore this target's StackType_t[2048] is2048bytes; there is no inferred extra
6KiB stack to reclaim. This supersedes uncertainty about stack depth units for
this exact target/toolchain, not a portability guarantee.

## Owner-instance lifecycle helpers
`cancel_owned`, `release_owned`, `recover_owned` and `rearm_owned` validate the
fixed instance bindings and invoke the existing receipt-based procedures.
`disable` is publication policy only, not cancellation. `prepare_rescan` checks
host synchronization, inactive scan, released PA, false sync-established receipt
and no task failure before clearing scan-start cache. Caller remains responsible
for serialized owner operations and excluding new ACL ownership when using idle
snapshots. Baseline uses these APIs for handoff and post-RX rearm; cancellation
and lost-PA paths still require targeted requalification after their migration.
Usage sketch and lifetime constraints: acquisition_usage.md.


## Native client lifecycle
Client attach/retire are now component-owned. Both validate active fixed client
and callback self-reference. Retire refuses an unconfirmed radio-clean receipt
without mutating attachment and retains it on data-path error; otherwise emits
disconnection and calls receipt-gated detach. Baseline retains diagnostic counts
and discovery/host-wait orchestration. No whole-receiver start API yet.
Hardware stereo→mono reacquisition passed (20261007_native_client_lifecycle).


## Discovery readiness orchestration
Component begin_ready now owns the bounded host wait, acquisition begin and
active-scan confirmation used by native session preparation. The application
still attaches first (allowing optional diagnostic setup before discovery),
then calls this API. Fixed observers/context remain resident-task lifetime bound.
Remaining major extraction is the radio/decoder run path; this API does not
replace or retire radio events and is not a whole receiver startup function.


## Fixed decoder session
c3_lc3_session now owns mono/stereo lifecycle and full-SDU decode selection,
including stereo splitting and PLC. Baseline diagnostics still access backing
fields. Hardware stereo→mono transition passed; radio orchestration remains in
baseline. See decoder_session_usage.md for task/storage/borrowed-PCM contract.


## Receive stop policy
c3_bis_rx_policy evaluates application stop, termination, map failure and local
silence timeout in that priority order. Inputs are copied task-side facts, with
esp_timer microsecond timestamps. Invalid/backward/future clock facts stop the
session conservatively. Audio can precede loop-begin time slightly during startup;
that is accepted if it is not future/negative. Zero timeout disables silence.
The function performs no logging, allocation or controller writes. Baseline still
advances the BIG control watch and invokes radio retirement; this extraction does
not constitute an independent full radio-session implementation.
Boundary/priority tests: tests/test_bis_rx_policy.c, clang ASan/UBSan on macOS.


## Ordered radio open
c3_bis_rx_open now owns listener→static owner→confirmed HCI bootstrap ordering.
Live baseline retains partial ownership on failure. Probe/SDU setup and teardown
composition remain baseline-owned. See radio_session_usage.md for prerequisites
and receipt semantics. Stereo/mono gate20261007_rx_open passed.


## Confirmed radio finish
c3_bis_rx_finish now composes HCI end, producer drain, SDU worker stop/final
consumer drain, sink release and listener removal under prior event-retirement
receipt. Baseline retains decoder on false. Hardware stereo/mono reacquisition
passed20261007_rx_finish. Complete profile/acquisition/session composition and
standalone example remain pending; no claim full packaging is finished.


## Cold receive preparation
c3_bis_rx_prepare owns BASE/profile admission, receive timing/configuration,
backing inventory and trace reset. Live BASE-required baseline uses it. Hardware
stereo/mono transition passed20261007_rx_prepare. Complete stream-selection and
session composition remain in baseline; standalone packaging is not complete.


## 2026-10-07 — component owner service entry
Added c3_bis_receiver_owner_run(mode,max_sessions,wait_start), dispatching existing
automatic/until-stop/controlled service with owner backend checks. Baseline uses
component entry instead of accessing its backend field. Same caller task/context,
no new tasks/allocations/radio timing changes. Build/header/verified flash PASS;
two-stream callback/reacquisition gate running. This is service composition only:
backend discovery/radio callbacks and BLE startup still supplied by baseline.
Do not describe this as fully standalone official-example-compatible component.
Previous mono4.53% loss had0late/decoder errors and occurred through stream;
cause UNKNOWN. Repeat comparison performed with same RF configuration.

### Component owner entry result
CONFIRMED IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd/C3rev0.4:
stereo457valid/2lost then mono698valid/1lost;0late/decoder/completion errors.
Official BIGInfo callback sync rc0 twice; native callback counts agree.
Both clean, all3slots/source-loss reacquisition verified; no reported faults.
Sources stopped/serial closed. Evidence20261007_owner_entry_{c3.log,host.log,summary.json}.
Mono loss0.143%, versus prior4.532%; high loss not reproduced on this run.
Cause remains UNKNOWN; this is not proof the quality issue is fixed.
Next move whole session composition/backend callbacks out of baseline while
preserving timing/ownership receipts; no further playback sync work now.


## 2026-10-07 — native session startup and rearm extraction
Component c3_native_receiver_session_begin owns ordered attach, optional
after-attach observer, host-sync wait and discovery start. Stage/raw NimBLE
status returned; failed stages retain ownership. Application supplies fixed
client/acquisition and observation pointers; no retained config pointer/tasks
or dynamic allocation added. Baseline metrics stay application diagnostics.
Acquisition now owns advertising-release-before-reset receipt via
rearm_advertising_owned; only caller-owned instance0 supported. Confirms host
inactive before existing rearm/reset. Baseline removes duplicated sequence.
Build/header/flash hash verification PASS; two-stream hardware gate running.
Full handoff/RX session and decoder diagnostic composition still in baseline;
no claim complete extraction or unmodified official example operation.

### Session extraction hardware result
CONFIRMED IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd/C3rev0.4:
stereo429valid/2lost then mono586valid/2lost. Component discovery rc0 twice,
standard BIGInfo sync rc0 twice; callbacks match. Both clean/all3slots reacquired,
no decoder/completion errors or reported controller faults. Sources stopped and
serial closed. Evidence20261007_session_extract_{c3.log,host.log,summary.json}.
Next extract complete radio handoff/receive-session composition and remove native
backend dependence on codec test configuration for plain ISO receiver examples.


## 2026-10-07 — grouped radio session / payload-only work
Added codec-independent c3_bis_rx_session_run: loop, stopping, receipt clear,
retire, HCI end, final worker deliveries and listener release. Returns stage/
finish receipts; retains unconfirmed ownership. Baseline qualified live path
uses it; legacy diagnostic branches preserved. No RF timing/ABI changes.
Added opt-in NATIVE_PAYLOAD_ONLY: standard SDU dispatch retained, skips decoder
open/decode/close; rejects I2S mode. Actual codec dependency removal remains:
legacy LC3_RX_TEST flag selects SDU-worker wiring and codec sources still build.
Playback and payload-only target builds/header PASS. Playback flashed verified,
two-session gate running; payload-only hardware gate next.

### Radio session composition hardware result
CONFIRMED stereo412valid/0lost then mono535valid/0lost; matching callbacks,
standard BIGInfo sync rc0 twice, clean source-loss/all3slot reacquisition.
0decoder/completion errors/no reported faults. Sources stopped/serialclosed.
Evidence20261007_radio_session_{c3.log,host.log,summary.json}.
Payload-only target built/flashed hash verified;20second encoded SDU gate running.
Next compatibility concern: native client currently auto-opens data path before
application connected callback; official example opens its own path. Preserve
legacy behavior while adding application-owned path setup, then test it.

### Application-owned data path hardware result
CONFIRMED IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd/C3rev0.4:
stereo322valid/1lost then mono655valid/1lost. BIGInfo sync and application
connected output-path setup rc0 twice. Native counts match;0decode/completion
errors, both clean/all3slots reacquired; no reported controller faults.
Sources stopped/serialclosed. Evidence20261007_application_path_{c3.log,host.log,summary.json}.
Reconnect harness checks application path rc markers when present, syntax PASS.
Listening image restored and qualified; payload-only artifact separate at0x10000.
Next fully standalone backend startup/discovery/channel selection and remove
remaining build-time codec-test coupling. Full IDF example compatibility pending.


## 2026-10-08 — encoded-only codec dependency removed
Payload-only mode selects the SDU worker without LC3_RX_TEST; BASE admission is
independent of decoder setting. Dependency scan exports C3_CIS_RE_PAYLOAD_ONLY_BUILD
from project CMake into IDF's early separate process. No esp_audio_codec component,
LC3 source or codec symbol in this build (compile_commands + nm verified).
Encoded delivery/recovery uses original radio/worker pipeline, no mock codec.
Diagnostic zeros replace only absent decoder statistics. Radio copy counters now
run before decoder. See payload_only_usage.md for external-project property.
Independent host/startup/backend example wiring still pending.


## 2026-10-08 — static service task boundary
c3_bis_owner_task_start(entry,context,priority) creates one static4096-byte task.
Application supplies an address-stable backend entry; native common registration
and all subsequent relay/radio callbacks initialize/run on the new task. Main
returns after launch. Terminal CLEAN/FAILED state and stack are retained; service
sessions reacquire internally, task itself cannot be restarted. No new heap task
allocation. This does not supply NimBLE/NVS startup or remove the remaining
baseline handoff/radio-profile wiring; official common_init is still restricted.


## 2026-10-08 — acquisition handoff and native profile composition
c3_bis_acquisition_handoff_run owns progress opportunity, before/after PA-release
bridges, release receipt, snapshot refresh, sync receipt clear and existing
controller-time/reset preparation. Native application bridge requests BIG with
public API; no codec exists in handoff module. Result stage retains ownership
failure location; caller must not blindly retry/reset. Existing250ms/40000hus
settings preserved. Hardware stereo/mono handoff gate passed.
c3_native_receiver_prepare_profile owns accepted-pending-BIG admission, existing
BASE/radio profile/backing preparation and native transport configuration. It
rejects missing/connected/configured ownership before radio backing operations.
Profile output commits only on success; radio backing may need retention on
failure. Probe and legacy branch keep previous standalone calls. No RX start or
codec calls. Application still manages decoder, I2S and diagnostics and supplies
bridge/profile workflow; full stock common_init startup remains pending.

Both composed entries qualified in playback and codec-free stereo→mono transport
gates (20261008_component_profile and20261008_profile_encoded). Stackfree1200/1876.


### 2026-10-08 — component native RX bootstrap
The component now composes admitted native BIG state, host/ACL guards, read-only
probe initialization, fixed SDU worker startup, raw payload sink installation and
existing radio open. `c3_native_receiver_start_rx` returns a stage receipt and
partial worker/listener/radio ownership on failure; callers must retain that
state for analysis rather than blindly reset or advertise. READY is stage5.
No decoder or scheduler ABI changes. Playback and codec-free builds and official
header contract check passed. Playback stereo→mono gate passed:575 valid/2 lost
then565 valid/9 lost;161 SDUs recovered through later copies, all three slots
reacquired, no decode errors or reported controller faults. Owner stack free1184
bytes. Evidence:20261008_native_rx_bootstrap_summary.json. Short gates do not
qualify production loss rate. Encoded-only gate follows before artifact refresh.
Remaining work includes raw sink/control/run integration and independent official
example startup; restricted common_init does not start the entire backend.


Final native RX bootstrap encoded-only gate CONFIRMED:341 valid/0 lost then
703 valid/1 lost;148 later-copy recoveries, decoder absent, READY5 twice, all
three slots reacquired, no reported faults. Evidence:
20261008_rx_bootstrap_encoded_summary.json. IDF fff9895c82d744c7237be8847347bdd1b07c6643,
controller51d9dfd, C3rev0.4. Both artifacts refreshed; hashes in playback_manifest.
Playback image restored after gates. Full example bootstrap and remaining raw
sink/control integration remain UNKNOWN/unimplemented; no conformance claim.


### 2026-10-08 — task-side control supervision extraction
CONFIRMED: c3_bis_rx_supervise composes existing CSSN control-watch timeout and
stop policy without radio mutation, logging or allocation. Application retains
map-failure side effect and diagnostics; precedence remains application stop,
termination, map fault, clock, silence. Host assertions cover uint16 counter
wrap, six-event boundary, stop/termination suppression, silence and NULL input.
Evidence: notes/evidence/20261008_rx_supervision_test.c. Playback and encoded-only
builds pass. IDF fff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd.
No fresh hardware test or flash: installed revision0.4 playback artifact remains
the preceding hardware-qualified RX-bootstrap image. No crashes observed in
host tests; hardware behavior of this refactor remains UNKNOWN until live gate.
Next: live gate, then further raw payload/control integration and official API
startup composition. No new undocumented declarations or scheduling changes.


### 2026-10-08 — reject repeated RX bootstrap before probe setup
CONFIRMED by source: worker start rejects active worker or undrained output, but
previous composed startup called probe initialization first. Added existing
c3_bis_sdu_task_restart_ready guard at HOST stage before probe initialization.
This preserves partial worker ownership on repeated startup; no automatic reset
or rollback. Readiness uses stopped/output indices atomically, and startup is
serialized by existing receiver owner. No undocumented ABI or RF changes.
Playback/codec-free builds, header type check and supervision gate PASS.
Hardware failure-injection gate remains UNKNOWN/pending due restricted SSH.
Installed hardware-qualified playback artifact unchanged. IDF/controller/chip:
fff9895c82d744c7237be8847347bdd1b07c6643/51d9dfd/rev0.4 (last live test).
Next: live qualification of supervision/admission changes, including rejecting
second startup after retained worker state; then remaining raw sink integration.


### 2026-10-08 — component delivery admission state
CONFIRMED offline: component c3_bis_delivery_sequence_accept now owns low16
BN1 delivery admission state previously maintained in baseline main. Duplicate
and stale SDUs leave state unchanged; forward SDUs commit once, including wrap
and gaps. Main retains diagnostic counts, dispatch and decoder integration.
Tests: tests/delivery_sequence.c covers first receipt, duplicate, wrap, stale,
gap, half-range ambiguity and NULL state. Host assertions and playback/encoded
builds PASS. No allocation, radio mutation or undocumented ABI added.
Hardware qualification pending alongside supervision/startup guard due SSH
restriction; installed playback artifact unchanged. IDF/controller last tested:
fff9895c82d744c7237be8847347bdd1b07c6643/51d9dfd, C3rev0.4.
Next: qualify accumulated small refactors live before further radio changes;
continue separating raw payload dispatch from app diagnostics/codec.


### 2026-10-08 — validated delivery/dispatch composition
User confirmed audible Mac→nRF→C3 stereo playback from installed any-source
image. Component now exposes c3_bis_receiver_delivery: validates SDU view before
sequence admission, then dispatches accepted BN1 delivery once. Invalid input
leaves sequence/output receipts unchanged; duplicate/stale returns admission
without dispatch. Main keeps diagnostic/codec processing. Timing settings and
RF unchanged. Header documents single consumer task and borrowed payloads.
CONFIRMED host test tests/test_bis_receiver.c covers malformed loss not consuming
sequence, accepted loss callback, duplicate/stale no callback; corrected old
fixture that incorrectly expected nonzero-length loss to dispatch. Both builds
and official header type check PASS. No live gate for this refactor yet; working
audible image retained on board. Compiler used actual esp_err/sdkconfig headers.
Deferred component TODOs saved in implementation_plan: ISO timestamp/reference
validation and configurable retransmission/SDU delay tuning, current16ms retained.
No accurate latency/conformance/synchronized speaker claim. Next: live gate and
remaining controller raw sink/control wiring; official example bootstrap pending.
IDF/controller fff9895c82d744c7237be8847347bdd1b07c6643/51d9dfd, last testedrev0.4.


### 2026-10-08 — live delivery gate and BIG control classification
CONFIRMED followup capture prior candidate decoded20614→23016, missing0/errors0.
Moved raw control header validation/map-or-termination classification to
c3_big_control_packet_decode; normal-task side-effect/map-publication/termination
policy and logging remain owner wiring. Header rejection preserves output;
valid header with bad payload reports rejected decode. No RF/ABI changes.
Five-suite host gate, both builds and native header type check PASS. Test compile
initially failed reused local name, corrected before qualification.
Latest candidate flashed/hashverified; live20s progress capture shows decoded
400→2003 with missing0/decodeerrors0 in recorded interval (see summary for final
values). No reported fault markers. Control map/termination not exercised in
this audio-only gate; their hardware behavior remains unqualified. Serial
closed after bounded capture; Mac/nRF source untouched. Exact artifacthash in
component_candidate_manifest.json. Working lowlatency settings1frame/2DMA and
recovery16ms retained. IDF/controller fff9895c82d744c7237be8847347bdd1b07c6643/51d9dfd,rev0.4.
Next: move worker audio submission/admission into component, then remaining
backend ownership to permit standalone native API example startup. Deferred
ISO timestamps/recovery tuning remain TODO.


### 2026-10-08 — audio admission/submission component and amp gain12
User requests amplifier gain12dB in future builds. MAX98357A GAIN_SLOT GPIO4
now drives LOW after initializing latch0 (ADI GND selection=12dB). PCM scaling
1/4 stays separate. Reference:
https://www.analog.com/jp/resources/design-notes/optimize-cost-size-and-performance-with-max98357-wlp.html
Component c3_bis_audio_offer validates payload/profile length, LLID/RFU, anchor
range and audio slot0..2 then submits to existing fixed SDU worker. Queue
backpressure distinguished from malformed input; CSSN/CSTF accepted; duplicate
copies remain worker recovery input. No decoder, allocation, logging or clock
read in ingress. Main still owns liveness/diagnostics/control side effects.
Production native branch uses ingress; legacy diagnostic submission preserved.
CONFIRMED six-suite host gate tests correct routing, queue rejection, shape,
header, anchor/slot boundaries. Playback/codec-free builds and native official
header type check PASS. Artifactc3_bis_amp12_ingress_app.bin at0x10000; hash in
amp12_ingress_manifest.json. Not flashed: newscreen79525 owns C3port; requested
full exit. Prior audible firmware retained. Gain12 electrical behavior and new
ingress live gate pending. No RF/undocumented ABI changes.
Next: live receive/PCM gate then remaining backend startup/API compatibility.


### Component start entry
`c3_bis_receiver_start(&config, &stage)` now assembles owner initialization,
application initialization on that task, first START, lifecycle binding and
blocking session service. Use address-stable backend/application callback context.
Call from one serialized normal owner task with receiver IDLE. Initialization
may acquire native ownership; failure is not an automatic rollback receipt.
BLE/NimBLE initialization precedes this entry; discovery/radio operations are
still supplied via backend hooks. No implicit task creation or allocation.


### First available broadcaster
Set C3_CIS_RE_FIRST_BROADCAST=ON for the baseline, or call
`c3_bis_receiver_select_first()` while IDLE before component start. This replaces
fixed ID/address policy. It selects the first valid periodic broadcast announcement
seen by the receiver, not necessarily the strongest or a supported audio profile.
PA request owns the chosen advertiser until release. After clean reacquisition
any broadcaster is eligible again. Encryption/framing/profile admission remains
unchanged; incompatible streams are not automatically skipped.
