# Native ISO API compatibility target

Target: the actual IDF6.1 `components/bt/esp_ble_iso/api/include/esp_ble_iso_common_api.h`,
not a substitute header with similarly named functions. Backend isolation remains
in c3_cis_re. Application code should eventually use the same receiver example
and public types as supported chips, within explicitly supported parameters.

## Current working subset — 2026-10-08
Mac/nRF→C3 audible stereo reception works with one unencrypted/unframed BIS,
2M/10ms/BN1/PTO0/NSE3/IRC3, packed48kHz stereo200-byte SDUs and1198us spacing.
Encoded-only build needs no codec. Actual common_api header types and receive
callbacks/data-path/BIG operations are used, but common_init is restricted and
full official-example startup is not yet independently supported.

### Remaining milestones
- Finish backend ownership/control wiring currently supplied by baseline main;
  provide standalone component initialization/run/cleanup with fixed storage.
- Run an official IDF broadcast receiver example using native public headers,
  including discovery/PA/BASE/BIG callbacks and data path without test-main setup.
- Validate clean timeout, source loss, BIG termination/map updates and restart
  under the extracted implementation; continuous playback alone is insufficient.
- Deferred user TODO: validate ISO synchronization timestamps/clock conversion and
  TS flags; then tune/configure retransmission/SDU delay (currently16ms).
- Receiver interoperability/LE Audio compliance: clearly reject unsupported
  transport/codec combinations; encrypted/framed/multiple BIS and assistant/BASS
  workflows remain unsupported rather than implicitly advertised.
- Presentation synchronization/multiple speakers and audio output latency tuning
  remain playback-layer follow-up; timestamps must be trustworthy first.

## Evidence from local sources

The header aliases Zephyr ISO types and includes internal host headers.
`esp_ble_iso_common_api.c` wraps the existing host's safe functions. Therefore
an independent set of renamed structs is insufficient for compatibility.
`bt_iso_recv_info` carries ts:uint32, seq_num:uint16, flags:uint8. Timestamp is
valid only with BT_ISO_FLAGS_TS. `bt_iso_chan_ops.recv` in this tree receives
(chan, info, const uint8_t *data, uint16_t len), rather than a net_buf argument.
The optional alloc_buf hook and metadata lifetime contract still require review.
Never expose a task-local or ring entry beyond its documented lifetime.

## Implementation order

1. Qualify continuous recovery, including unexpected periodic-sync loss.
2. Extract application start/stop/status and encoded SDU delivery from baseline.
   Fixed storage, task callbacks, one active BIG/BIS; reject unsupported profiles.
   Preserve raw encoded LC3 before decode; missing/invalid SDUs have explicit flags.
3. Separate controller timestamp, SDU sequence and presentation deadline. Do not
   label the presentation deadline as the native controller ISO timestamp.
4. Integrate official host types/build dependencies without double initialization
   or duplicate public symbols. Prefer backend routing below existing public wrappers.
5. Support common_init, BIG sync/terminate, channel information, receive data path
   and connected/recv/disconnected lifecycle. Validate arguments before acquisition.
6. Run the official broadcast receiver application against this backend.

Initial supported subset: one unencrypted, unframed BIS, 2M,10ms, BN1/IRC3/NSE3,
48kHz155-byte mono LC3. Stereo and other profiles require real scheduling/decoder
support before advertising capability. CIG/CIS, transmitter/send/TX sync and
unsupported data paths must fail explicitly, never return synthetic success.

Current status (2026-10-05): a restricted backend implements the actual header
types and a subset of BIG sync/terminate, information and OUTPUT data-path APIs.
Owner-task and foreign-task contract probes pass. Live encoded reception and LC3
decoding work for the fixed profile above. This is partial compatibility:
independent public initialization/discovery, the official receiver application,
broader profiles and production playback reliability remain unqualified. Later
sections retain the chronological implementation evidence.

## First extracted boundary — 2026-10-04

`include/c3_bis_receiver.h` and `c3_bis_receiver.c` provide a serialized task-only
encoded frame hook. The baseline dispatches after sequence deduplication and
before LC3 decode. Missing frames carry NULL/0 and valid=false. Payload and frame
are borrowed only for callback duration; there is no allocation or ownership
transfer. With no binding, current decoder behavior is unchanged.

Host ASan/UBSan verifies valid/missing frame delivery, reference preservation,
null input and unbinding. This is an internal interface, not native API support.
BN1 event_counter is deliberately not named native sequence number; estimated
anchor/sync/presentation HUS are distinct and do not assert native TS validity.
Start/stop/status and connected/disconnected callbacks still need extraction.

## Lifecycle boundary — 2026-10-04

Internal owner calls begin/receiving/stopping/finish at acquisition, SDU worker
readiness, owned shutdown and final cleanup. FAILED refuses a new begin; IDLE
requires clean receipts. A normal application task may request_stop only while
RECEIVING; the main receiver loop polls it and uses existing owned shutdown.
Status uses independent atomics and is diagnostic, not a transaction snapshot.
Acquisition cancellation and application-triggered discovery start are not yet
extracted. Do not equate begin with the native asynchronous BIG-sync success.

The baseline binds an application callback that counts valid155-byte payloads
and missing frames without retaining pointers. It unbinds before finishing each
session. Host tests cover lifecycle transitions and failure refusal. Hardware
application-stop requests remain to be exercised separately.

## Application stopping and acquisition cancellation

Application stop during RX is polled by the receiver owner, followed by the same
owned job retirement/worker drain/decoder-close receipts as termination. A request
is not an instantaneous barrier: final already queued frames may be delivered.
Only the clean finish receipt establishes disconnection completion.

Acquisition cancellation closes acquisition_enabled, waits for a logger pause
receipt excluding an in-flight CreateSync call, cancels scanning and pending sync
using public NimBLE APIs, and terminates established sync if present. It waits for
the observed native slot-release receipt and refuses clean completion on timeout.
This is the basis for future BIG-sync cancellation; application-triggered restart
and asynchronous native callback integration remain pending.

Diagnostic APP_STOP_FRAMES and APP_CANCEL_ACQUISITION are opt-in compile settings
(default disabled), restricted to session1. They exercise normal application
requests without controller callback work or undocumented state writes.

## Serialized start requests

request_start atomically changes IDLE to START_PENDING. A second request is
rejected; begin is owner-only and consumes START_PENDING through a CAS transition
into ACQUIRING. FAILED cannot be restarted without analyzing/reinitializing state.
The baseline uses this exact request path for first start and automatic restart.
This is a command boundary, not a standalone discovery daemon: the current owner
loop still lives in baseline/main.c and must exist to consume application commands.
Receiving publication now follows confirmed controller RX-start acknowledgment,
not merely SDU-worker startup. Native connected/disconnected callback routing and
transport parameter validation remain pending.

## Component owner service

`c3_bis_receiver_service.c` owns begin/run/finish/rearm sequencing through a plain
C backend table. The baseline still implements transport-specific acquisition,
radio run and stock-reset operations; those functions are not yet all moved.
No new task, stack allocation or RTOS scheduling was introduced: service executes
on the existing owner task. Backend and context remain borrowed for the blocking
service lifetime. Failure disables acquisition and refuses subsequent restart.

Owner-task lifecycle callback publishes ACQUIRING, RECEIVING, STOPPING and final
IDLE/FAILED. Payload callback lifetime remains separate. These are internal
notifications, not native connected/disconnected events: native error reasons,
BIG/channel identities and negotiated QoS still require adapter integration.
Do not translate IDLE into an unconditional successful native connection or map
FAILED to an invented HCI reason. The existing radio backend sets RECEIVING only
after start acknowledgment and final IDLE only after cleanup receipts.

Host ASan/UBSan service test checks bounded repeated sessions, notification order,
failed rearm and restart refusal. Application callbacks must not block, retain
borrowed pointers or recursively invoke owner lifecycle functions.

Actual native-header contract probe now compiles with the C3 target compiler.
`tools/check_native_iso_contract.py` injects MAX_CHAN0 solely for disabled-ISO
header compatibility and reuses target/baseline include flags. The validator is
not linked or runtime-qualified; native symbols and BIG/channel lifecycle bridge
are still pending. Do not claim official receiver-example compatibility yet.

## Native receive relay probe

Opt-in NATIVE_CONTRACT_PROBE builds actual native public types with disabled native
ISO configuration (MAX_CHAN0). c3_native_iso_relay binds one borrowed native channel
and calls its real ops.recv signature from the existing application consumer task.
The channel is not registered with the native host and no native connected event
is emitted. Do not call native get_info on this probe as though it were a host
connection. Future host backend routing must supply real ownership/identity.

Metadata flags are native VALID/LOST; missing payload is NULL/0. TS stays unset
and ts0. Sequence is a component BN1 sequence relative to the first delivered
transport counter, modulo16bits; it is not an observed HCI ISO sequence. Binding
resets the sequence. Native callback arguments and payload are borrowed only for
the synchronous call. No allocation, inferred native struct or controller writes.

Device probe verifies invalid parameter rejection, accepted one-BIS request,
encryption/multiple-BIS/MSE/timeout/TX/PHY rejection, duplicate binding, counter
wrap delivery and unbind. Baseline separately counts native callback frames and
sequence/flag errors during real reception. Full public API symbol routing,
BIG/channel host registration, get_info/data paths and lifecycle remain pending.

## Static native channel information and lifecycle subset

Isolated adapter now owns one real-header `struct bt_conn` information record;
channel->iso points to it only after transport validation and confirmed radio
start. This storage is not registered in the stock host pool. Handle0xffff is an
explicit invalid HCI handle; local BIG identity0/BIS1 is backend-owned, not a
controller-generated ISO handle. Never pass this record to stock pool cleanup.

Implemented actual public `esp_ble_iso_chan_get_info` for the owned channel only.
Other channels and pre-connect/post-unbind queries fail explicitly. Current
subset is owner-task/callback use; cross-task native host locking is not yet
qualified. Stock CONFIG_BT_ISO is rejected by the probe build to prevent duplicate
public symbols. Future integration must route below the official API wrappers.

Fields follow actual native structs and local source evidence. Supported transport
is unframed BN1/PTO0 ISO interval=SDU interval, so latency equals BIG sync delay;
NimBLE controller ble_ll_iso_big.c explicitly implements the underlying formula.
Native receiver PTO is interval*PTO in1.25ms units; supported PTO0 remains0.
No presentation delay is substituted for transport latency.

Native connected callback follows confirmed RX-start receipt. Native disconnected
callback follows clean decoder/queue/worker retirement, retains get_info during
callback, then owner unbinds. Received BIG termination reason is forwarded; unknown
stop cause uses standard unspecified0x1f, never invented success/reason0.
Failed cleanup retains channel state and does not report successful disconnection.
No public BIG sync/terminate, host pool registration or native data paths yet.

## Native BIG symbol subset (unqualified runtime)

Actual BIG sync/terminate symbols now route verified owner-published sync handles
and the bound channel through one static real-header BIG. Success means request
accepted only, never connection complete. Supported timeout must match fixed
backend policy; pending connect checks a monotonic deadline. Terminate requests
normal owned stop. Stock native ISO remains disabled to avoid duplicate symbols.
Device execution/RF tests blocked by serial/network sandbox access after build and
flash. Timeout/cancellation completion, cross-task safety and independent native
application initialization remain pending; do not advertise complete compatibility.

## 2026-10-05 qualification update

Native BIG request/terminate unit tests executed on C3; real-stream callback
counts and cleanup passed (2469/5, then pending-cancellation fix 2206/4).
Pending cancellation now completes once; configured transport info remains
available in its disconnected callback. Timeout expiration RF test remains open.
OUTPUT transparent setup/remove is the next compatibility increment, based on
actual big_receiver example and real bt_iso_chan_path fields, not copied ABI.

## Transparent receive data path implementation

Actual setup/remove public symbols now route to fixed owner-task delivery gating.
Supported: OUTPUT, HCI path identifier, TRANSPARENT format, zero company/vendor
IDs, delay and codec configuration length. INPUT, vendor/codec offload and delay
are rejected explicitly. No host HCI ISO handle is invented; the direct backend
calls the native receive callback. This is a local implementation of the receive
path API contract, not proof of standard HCI ISO transport support.

Connection callback sets up the same path descriptor as the official BIG receiver
example. Device unit checks duplicate setup, INPUT rejection, remove, suppression
of frame delivery after remove, duplicate remove and re-setup. All passed on C3.
Image SHA2565e1a040efa0ce10f1c5c31f1029f99874b038fd2ceb22d22080ebffe3af783a8.
First live qualification: 2247 valid/120 missing, native bad=0, one connected and
one disconnected, clean=1. Quality failure retained; same-image repeat pending.
Loss analysis: 102 bursts, max3 frames, 101 fixture continuity matches and one
stream boundary; no proof whether missing frames were transmitted over the air.

Same-image repeat completed: 2359 valid/29 missing (1.21%), native bad=0,
connected=1/disconnected=1, clean=1. High/variable startup loss remains unresolved;
API qualification does not establish reliable playback. Source stopped/serial closed.

Live native terminate qualification passed on20261005: one accepted request,
202/0 first session, disconnected callback0x16 in probe, clean1; restart1430/5
and clean1. Probe trigger latched once (previous repeated missing callbacks fixed).
Current diagnostic build stop_frames200; normal continuous configuration next.
Backend-wide termination reason and cross-task call ownership remain unqualified.

2026-10-05: continuous reception restored, stop_frames0. Receive lead target floor
implemented in task clock policy and qualified on live short-baseline branch;
source4 run2429/6, clean1/native bad0. Source2 run2406/27. Native lifecycle and
transparent path continue passing, but source/timing attribution remains open.

## 2026-10-05 timeout/lifecycle correction

Connected callback now requires a valid encoded BIS frame, not RX-start ack.
Backend owns0x16 local termination and0x08 timeout reason. Polling defers disconnect
until cleanup. Device tests with injected future time pass; live2280/2 clean/bad0.
Current liveness is valid SDU/task time, not all valid transport-PDU/Core timeout
semantics. Empty-PDU liveness and RF expiry qualification remain required.
Application completion-queued restart/owner-task safety are next integration gates.

## Application ownership enforcement (2026-10-05)

Native binding claims a task with an atomic lease. Wrong-task native calls return
INVALID_STATE before object access; internal void calls from nonowners do nothing.
ISRs/no-task contexts rejected through public FreeRTOS port APIs. Binding release
is after cleanup. This intentionally enforces the existing owner-only contract;
it is not cross-task native API support. Current app_main service/callbacks share
the owner task. A preallocated command mailbox and safe published info snapshot
are required to integrate APIs called from NimBLE callbacks/application tasks.

Receiver service now accepts an already queued START_PENDING command at rearm,
so completion callbacks can request restart without causing FAILED. Host sanitizer
unit passed. First hardware attempt failed transient SSH agent signing before C3
capture; owned sender stopped. Retry device probe passed including wrong-task
get_info/remove/terminate/poll and ignored unbind, using static512-byte task stack.
Live result pending in20261005_native_owner_retry_*.

Hardware retry completed:2091/2, native bad0, connected1/disconnected1, clean1,
no assertion. Native owner fence qualified by device foreign-task probe. Next:
preallocated command mailbox and task-safe info snapshot, with explicit command
acceptance/completion semantics, rather than allowing foreign object mutation.

## Termination mailbox qualified (2026-10-05)

Actual esp_ble_iso_big_terminate now accepts a foreign normal task request via
one atomic slot; duplicate/full/closed rejects, ISR rejects. Owner poll performs
stop and defers disconnect until cleanup. Actual-device unit task verifies enqueue,
no premature stop, owner consumption and0x16 completion. Continuous RF2642/4,
clean1/bad0/noassert. Foreign-request termination during RF remains to test.
All other native operations stay owner-only; next safe info publication and further
command marshalling. Fixed BIG pointer borrowed only within accepted-session lifetime.

## Cross-task queries/live stop qualified (2026-10-05)

get_info now uses coherent locked published snapshot for normal tasks; no foreign
channel field access. Owner invalidates on unbind. Foreign-task real-stream info
query+terminate result0;203/0 first session clean, restart1916/2 clean/bad0.
Current image diagnosticfirst-session200 stop. Snapshot68bytes actual ELF; static
worker stack512bytes (IDFStackType_t uint8_t), correcting prior2KiB statement.
Next command marshalling: path setup/remove and BIGsync; common-init still absent.

## Foreign data-path calls qualified on device (2026-10-05)

OUTPUT transparent setup/remove now use one fixed command slot and bounded100ms
normal-task wait; returnOK only after owner application. Owner callbacks direct,
ISRs rejected. Cancellation avoids late effects; duplicates/busy returnINVALID_STATE.
Device tests apply/remove/reapply and cancel without service; allPASS. Live2690/13,
clean/bad0/noassert; live foreign path toggles not yet tested. Continuous build
restoredstop_frames0, diagnostic static stack1024bytes. BIGsync stillowner-only.

## Live path toggle and teardown admission fix — 2026-10-05

CONFIRMED: actual foreign-task OUTPUT remove/setup succeeded during reception.
A 100ms pause withheld exactly10 native callbacks; resumed sequence advanced by
exactly10. Reception/LC3 decoding continued independently of output gating.
Evidence: notes/evidence/20261005_native_live_path_toggle_{c3,host}.log and
_loss_analysis.json. RF2443valid/55lost of2498 (2.202%); native2433valid/55missing,
bad0, connected1/disconnected1, clean1, completion_bad0, no asserts/decoder errors.
The10 gated valid frames are intentional and separate from55 RF losses.
53 loss bursts, longest2 frames; fixture continuity is not RF transmission proof.
UNKNOWN: cause of variable residual loss; this is not reliable-playback proof.
Test image SHA256c52194ef6ae7c07f021467c3a0ce5608193c5ed0076b0e3fbe0d932163e5326b.

CONFIRMED code ordering bug: disconnected callback previously ran before connected
and path admission were cleared, allowing owner path changes during completion.
Now close delivery/admission and cancel pending path requests before callback;
configured information remains queryable until unbind. Added callback checks that
setup/remove return INVALID_STATE. Actual device parameter/relay/lifecycle/BIG/
timeout tests PASS at867ms, build and real native header check PASS, flash PASS.
Evidence: notes/evidence/20261005_native_teardown_boot_retry.log. Initial plain
HardReset capture missed reboot; USB JTAG serial reset plus HardReset recovered.
No crash/assert observed; no new RF qualification of ordering change yet.
Installed SHA25649990ca55632d962479b947cb57b99001f388516f1ebdba02fd39f4972173fb5.
IDFfff9895c82d744c7237be8847347bdd1b07c6643, C3rev0.4/controller51d9dfd.
Diagnostic path toggle remains enabled once per boot; default optionOFF.
Source stopped, serial closed. No controller MMIO/ABI changes or dynamic allocation.

Next: qualify pending foreign path cancellation during teardown and marshal BIG
sync requests from application tasks using copied fixed parameters and verified PA
identity. BIGsync remains owner-only; native common init/general host integration,
all-PDU timeout semantics, stereo and residual reception loss remain open.


## Pending path cancellation qualification — 2026-10-05

CONFIRMED: owner poll previously applied a pending data-path operation before
checking stream expiry. Reordered expiry ahead of path application; expiry closes
admission, cancels pending request, then requests backend stop. Explicit accepted
termination still takes precedence. Normal disconnect also closes admission before
application callback, retaining info queries through callback until unbind.

Actual-device tests PASS: foreign remove waiting in mailbox returns
ESP_ERR_INVALID_STATE(0x103) for both injected active-session expiry and normal
local disconnect; subsequent owner poll leaves output disabled. Existing native
parameter/relay/lifecycle/BIG/timeout suite and native header typecheck PASS.
Build/flash PASS. Evidence20261005_native_path_cancel_retry.log.
Initial tests failed waiting for worker completion (line260), preserved in
20261005_native_path_cancel_boot.log and _diagnosis.log. No controller assert.
Dedicated static task storage plus explicit entered-call synchronization made both
cases pass. LIKELY test-worker storage reuse/readiness issue; exact cause not isolated.
Two diagnostic cancellation task stacks add2048staticbytes plus twoTCBs; no heap.
These are probe-only allocations, not receiver packet-path requirements.
ImageSHA256dec1851368bb11b61a97c39298af55c0c4e803202a801f7f9405e56ccc389fc1.
IDFfff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.
Bounded live follow-up20261005_native_path_cancel_live_* in progress.

Next BIG-sync integration design (not yet implemented): stock API
esp_ble_iso_common_api.c:288 resolves PA handle, then iso.c:3491 uses host lock
around bt_iso_big_sync. Adapter must preserve synchronous acceptance/out_big
semantics: copy fixed one-BIS request fields, never queue caller's params or output
pointer; wait for owner acknowledgment, write out_big only on success. Publish
verified PA handle plus session generation; reject requests on changed generation.
Channel/callback/QoS lifetime remains caller-owned until disconnect/unbind; do not
claim independent native initialization or pool registration. Owner-only BIGsync
remains enforced pending implementation/qualification.


Live follow-up completed:2621decoded/16missing of2637 (0.607%), native2611valid/
16missing/bad0, intentionalgating10/sequence_skips10, connected1/disconnected1,
clean1, replacementcleanupbad0, LC3errors0. No controller assert observed.
Evidence20261005_native_path_cancel_live_{c3,host}.log. Source stopped, privateSSH
masterclosed, serialclosed; harness exit0. This is bounded single-run lifecycle
qualification, not a claim that cancellation changes fixed residual RF loss.
Diagnostic once-per-boot100ms path toggle stillenabled; production defaultOFF.

## Application-task native BIG sync mailbox — 2026-10-05

Implemented actual esp_ble_iso_big_sync for foreign normal tasks through one
fixed mailbox. Caller validates supported one-BIS params then copies only handle,
timeout and publication generation; channel is checked against the owner-published
identity. No caller param/channel-array/out_big pointer queued. Owner poll alone
constructs the real native BIG/list and accepts the request. Success returns the
owned BIG pointer; connected callback still waits for first valid encoded frame.
100ms acknowledgment wait; timeout cancels an unapplied request under the same
lock as acceptance. Output pointer unchanged on errors. Duplicate/busy requests,
unsupported settings, ISR/no-task and wrong handle/channel are rejected.

PA publication generation changes on publish/disconnect/unbind. Pending requests
are cancelled even when the same handle is republished, preventing reuse across
publication lifetimes. This is local verified PA publication, not a stock host
pool generation or independent native scanner. Caller retains bound channel/QoS/
callback objects until disconnect/unbind and must not mutate them concurrently.
Owner synchronous path remains; explicit termination accepts only established
pending/active BIG. No controller ABI/MMIO changes, allocation or ISR logging.

CONFIRMED device unit acceptance, unserviced timeout/no-late-acceptance, same-handle
publication invalidation; prior path/timeout/lifecycle suite PASS. Build/flash and
native header check PASS. Evidence20261005_native_sync_mailbox_boot.log (unit image
7dd001a0947261978e37c303da6c009c9856df886dc9932c09651f4b29c7a3dc).
Probe first live request now calls from a dedicated static application task while
owner pumps poll; later sessions owner-direct. Probe-only3x1024B unit stacks and
1x1024B live stack plusTCBs; production mailbox is scalar fixed state, no task.
Installed image33f0fe90bdeb872ca6a0070e7aa5a2afda62b87e6941ebc23153efbc32e3b88d.
IDFfff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.
Live20261005_native_sync_mailbox_live_*: native units PASS and liveforeignsync
result0 confirmed; full bounded reception result pending.

Limits: owner poll must run within100ms; caller cannot use this blocking API from
controller/ISR callbacks. Queued mailbox remains busy until caller consumes result;
forcibly deleting that task while inside API is unsupported. PA-generation wrap,
full concurrent caller stress and unbind race tests remain unqualified. Existing
native common-init/independent reception launch and stock HCI ISO transport are
still absent; supported fixed transport remains1BIS/2M/10ms/155-byteLC3.
Next: lifecycle qualification of the live application-task request, then unify
normal-task command cancellation/service readiness for high-level integration.


## BIG-sync live failure analysis / cleanup logging fix — 2026-10-05

CONFIRMED first liveforeign BIGsync result0, device mailbox testsPASS, reception
2328valid/210lost of2538 (8.274%), LC3errors0. This run FAILED qualification:
IDLE(CPU0) taskwatchdog at37452ms whilemain printed post-RX diagnostic payloads.
CapturedMEPC4200ba3a/RA4200c494 resolve via actual installed ELF to
uart_ll_get_txfifo_len / uart_tx_char and uart_write in uart_vfs.c. Replacement
cleanup completed1/bad0 and RXcleanupreceiptclean1 appear, but final session-end/
native totals not captured before harness timeout. Do not count this as a clean run.
Evidence20261005_native_sync_mailbox_live_{c3,host}.log. Source stopped, serialclosed.

LIKELY diagnostic UART busy-wait output starved idle across sequential large
cleanup dumps; watchdog namesIDLE and currentmain, not controller callback. No
controller assertion recorded. Higher RF loss preceded cleanup; logging analysis
does not explain that loss. Stop/analyze performed before further RF test.
Fix: vTaskDelay(1) between post-RX trace batches/payload dumps, between lossjoin
records and lossburst rows. Task-only and after RXstop, no callback/ISR delay.
Capture/watch harness now treats taskwatchdog as fault, preventing false passes.
Python syntaxcheck, rebuild/flashPASS. InstalledSHA256
f6eb071de466b0f543352d6f3f21dcf3ef3d3dcf1941a472b9bab58fbd2251b4.
Bounded one-run verification20261005_native_sync_yield_live_* in progress.
ActualELF mailbox scalar sizes: state4,available1,channelkey4,handle2,requestedhandle2,
requestedtimeout2,generation4,requestedgeneration4,result4 (27bytes beforepadding).
Probe unitstack3072/live1024bytes separate fromproduction mailbox.


Watchdog-yield follow-up20261005_native_sync_yield_live_*: native unit suite and
liveforeignsync0 confirmed; replacementcleanup1/bad0 and RXcleanupclean1 observed.
No taskwatchdog report in captured interval. Final SDU/native session summary was
cut off by receipt deadline while lossbursts were printing; harness exit1. Keep as
incomplete qualification, not clean pass. Loss already213 at2388decoded progress.
Do not infer receiver-quality fix from post-RX yields. Subsequent source-off5s tail
capture empty; it cannot recover missing receipt. Bounded reporting harness updated
capture45->55seconds, receiptwait35->45; sender remains35seconds. Retry
20261005_native_sync_yield_retry_* underway. No new controller timing change.

## Application-task BIG sync live qualification / reliability blocker — 2026-10-05

CONFIRMED extended bounded retry20261005_native_sync_yield_retry_* completed
exit0, source stopped, serialclosed/privateSSHmasterclosed. ForeignBIGsync result0;
all device native testsPASS; actual reception2291valid/273lost of2564 (10.647%).
Native2281valid/273missing/bad0, connected1/disconnected1. Intentional outputgate
10frames/sequence_skips10, separate from273 RF losses. LC3errors0, clean1,
ownedEOF10256/requeued2563/completion_bad0. No taskwatchdog or controllerassert
in complete55-second capture. Largest decode5318us, mainfreestack700bytes,
periodiclogger minimum448bytes. Earlier leading partial44 was truncated448 line.

Post-RX yield fix plus extended reporting window now permits complete lifecycle
qualification; no evidence that it fixes RF loss. Installed firmwareSHA256
f6eb071de466b0f543352d6f3f21dcf3ef3d3dcf1941a472b9bab58fbd2251b4.
Evidence20261005_native_sync_yield_retry_{c3,host}.log. IDF/chip/controller unchanged.
New mailbox functional acceptance/timeout/publication-generation behavior proven
on device and realstream. Full API/native common-init remains incomplete.

UNKNOWN/active reliability blocker: residual loss increased in these live tests
(8.274% first and10.647% final) versus previous0.607%run. No causal attribution
established. New owner-poll sync-mailbox critical section, first-session worker
handoff delay, changed executable placement and existing RF/source variability
must be distinguished. Do not present these as confirmed causes. Prioritise
isolated control comparison and avoiding unnecessary new critical sections during
active reception before adding further native features. No new RF/PHY/MMIO pokes.


## BIG-sync mailbox lock avoidance and owner control — 2026-10-05

Implemented atomic sync-mailbox state with acquire fast check in owner poll;
critical section entered only for pending BIG-sync command and state rechecked
under lock. All request fields/results remain protected by existing lock. Active
empty sync mailbox no longer adds interrupt-masking critical section to every poll.
Path mailbox unchanged. No radio scheduling/register changes or memory allocation.
Added probe-only C3_CIS_RE_NATIVE_OWNER_SYNC_CONTROL (defaultOFF), build env
C3_BIS_NATIVE_OWNER_SYNC_CONTROL, to bypass live foreign worker while retaining
mailbox code/device tests. Two builds differ in this route and resulting code layout;
comparison is not a same-binary or simultaneous RF causal experiment.

Build/headercheck/flashPASS. Initial direct ninja reconfigure failed because IDF
environment was absent; full wrapper rebuild recovered. Wrapper was edited during
its first execution, causing trailing-D command error after successful image build;
rerun completed exit0. Preserve /tmp build logs; no firmware instability inferred.

CONFIRMED foreign fast-check imageec7faea35898baee8e1fb4a92588ad95e700d126278f5e15f0e02fce2d6e0853
20261005_sync_fast_foreign_* exit0:2223valid/132lost of2355 (5.605%), LC3errors0,
native2215valid/130missing/bad0, clean1, connected1/disconnected1, ownedEOF9420,
completion_bad0, noassert/watchdog. Intentionalgate10events/sequence_skips10:
8valid plus2lost callbacks withheld; do not confuse native130 with RF132losses.
Clocktargetbaseline24HUS, effective trim15HUS, filteredphase39HUS (not RFlead).
Sourceprefill4; source stopped/serialclosed/privateSSHmasterclosed.
UNKNOWN: change from10.647%previousrun attributable to polling lock versus timing/
code placement/RF variability. This is not a demonstrated loss fix.

Owner-control imagef127e83eb54e03b2b72edf0d73fe26f8045f511f20f0ad11ed0612ba3930f6cf
installed;20261005_sync_fast_owner_* bounded test in progress. Common settings:
1BIS2M10ms/155-byteLC3, sourceMaxPDU/SDU200, prefill4, trim12us/leadfloor24HUS,
four jobs, native path diagnostictoggleON onceperboot, continuousstop_frames0.
IDFfff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.
Next: evaluate owner-control loss, then select timing/RF isolation experiment rather
than treating mailbox or missing docs as confirmed hardware blocker.


## Owner-route control result / channel attribution — 2026-10-05

CONFIRMED20261005_sync_fast_owner_* exit0:1916valid/201lost of2117 (9.494%).
Native1907valid/200missing/bad0, clean1, connected1/disconnected1, ownedEOF8472,
requeued2117/completion_bad0, LC3errors0, noassert/watchdog. Intentional gate10:
9valid and1lost callbacks withheld; sequence_skips10. Device mailbox/path suitePASS
and liveownerBIGsync0. Source stopped/serialclosed. Installedowner-control SHA
f127e83eb54e03b2b72edf0d73fe26f8045f511f20f0ad11ed0612ba3930f6cf.
Clockbaseline24HUS/effectivetrim-6HUS/filteredphase18HUS; filteredphase not RFlead.

DISPROVEN narrow hypothesis that live foreign BIG-sync handoff is required for
high loss: owner-route control also has high loss. UNKNOWN which other change or
RF/source/timing condition causes loss; two builds/code layouts/time-separated
runs do not isolate causality. No claim that fast-check optimisation fixes loss.

Confirmed first-subevent channel attribution comparison artifact
notes/evidence/20261005_sync_route_channel_comparison.json: channels9..14 plus
23..28 account98/132 foreign-run losses and150/201 owner losses (~74%). Band
valid/lost owner663/150 vsother1253/51, foreign746/98 vsother1477/34. This labels
SDUs by first-copy channel, not the frequencies of all missed copies or proof of
RF interference. Owner channel11 raw observations copy1good0/error_nonempty20,
copy2good0/error_nonempty17, copy3good1/error_nonempty20. Exact error cause stillopen.
Debian read-only iwdev/iplink confirms MT7925 Wi-Fi wlp3s0 DOWN, network wired.
No network/radio settings changed; nearby interference stillunknown.

Attempt20261005_sync_owner_nrf11_* aborted: nRF no configuration receipt within3s;
0records/configured0 is not RF absence. Owned source/C3 capture stopped in finally.
Manual bounded STOP/configure/STOP control retry gotNRS1; subsequent source-off
4-second capture gets config andstopack. No DFU/reset needed. Evidence
20261005_nrf11_control_retry.json / _source_off_retry.jsonl. Live fixedchannel11
independent receiver retry20261005_sync_owner_nrf11_retry_* underway.
Comparison tool now accepts--prefill{2,4};capture fault now returns nonzero rather
than just printing fault, so caller cannot report success after a controller/WDT
fault. Python syntaxPASS. IDF/chip/controller versions unchanged.


## Independent channel11 reception / channel encoding cross-check — 2026-10-05

CONFIRMED20261005_sync_owner_nrf11_retry_* exit0, owned35sMTsourceprefill4,
55sC3capture/35sNordiccapture, source stopped/serialclosed. C32577valid/278lost of
2855 (9.737%), LC3errors0, native2568valid/277missing/bad0, clean1,
connected1/disconnected1, gating10/seqskips10 (9valid/1lost withheld), ownedEOF11424/
requeued2855/completion_bad0, noassert/watchdog. Owner-control/atomic fast-check
image unchanged. C3 channel11 copy1good0/error_nonempty24, copy2good0/error19,
copy3good0/error13. Raw error cause not identified by these counts alone.

Independent nRF channel11:258records,255CRCvalid and fixturematched, configured1/
stopreceipt1, no partialbytes/dropped0 inrecords; receivedRSSI-67..-63dBm.
CONFIRMED valid transmitted channel11 packets are present; simple claim that all
channel11 source packets are malformed is DISPROVEN. It does not prove all C3
misses were transmitted, or eliminate receiver-specific RF sensitivity/interference.
Analysis20261005_sync_owner_nrf11_comparison.json:241unique inferred counters,
62candidate C3lost/nRFpositive associations. Coarse hostclock residual0.593..0.798s,
2-second repeatingfixture,2ambiguous packets; exact RFcounter alignment unproven.
Do not claim62 exact independently verified missed packets.

Read-only ROMcross-check: rev3bodyr_lld_test_freq2chnl0x40029c9e..0x40029cca,
publictrampoline0x40001318. Branches input0->37,12->38,39->39;input1..11->input-1,
othernonzero exceptspecial->input-2 (caller bounds needed). Existing archivecaller
passesHCItestchannelbyte+1 and storeslow6return inactivity+22. Nordic frequency
formula forlogical11 is28MHzoffset; HCItestfrequencyindex13 maps tointernal11.
Thus usinglogical11 inrecoveredchannel field matches stock conversion; blindly
adding2 or usingDTMindex13 asrawfield would contradict this evidence. Actual
radio tuning/error cause stillUNKNOWN; no runtime channel/MMIO patch made.

Next: inspect channel11 baseband/PHY programming and raw error flags against
stock ACL/DTM and H4 paths; distinguish analog receive sensitivity, calibration/
channel conversion and packet processing. Current blocker is receiver reliability,
not nativeAPIacceptance or absence of valid channel11 transmissions.
IDFfff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.


## Per-channel raw status qualification / descriptor radio field — 2026-10-05

Added read-only error evidence to existing observation SPSC ring: full statusword
plus per-channel nonempty-error mask and first status, aggregation/logging on normal
task. Controller callback onlycopies compact fixed record, noallocation/logging.
Status-only image3f9d0544a47a9de7df46003c6b15f186fe5425374a13842df4aeb0ff95055e31
build/headercheck/flashPASS. ActualELF observationring512bytes (+128), two arrays
296each (+592), total720B extra static diagnostic RAM. Post-RX percopyyield added.

CONFIRMED20261005_channel_status_nrf11_* exit0:2283valid/513lost of2796 (18.348%),
LC3errors0/native2278valid/508missing/bad0, clean1, connected1/disconnected1,
gate10/seqskips10 (5valid/5lost withheld), ownedEOF11184/requeued2795/
completion_bad0, noassert/watchdog. nRF234records/230CRCvalidfixturematched,
config1/stop1. Channel11C3good/error counts27/23,20/14,31/15 across threecopies:
DISPROVEN permanent inability to receive channel11; valid reception varies by run.
All aggregate error values low-nibble8; perchannelmask0100 and firststatus0048.

CONFIRMED prior controlledDTM CRC-only fault20260929: CRCINIT555555->555554
changed descriptor+2status0040->0048 withsame37-bytepacket length. Thusbit3 is
confirmedCRCfailure inthatDTMmode; LIKELY same meaning inreusedBISreceivepath.
StockROMr_lld_con_rx4001a2be readsdescriptor+2,4001a30e masks8 and branches to
rejection;4001a318 separatelyrejectsmask66. Do not transferACL66 rejection into
BIS: goodDTM0040 would failit. Existinglow-nibbleguardretained; nobadCRCpayload
accepted/masked/decoded. Evidence20261005_c3_con_rx_status.dis.

Analysis20261005_channel_status_nrf11_comparison.json yields47candidateC3lost/
nRFpositive associations, coarseclocklimits unchanged. Lossbursttrace256records/
overflow93 covers406lostcounters of513: incomplete detailtrace, not payloadringloss.
Do not treat this as exact or complete RFcountercorrelation.

Additional read-onlyROMfindingr_lld_con_rx_channel_assess40019d70:
descriptorbase mappedselector1000 +cursor*20 +6word; low8 passedthrough
rwip_rf+32RSSIconverter, high8 masked63 andsenttoassessmentcallback. Preserved
in20261005_c3_channel_assess_status.dis. Added thiswordtoobservationrecord plus
firstclean/errorradiowords perchannel and planned/reported-channelmismatchcounts.
Nonewundocumentedprototype. Installedradio-field image
62c62c1f5fdf4fdbfe20d9bb8c5a9cc5e6552bd9e0ac91b1639170e305e571d1
build/headercheck/flashPASS. Bounded20261005_channel_radio_nrf11_* inprogress.
Still owner-control route, nativepauseonceperbootON, continuous. IDF/C3/controller
versions unchanged. Next: distinguish channel identity mismatch from received
signal/error pattern; no PHY/calibration patch without evidence.


## Reported channel matches / weak C3 RSSI-style metadata — 2026-10-05

CONFIRMED radio-field run20261005_channel_radio_nrf11_* exit0:2635valid/199lost
of2834 (7.022%), LC3errors0/native2625valid/199missing/bad0, clean1,
connected1/disconnected1, gate10valid/seqskips10, ownedEOF11340/requeued2834/
completion_bad0, noassert/watchdog. nRF257records/247CRCvalidfixturematched,
config1/stop1. Source stopped and bothserialportsclosed. Installedimage
62c62c1f5fdf4fdbfe20d9bb8c5a9cc5e6552bd9e0ac91b1639170e305e571d1.
ActualELF observationring640B, twoadditionalradioarrays296B each, mismatchcounts16B;
+736B overstatus-onlydiagnostic, +1456B vsoriginalring/aggregates. Static/task-owned.

All fourcopy planned/reported-channel mismatchcounts0. Channel11 clean/error
counts37/40,31/36,33/43, error_mask0100/firststatus0048. Firstclean/errorwords
4ba3/4ba1,4ba3/4ba1,4ba2/4ba3. Highmasked6bits=11; low signedbytesclean-93,-93,-94,
error-95,-95,-93. First cleanchannel0lowbyteae=-82; channel31ad=-83; channel25
firsterrora0=-96. These are first samples, not RSSI distributions. Artifact
20261005_channel_radio_fields.json retainsrawvalues andsamplelimits.
ROMr_rf_rssi_convert4002e026..4002e02a onlysignextendslow8bits; preserveddisassembly
20261005_c3_rssi_convert.dis andpriorinitcallbackidentityrwip_rf+32 corroborate
conversion. No undocumentedcall/prototypeadded. Do not treat inter-chip RSSIoffsets
as calibratedabsolute differences. nRFchannel11range-67..-63dBm indicates much
strongerreceivedreporting thanC3, but calibration/antenna/placementcauseUNKNOWN.

LIKELY receiver RF signal quality or calibration/antenna behavior contributes;
not confirmed. Simple planned/channel-report mismatch disfavoured by all0counts;
this does not measure actual analog tuning. Pure fixedchannel11incompatibility
alreadyDISPROVEN bycleanC3packets. No CRCguard relaxation orRF/PHYregisterpoke.
Analysis20261005_channel_radio_nrf11_comparison.json:26candidateC3lost/nRFpositive
associations/243inferreduniquecounters; full199lossdetailtrace184records/overflow0.
Coarsehostclock/2sfixturelimits stillapply, not exactantenna-clockcorrelation.

Read-onlyconfiguration check: RX/TXantennaindex0, PHYstorageON/partialcalmode0,
USBPHYenabled/PLLtracking1000ms. BaselineNVSinit erases only onnormalpublic
NO_FREE_PAGES/NEW_VERSION conditions;flashargs excludeNVS. Stockphy_init.c logs
newcalibrationwhenregister_chipv7_phy returnsESP_CAL_DATA_CHECK_FAIL, savesvia
standardNVSpath. Its repeatedmessage alone is not proof ofbadcalibration, nor
permission to rewrite RF calibration. No customPHY/calibrationcallsadded.

Asked user for C3board/antenna type to make next physicalcomparison concrete.
Next: same-position/antenna check and compare task RSSImetadata with normal BLE,
then inspect channel-specific RF setup ifweakreport persists. H4 channelenum/setup
snippets examined do not supply verified matchingCRCstatus/descriptorlayout;
no H4mask/structure transplanted. IDF/C3/controller versions unchanged.

## Native transport-PDU validator corrected — 2026-10-05

CONFIRMED local official iso.h bt_iso_chan_io_qos.max_pdu describes link-layer
payload capacity, not encoded LC3 frame size. Existing validator incorrectly
accepted only155 despite qualified live BIGInfo MaxPDU200/LC3frame155.
Changed restricted validator to accept unspecified0 and the two tested capacities
155/200; other explicit sizes remain unsupported. It does not request changing
source parameters, expand copied payloads, or validate arbitrary transport profiles.
Added device contract checks200accepted/154and201rejected, restoring original QoS
before later tests. Build/headercheck/flashPASS, on-device native parameter/relay/
lifecycle/BIG/timeout, foreign BIG acceptance/timeout/generation and pending path
cancellation testsPASS. Noassert/Guru/watchdog in8-second boot capture;
serialclosed, no source started. This is contract verification, not another RF run.

Installed SHA25675a5e52f393fb677b932ee6143add2760f00f5e8555fec6d2e659067760de335.
Evidence20261005_native_pdu_contract_boot.log. IDF/C3revision/controller unchanged.

Initialization boundary review: actual esp_ble_iso_common_init registers GAPcallback
then calls bt_le_host_init. That creates host_mutex and scan infrastructure; the
current backend does not implement those stock host functions. A no-op successful
common_init would be incomplete. Native common/app GAPtypes and adapter event
translation are available locally; next build a component-owned callback/event
bridge with explicit readiness and lifetime, then integrate discovery. Do not link
stock HCIISOtransport blindly with CONFIG_BT_ISOdisabled or claim official-example
compatibility from a successful initializer alone. RF path stays unchanged.


## Static native GAP callback boundary implemented — 2026-10-05

Added c3_native_gap.c/include/c3_native_gap.h under isolated native-probe build.
Uses actual esp_ble_iso_gap_app_event_t and bt_le_gap_app_cb, no copied ABI.
One registering normal task owns callback; atomic task lease rejects duplicate
registration/foreign task access/ISR. emit accepts pointer-free native PA_SYNC,
PA_SYNC_LOST and BIGINFO_RECV only, dispatches synchronous private event copy;
callback may mutate its copy but must not retain pointer. No payload allocation,
queue, host initialization or controller modification. Recursive emit and clear
inside callback rejected. Caller must clear before deleting registering task;
forcible deletion while registered is unsupported. Static storage9bytes plus
alignment (owner4/callback4/dispatching1), one native event copy on task stack.

Build/native-headercheck/flashPASS. Device synthetic BIGInfo mutation/copy,
null/duplicate registration, null emit, unsupported pointer-bearing scan event,
recursive dispatch, clear duringcallback and postclear rejectionPASS. Existing
foreign BIG acceptance/timeout/generation, path cancellation and native lifecycle
probesPASS. Evidence20261005_native_gap_contract_boot.log; noassert/Guru/watchdog
in8secondbootcapture, serialclosed, no RF source started. PA event types compile
but live event forwarding, foreign-task negative runtime test and discovery
integration remain unqualified. This is not esp_ble_iso_common_init nor a claimed
working public GAP post_event implementation.

InstalledSHA256c907c0e815cf41dee17b6c4f96e8944dbeae8670da963f04c18574accc06e32a.
IDFfff9895c82d744c7237be8847347bdd1b07c6643/C3revision0.4/controller51d9dfd.
RF path unchanged; latest actual RF result remains7815valid/6lost (~78seconds),
not retested with this image. Next wire owner-verified PA/BIGInfo snapshots to this
bridge with explicit event ordering and loss teardown; then implement public
initialization readiness and scan payload ownership. Preserve existing NimBLE host.


## Live accepted BIGInfo forwarded through native GAP bridge — 2026-10-05

Added c3_native_gap_biginfo: field-by-field native event construction from an
accepted unencrypted c3_biginfo_t snapshot. Pointer-free synchronous callback;
no allocation/controller calls. PHY retains raw BIGInfo encoding as local
NimBLE ble_ll_sync.c and native common/app/gap.c adapter do; do not confuse this
with channel-QoS PHY bitfield or claim independent standards validation of that
existing adapter convention. Encryption0 follows decoder's rejected-encrypted
precondition. Helper itself does not certify arbitrary caller snapshots.

Live probe registers callback when owner binds, emits accepted BIGInfo before
native BIG sync request and before PA termination, clears registration after
clean receive teardown. Register failure rolls back relay binding. Callback
checks fixed transport fields; reports count/bad. Failed cleanup retains owner
rather than making callback/channel storage falsely reusable. No fabricated
PA-established event: address/timing snapshot not retained yet. PA lost event
forwarding and public init/discovery remain unfinished.

Build/headercheck/flashPASS. InstalledSHA256
1e6c70b078c6b59e1bf68c3f581e6b3bfe353ee17225be7813dcc65e7b42ef52.
20261005_native_gap_live_* PA-loss/reacquisition harness exit0. Announcement
handle1/count1/bad0 before BIGrequest, native GAP close rc0/count1/bad0.
Device contract probesPASS. Audio2440valid/94lost of2534 (3.7096%), decodererrors0,
selectedcopies2030/362/48 (410later-copy recoveries). Native2432valid/92missing/
bad0, intentionalgate8valid+2missing; clean1, connected/disconnected1,
ownedEOF10136/requeued2533/completion_bad0. Noassert/watchdog, source stopped,
serialclosed. Summary and radio JSON artifacts retained. No nRF capture here.

C3copy1channel11cleanmean-78 (58samples,-82..-78), channel31cleanmean-88
(44samples,-92..-85) and errorsmean-91 (9samples,-95..-89), weaker than prior
low-loss runs. LIKELY reception conditions contribute; no controlled placement
or calibration intervention, so causal explanation UNKNOWN. New bridge is before
RX/aftercleanup; code-placement/runtime confounds still prevent claiming no effect.
Previous0.077% long-session result remains separate; stable playback not declared.
IDFfff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.
Next retain complete PA event snapshots through a bounded host-to-owner mailbox,
then connect verified PA established/lost callbacks and public initialization.


## PA snapshots delivered through bounded native mailbox — 2026-10-05

Added8-slot SPSC PA mailbox in c3_native_gap.c:160bytes records+12atomiccounter
bytes. One serialized NimBLE host producer, registering owner task consumer;
normal-task-only enqueue, fixedcopy/noallocation/logging. Records carry complete
pointer-free PA established/lost native fields. Failed established status copies
only status and zeroes invalid fields. Address6bytes, SID, PHY, interval, clock
accuracy from exact public NimBLE fields; lost reason narrows to8bits exactly as
local stock native NimBLE adapter does (host reason, not invented HCI reason).
Drop counter is bootcumulative and acquisition stops if nonzero. No silent overwrite.
Owner drains on acquisition loops, before handoff and before callbackclear.
Initial build failed due native headers escaping PRIVATE component include scope;
fixed with NimBLE-facing probe wrapper, translation remains inside isolated
component. No include widening or guessed ABI. Probe-only integration remains.

Build/headercheck/flashPASS. InstalledSHA256
8f1662d0c25cb817c43b29aafd1a1b0bf2bbb32222a99c9b921602382212a439.
20261005_native_pa_bridge_* harness exit0: callback sequence established(handle1,
status0,SID0,PHY2,interval57), lost(reason13), established, BIGInfo, locallylost
(reason14), drainrc0/sync2/lost2/dropped0, clear0. These host reasons are emitted
raw per stockadapter. Event-order assertionPASS. Local termination record is
currently delivered at receive teardown, ~27seconds after handoff: this delay is
an explicit internal-bridge limitation, not public GAP callback compatibility.
Before public initializer integration, drain it promptly after PA release and
qualify callback ordering against BIG receive lifetime. Queue saturation/wrap
stress and foreign producer misuse remain untested; SPSC producer contract required.

Audio2217valid/4lost of2221 (0.18010%), decodeerrors0, selectedcopies1939/237/41
(278later-copy recoveries). Clean1, noassert/Guru/watchdog, source stoprc0,
serialclosed. SummaryJSON retained. No nRF capture. Existing reception variability
stillunresolved; this is an event bridge milestone, not RF sensitivity fix or
long-playback qualification. IDFfff9895c82d744c7237be8847347bdd1b07c6643,
C3rev0.4/controller51d9dfd unchanged. Next prompt local-stop dispatch, separate
NimBLE adapter from diagnostic code, then public init/readiness and scan-data storage.


## Prompt local PA stop receipt and adapter extraction — 2026-10-05

Moved NimBLE PA event translation and normal owner drain into c3_native_gap.c,
exposed via include/c3_native_gap_nimble.h with public NimBLE forward declaration
and esp_err/bool only. Removed diagnostic probe wrapper implementation/declarations.
Native header dependencies remain PRIVATE. Producer null/unsupported-event errors
are explicit. Existing SPSC mailbox and registered callback lifecycle unchanged.

Handoff now requires both controller activity release and acquire-load of cleared
periodic_sync_established flag. Host callback enqueues local-loss snapshot before
release-clearing that flag; owner drains before snapshot refresh/stock reset/RF
handoff. No fabricated PA loss or guessed controller ABI. Existing1second release
wait is bounded; missing receipt stops handoff. This fixes previous~27second local
PA-loss callback delay. Reentrant callbacks remain constrained by internal bridge.

Build/headercheck/flashPASS. InstalledSHA256
058d77feff937b8e05c8e5e86d8d8931338dd210b071738f878ceeda888df7f1.
Live20261005_native_pa_prompt_*: terminate log6002ms, native local-loss6008ms,
BIS snapshotrefresh6013ms, RFhandoff6251ms. Timestamp/order assertionPASS (6ms log
separation; not an antenna-clock latency measurement). PA established/lost/recovery/
BIGInfo/localstop order retained. Enddrainrc0/sync2/lost2/dropped0, clear0,
announcement1/bad0. Device native probesPASS.

Audio2597valid/6lost of2603 (0.23050%), decodeerrors0, selectedcopies2428/123/46
(169later-copy recoveries). Native2587valid/6missing/bad0; intentionalgate10valid.
Clean1, ownedEOF10416/requeued2603/completion_bad0. Noassert/Guru/watchdog reported.
Summary20261005_native_pa_prompt_summary.json. IDFfff9895c82d744c7237be8847347bdd1b07c6643,
C3revision0.4/controller51d9dfd. This is a targeted lifecycle qualification, not
proof of stable RF in all conditions. Native public common_init/scan still missing.
Next implement explicit initializer readiness tied to existing host and callback
owner; keep scan payload lifetime separate and reject unsupported initialization.


## Reusable service honors explicit stop policy — 2026-10-05

Added c3_bis_receiver_service_run_until_stop: same allocation-free owner/backend
loop, but a stop command returns after clean retirement/completion/disable rather
than automatically requesting another session. Existing service_run retains its
diagnostic restart behavior. Stop observed before finish/complete; an application
completion callback can leave START_PENDING for a later invocation. Unrequested
source disappearance can still rearm. All request_stop callers (including internal
native timeout) count as explicit under this policy; no distinct stop-reason API
introduced yet. No controller callback, radio descriptor or RF changes.

Host warnings-as-errors/ASan/UBSan service testsPASS: stop exits after1session/
0rearms/cleanidle; no-stop bounded2sessions/1rearm; prior restart-fromcallback and
failed-rearm gates preserved. Initial host commands lacked official esp_err/config
include paths; corrected include paths to esp_common and generated targetconfig.
No stub ABI or mocked receiver state introduced.

Baseline selects new policy for bounded frame-stop tests; existing cancellation
and default continuous diagnostics preserve prior service behavior. Target test
APP_STOP_FRAMES500/SESSIONS0, image1f300605e392add93cf8bdd7f553baabda04d1eae2e44e731bc18eea18475e57:
20261005_service_explicit_stop_* harness exit0. Command at500valid; alreadyqueued
work drained to502valid/1lost (0.1988%), decodeerrors0, selected469/21/12,
native492valid/1missing/bad0/gate10valid, clean1/completion_bad0. Returnedidle and
no session2 in55secondcapture while sender continued. Stop is asynchronous and
permits queued callbacks until cleanup; not an instantaneous payload cut-off.
Noassert/Guru/watchdog, sender stoprc0/serialclosed. Summary/order assertionsPASS.

Rebuilt/flashed continuous APP_STOP_FRAMES0/SESSIONS0 image
5dd6e869cf84f47d4b66bab1258fb2fffd6857a3004da57ed7747ba4025a8b63.
Nativeheadercheck and8second devicecontractbootPASS, nofault, serialclosed.
No live continuous RF run with that restored configuration in this step; previous
long/short reliability evidence remains separate. IDFfff9895c82d744c7237be8847347bdd1b07c6643,
C3rev0.4/controller51d9dfd. API completion is incremental: backend acquisition/RX
still partly baseline code. Next extract application encoded-frame consumer and
separate diagnostic/native relay bindings; postpone full official init/discovery.


## Reusable encoded frame consumer extracted — 2026-10-05

Added include/c3_bis_frame_sink.h and implementation in c3_bis_receiver.c:
application-owned fixed state, selected codec-frame length, optional callback/
context, valid/missing/rejected counters. Valid requires nonnull payload/exact
length; missing requiresNULL/0. Malformed input rejected before forwarding. Callback
borrows original frame/payload/metadata only during call; no queue/allocation,
controller operation, decoder or native diagnostic dependency. Serialized owner
operations; counters not cross-task atomic snapshots. Target state24bytes versus
prior8byte application counts (+16bytes). Existing native diagnostic hook remains
separate. Baseline counts through sink; initializes after BASE chooses frame size,
not pre-acquisition default37 or source transportMaxSDU200. First implementation
placed inittooearly; inspection caught this before build/flash and corrected it.

Host warnings-as-errors/ASan/UBSanPASS: valid/missing callback metadata/reference,
malformed length/null/badmissing rejection, no uninitialized forwarding, counts-only
use/reset. Existingservice sanitizer and nativeheadercheckPASS. Build/flashPASS;
explicit verify-flash digest matched completedbinary. InstalledSHA256
87f7ab1f3a8b870658078595f31e848bebc77b18114b1904eedd84d75c6bcafd.

20261005_frame_sink_live_* harness exit0:2649valid/18lost of2667 (0.674916%),
application sink2649/18/rejected0 exactlymatches SDU delivery. Decodererrors0,
selectedcopies2296/296/57 (353later-copy recoveries), native2639valid/18missing/
bad0/gate10valid, clean1/completion_bad0. Noassert/Guru/watchdog, senderstoprc0,
serialclosed. Hardware run uses counts-only sink; application callback forwarding
is hosttested, not separate live user sink. No RF path changes or reliability-fix
claim; earlier loss variability persists. SummaryJSON retained.

Added notes/receiver_application_api.md showing owner binding, borrowed lifetime,
codec versus transport sizes, asynchronous stop and explicit restart. No standalone
backend or public common_init claim. IDFfff9895c82d744c7237be8847347bdd1b07c6643,
C3revision0.4/controller51d9dfd. Next separate decoder/application routing and move
remaining acquisition/RX orchestration from baseline into a reusable backend.


## Post-RX reacquisition orchestration extracted — 2026-10-05

Moved receiver_backend_rearm gate/reset/receipt sequence from baseline into
c3_bis_reacquire.c/include/c3_bis_reacquire.h. Component-owned normal-task API
checks ACL-idle snapshot, released PA activity and inactive discovery; uses qualified
stock startup reset if managerbusy; requires idle afterwards; publishes acquisition
reset request and waits100*10ms for loggerreceipt1 before invoking application
scan-start callback. No heap, callbacks/ISR work or new undocumented declaration.
Normaltask/pointer checks added. Unsupported handoff configurations returnfalse.
The application must exclude new ACL ownership during call; snapshot is not a lock.
Reset atomics/context borrowed for call. Initial discovery and logger-state reset
implementation remain baseline hooks, so this is partial backend extraction.
No RF receive or scheduler programming change.

Build/nativeheadercheck/flashPASS. InstalledSHA256
13a449d3fce969df06ebef025621aae52d33a7cd2266f1072b2b02f4752fee59.
20261005_reacquire_component_* PA-loss/recovery harness exit0. Clean RXend39139ms,
freshscanstart39212ms rc0, session2begin39218ms. Ordering assertionPASS, no ownership
or resetreceipt failure. Proves componentrearm returns success and begins fresh
acquisition; no secondstream received in this test. Source stopped/serialclosed,
receiver remains in continuous acquisition. Native contractprobesPASS.

Firstsession2585valid/119lost of2704 (4.40089%), decodererrors0,
selectedcopies2434/101/50 (151later-copy recoveries), native2577valid/117missing/
bad0/gate8valid+2missing, appsink2585/119/rejected0, clean1/completion_bad0.
Noassert/Guru/watchdog. Loss variability persists; extraction is not an RF fix.
SummaryJSON retained. IDFfff9895c82d744c7237be8847347bdd1b07c6643,
C3revision0.4/controller51d9dfd. Updated receiver_application_api.md with readiness,
reset wait and borrowed-state contracts. Next move initial acquisition/cancellation
orchestration into reusable backend and verify reconnect with a second source;
full official common_init/discovery remains postponed for stable playback focus.


## Acquisition cancellation extracted; hardware access blocked — 2026-10-05

Moved cancel_periodic_acquisition orchestration into c3_bis_reacquire.c as
c3_bis_acquisition_cancel with borrowed host/logger atomic state struct. Baseline
now constructs state references and delegates. Preserved pause/scan-cancel/
CreateSync-cancel/PA-terminate/slot-release sequence, bounded100*10ms polling,
accepted public errorcodes and final ownership checks. Added normal-task/null
state validation; unsupported handoff configurations returnfalse. Existing clearing
of PA flags after successful termination remains paired with required physical
slot release; not treated alone as proof. No RF/scheduler/ABI change or allocation.

TargetbuildPASS, nativeheadercheckPASS, existing owner service ASan/UBSanPASS.
Service tests do not exercise the extracted hardware cancellation routine.
New builtSHA256bbc216f632e6355cbfbb73a1a87282a559dcd96cc7764cb34a8278792a6815ab.
NOT FLASHED / HARDWARE UNVERIFIED. Last known flashed image remains
13a449d3fce969df06ebef025621aae52d33a7cd2266f1072b2b02f4752fee59.
No new RF run, packet-loss result, crash or assert in this step.

Current managed workspace-write sandbox denies both SSH connection to
192.168.11.224:22 (Operation not permitted) and serial open /dev/cu.usbmodem1301
(SerialException errno1 Operation not permitted). This is local access restriction,
not evidence of Debian/device failure. No escalation available under approval
policynever; no bypass or hardware changes attempted. Build/local tests remain
available. C3serial was not opened; no source started.

IDFfff9895c82d744c7237be8847347bdd1b07c6643/C3revision0.4/controller51d9dfd
unchanged. Updated receiver_application_api.md. Next after hardware access returns:
flash, run pending-CreateSync and established-PA cancellation gates, restore
continuous configuration, then test receiving a second broadcast after clean
reacquisition. Do not mark cancellation extraction qualified from build/service
host tests or continue invasive hardware changes before those receipts.


## Two-stream reconnect without receiver reset PASS — 2026-10-05

CONFIRMED: continuous image bbc216f632e6355cbfbb73a1a87282a559dcd96cc7764cb34a8278792a6815ab
built/flashed (esptool hash verified). Newly prepared two-stream harness executed
successfully: two task-owned bounded MT7925 broadcasts; only initial C3 reset.
Session1: valid2056/lost3 (0.1457%), late2, decoded2056/errors0, selected copies
1942/78/36. Session2: valid2050/lost29 (1.3949%), late0, decoded2050/errors0,
selected copies1909/0/141. Thus later-copy recoveries114 and141. Both sessions
clean=1, completion_bad=0, counters consistent, application sink rejected0.
Static owner acquired/released2/2, rejected0/in_use0/global0, replacement
constructor/cleanup completed2/bad0. Session3 discovery began after second cleanup;
this is expected continuous-service behavior, not a third received stream.
No reported asserts/watchdogs/task faults. Capture completed95s, serial closed,
both attempted owned sources stopped. Native header type check PASS.
Evidence: notes/evidence/20261005_two_stream_reconnect_{c3,host}.log,
_summary.json, _radio.json and build/flash logs. IDF commit
fff9895c82d744c7237be8847347bdd1b07c6643, C3rev0.4/controller51d9dfd.

UNKNOWN: higher second-session loss and zero selected middle-copy contribution.
Selection alone is not proof the middle receive slot failed: third-copy recovery
may overlap middle successes, and radio/channel differences remain confounders.
Do not infer universal reliability from these bounded passes. Next: inspect second
session per-copy reception/channel/timing evidence before changing RF settings;
then continue standalone backend/decoder separation and native API lifecycle.
Full public native initialization/discovery, broader profiles/stereo and I2S remain
unfinished. Cancellation/reconnect gates now qualified; previous sandbox blocker
is resolved by changed session permissions.


## Middle-slot refresh hardware qualification PASS — 2026-10-05

CONFIRMED: fresh two-stream run with image6a0fc0c19f4dbb03db96a89aa32f8076895b52fd84c20b10420670f258a7af84
restored second-session middle slot: slot1 data1863/missing168; selected middle151
frames and third38. Session1 valid1994/lost6 (0.300%), session2 valid2024/lost6
(0.296%), codec errors0, late0/3 respectively, rejected0, both clean=1.
All three second-session descriptor deltas positive. Old capture fails this
stronger three-slot condition (middle delta0); new capture passes. Timing/loss
improvement is observed, not a controlled claim that every remaining loss has
the same cause. No reported controller/task faults; static owner released2/2,
constructor/cleanup bad0; owned sources stopped and serial closed after95s.

Evidence: notes/evidence/20261005_middle_refresh_reconnect_{c3,host}.log,
_summary.json, build/flash logs; middle_refresh_regression.json compares the old
and new descriptor deltas. Harness check added while original capture process
was already running: offline regression record verifies the new stronger gate;
the original run summary itself reflects the earlier lifecycle-only criterion.
Plain C one-flag reset uses existing qualified copy offsets; no RF/PHY changes.
IDFfff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.
Next: reusable receiver backend extraction; retain three-slot reconnect gate.
Unresolved: intermittent RF losses/late frames, public native initializer/discovery,
stereo/broader transport support and production playback qualification. I2S deferred.


## Lost-PA recovery extracted and target-qualified — 2026-10-05

Moved service_reacquire_lost_sync controller/host sequencing into
c3_bis_acquisition_recover in c3_bis_reacquire.c. Main retains only ACL-idle and
scan-restart adapters. Preserved disable -> cancel scan -> bounded physical PA
release wait -> ACL/scan ownership gate -> logger reset request/receipt -> scan
restart ordering. Public normal-task entry validates borrowed pointers/context;
no manager reset, new ABI/layout, RF change or allocation. Failure retains disabled
acquisition. Handoff configuration only; other configurations return false.

CONFIRMED target gate: removed BASE then disabled periodic announcements, observed
lost PA, restarted discovery at4452ms, restored BASE/announcements, received2503
valid LC3 frames with7 missing (0.279%), late0/rejected0/codec errors0 and clean
session retirement. No reported faults, source stopped/serial closed after55s.
Built/flashed hash verified image
cff36acade70274877028297e778e3a2d6668b31a24a5d1275b6298e2b4dad3a.
Existing cancellation/reacquisition host suite and native header contract PASS;
new lost-PA path qualified by target experiment, not that older host model suite.
Evidence notes/evidence/20261005_recovery_component_{c3,host}.log, _summary.json,
build/flash logs. IDFfff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.
Middle-slot per-stream refresh retained. This short run is not RF reliability proof.
Next: isolate stream acquisition/profile selection and RX loop adapters; application
still owns initial scanning/logger/GAP integration and decoder orchestration.


## BASE/transport profile boundary extracted and qualified — 2026-10-05

Added plain-C c3_bis_profile.c/include/c3_bis_profile.h. Pure task-owned selector
combines an already accepted mono BASE selection with BIGInfo and copy capacity;
outputs codec frame size/rate/PCM samples and estimated presentation timing.
Keeps codec155 separate from transport MaxSDU200. Reuses c3_bis_timing_build;
rejects unsupported profile/bounds without modifying caller output. No radio,
decoder open, logging or allocation. Baseline BASE-required path uses this before
configure_bis, then supplies frame size/timing/rate to sink and decoder. Legacy
non-BASE diagnostic path unchanged. No new undocumented declarations.

Host ASan/UBSan warnings-as-errors check PASS: 48k155 with200 transport, copy and
MaxSDU bounds, framed/unsupported rate/multi-BIS rejection, output unchanged,
24k60 selection. Native actual-header contract PASS. Initial direct Ninja CMake
regeneration lacked IDF_PATH; full existing build wrapper resolved environment.
Build/flash hash verified image
c7dff56dbae31344f6aa1e96f62e518014f17b7ca64f7d17828359747edbc53a.
CONFIRMED hardware two-stream gate PASS:1940 valid/3 lost (0.1544%) then2110
valid/6 lost (0.2836%), both clean, zero late/rejected/decoder errors. Stronger
all-three-slots-reacquired check passed, middle recovered82 then85 frames;
third recovered34 each. No reset between streams, no reported faults. Sources
stopped, serial closed after95s. This is not general RF stability certification.
Evidence notes/evidence/20261005_profile_reconnect_{c3,host}.log, _summary.json,
build/flash logs and20261005_profile_host.log.
IDFfff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.
Next: extract PA-to-RX ownership handoff; baseline still owns acquisition snapshots,
logger/GAP adapters, receive loop and decoder diagnostics. Full native initializer,
stereo live reception, broader formats and I2S remain unfinished.


## PA-to-RX release boundary extracted and qualified — 2026-10-06

Added c3_bis_acquisition_release_for_rx in the existing reacquisition component.
Owner supplies borrowed acquisition-enabled/PA-established/handle atomics. Preserved
sequence: disable acquisition, cancel scanning, verify inactive, terminate accepted
PA, wait bounded100*10ms for BOTH physical activity release and host-established
false. Host callback queues native local-loss snapshot before release flag. Caller
still drains that queue before refreshing candidate/manager reset/RX configuration.
No manual host-flag clearing, new undocumented ABI, allocation or RF change.
Unsupported backend configurations returnfalse; failures retain disabled acquisition.

CONFIRMED: target build/flash hash verified image
f554c14d110902f70d15937d29bc7db0fefd521534f0e13f216fac46b89b3a24.
Two-stream/no-reset gate passed with fresh descriptor delivery in all3 slots.
Session1 valid2060/lost2 (0.0970%), late3; session2 valid2021/lost14 (0.6880%), late0.
Decoder/rejected/completion errors0, both clean, later-copy recoveries106/103.
No reported controller/task faults; owned sources stopped and serial closed95s.
Host ASan/UBSan suite extended: physical release alone fails, host release alone
fails, both receipts succeed. Runtime stubs remain test-only, not target ABI evidence.
Native actual-header contract PASS. Short runs do not establish production reliability.
Evidence retains start-date prefix: notes/evidence/20261005_handoff_component_{c3,host}.log,
_summary.json, build/flash logs and _host_model.log. IDF
fff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.
Next: isolate candidate freshness/plan preparation and component-owned RX orchestration;
full native initializer/discovery, stereo live receive and production playback remain.


## Candidate refresh and controller-domain plan preparation extracted — 2026-10-06

Added c3_bis_handoff_refresh and c3_bis_handoff_prepare in existing handoff module.
Refresh requires physical PA release, same transport/nonolder payload_count; uses
local snapshots and leaves outputs unchanged if refused. Owner task only. Prepare
preserves manager inventory/20*10ms idle wait, ACL-idle + scan-inactive checks before
qualified stock reset, postreset-idle check and future-plan advance in current
controller coarse/fine domain. Added exact clock-range validation. No scheduler
insertion, RF change, allocation or guessed ABI. Synthetic/non-live diagnostic
paths retain old time/anchor handling. Freshness warmup and native callback draining
remain in baseline; these functions are not a standalone receiver initializer.

CONFIRMED: build/flash hash verified image
cad06bd9496464271aa91175bf40c53b0f5361987560c71a21a79ce3bf7ed72c.
Target two-stream gate PASS, all3 descriptor slots fresh after reconnect.
1979valid/3lost (0.1514%) then2130valid/3lost (0.1406%); late3/0; rejected and
codec/completion errors0; both clean. Later-copy recoveries125/109. Second stream
fresh payload_count325->332, stock-reset clockshift0 continuous1, future_plan1.
No reported faults, sources stopped/serial closed after95s. Native header contract
PASS. Bounded success does not certify arbitrary broadcasters or production loss.
Evidence notes/evidence/20261006_plan_component_{c3,host}.log, _summary.json,
build/flash logs. IDFfff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.
Next: separate component-owned receive loop and application decoder/diagnostics,
then connect reusable backend to native lifecycle. Full init/discovery and stereo
live RX remain unfinished; I2S deferred.


## Active receive task loop extracted and target-qualified — 2026-10-06

Added c3_bis_rx_loop.c/include/c3_bis_rx_loop.h. Blocking owner-task loop owns
radio/completion drain, run-duration policy, completion-quota settling and tick
cadence. Borrowed hooks poll native commands before radio drain, consume/decode
SDUs afterward, then apply application stop/control/silence policy/progress logs.
No heap/ISR callback changes. Rejects invalid pointers/task context/zero-tick period;
true means stop policy fired, NOT cleanup success. Existing shutdown/retirement
sequence remains in baseline and still drains while retiring. Diagnostic non-live
loop unchanged. Progress summary now occurs before time-limit policy on the stop
iteration (normal task only); control and silence checks remain before both.

CONFIRMED: target build/flash hash verified image
753acaa3c1dee8767ea8d795461f7db3b23b71b07a9ce195172b278b1dd745f7.
Two-stream/no-reset gate PASS with fresh packets in all3 slots. Session1 valid1908/
lost53 (2.7027%), session2 valid2170/lost2 (0.0921%). Codec/rejected/completion
errors0, late0 both, both clean. No reported faults, sources stopped/serial closed.
Investigated higher first-run loss: ring_drops0, SDU input/output_drops0,pending0;
completion groups had52 mask0 (all3 missing), no partial/bad completions. Thus
not a shown application queue-drop/late-decoder failure; underlying radio/timing
cause remains UNKNOWN. Do not claim regression ruled out or production RF solved.
Native actual-header contract PASS. Evidence notes/evidence/20261006_rx_loop_component
_{c3,host}.log,_summary.json,build/build_final/flash logs. IDF
fff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.
Next: component-owned retirement wait and shutdown receipts, then move radio start/
HCI listener into backend. Decoder/application diagnostics remain application hooks.
Full native init/discovery, stereo live reception and I2S still unfinished/deferred.


## Queued-radio retirement and HCI end boundary extracted — 2026-10-06

Added c3_bis_rx_retire/c3_bis_rx_end to existing receive-loop component. Retirement
preserves stop request,250ms owner-task wait with native poll/radio/completion/SDU
drains, final radio/completion drain and timer stop. False retains ownership and
baseline returns without HCI end. End preserves begin_stop -> public ble_gap_dtm_stop
-> existing bounded listener wait -> static-owner idle check -> timer stop. Receipt
reports submit_rc/confirmed/raw result; successful return also requires status0.
Caller still clears stale HCI receipt, owns listener, stops SDU worker and checks
its pending/restart-ready receipts before session clean. This is not full standalone
shutdown; failure injection/timeout hardware qualification remains pending.

Initial target compile caught uint32_t* vs unsigned* mismatch in wait adapter
(RV toolchain uint32_t is unsigned long). Fixed by local unsigned receipt then
value assignment, no cast/ABI guess. Build/flash hash verified image
5a54499712239632659656638c2af2cbf10ea7a1bb25ce5c0c71633f7c0c7b1a.
CONFIRMED target two-stream gate PASS: queue_retired1, HCI submit0/confirmed1/status0,
static owner released and complete cleanup clean1 in both sessions. All3 audio
slots reacquired. Valid1932/lost26 (1.3279%) then2209/lost3 (0.1356%); no late,
rejected, codec/completion errors or reported controller faults. Later-copy recovery
106/99. Owned sources stopped and serial closed95s. Native actual-header check PASS.
No RF/ISR allocation changes; loss remains variable and production reliability unknown.
Evidence notes/evidence/20261006_retirement_component_{c3,host}.log,_summary.json,
build_initial/build/flash logs. IDFfff9895c82d744c7237be8847347bdd1b07c6643,
C3rev0.4/controller51d9dfd.
Next: extract startup/HCI event listener into backend, then SDU worker final receipts.
Public native initialization/discovery and stereo live playback remain incomplete.


## HCI RX listener and start/end lifecycle extracted — 2026-10-06

Moved DTM TEST_UPDATE listener/state, normal-task bounded receipt wait, enhanced
RX start command and HCI Test End into c3_bis_rx_loop.c component backend. Callback
only encodes event/status/counter into one atomic word; no logging or allocation.
Application still owns advertising policy, installs the already-qualified static RX
owner, controls dtm_test_active, and decides failure recovery. Registration rejects
a second listener; listener stays registered through queue/HCI/SDU cleanup and is
unregistered by application afterward. Error paths stop timer and listener as before;
registration failure now clears dtm_test_active. End waits bounded3000ms. Start only
returns after status-zero START event; this is DTM infrastructure for the existing
stock BIS path, not a native ISO controller API. No guessed NimBLE ABI: signatures,
event values/fields checked in local public ble_gap.h.

Build/flash successful; hash verified image
96f540a949682bd4763d23bf11466dd2ef4ee456c6b3f302d6c8435bedb467cd.
Target two-stream/no-reset gate PASS. Start/end listeners re-registered each time;
HCI end status0 confirmed and retirement/session clean twice. All3 slots active.
Session1 valid1967/lost2 (0.1016%), late6; session2 valid2095/lost3 (0.1430%),
late0; decoder/rejected/completion errors0, later-copy recovery106/98. No reported
faults. Runner's final SSH cleanup attempt reported Permission denied; independently
checked and stopped/confirmed inactive both task-owned sender units. Serial capture
95s completed. Native ISO actual-header type check PASS. Evidence
notes/evidence/20261006_host_boundary_{c3,host}.log,_summary.json, build/configure/
final/flash logs. IDF fff9895c82d744c7237be8847347bdd1b07c6643/C3rev0.4/controller51d9dfd.

Next: extract SDU worker lifecycle/receipt, then integrate selected BASE and ISO
payload semantics behind backend. Remaining: full public native initialization and
scan/announcement ownership, broader/stereo profiles, long-run RF qualification,
I2S playback. Loss varies by run; these two passing short sessions aren't a general
reliability claim.

## SDU worker lifecycle boundary — 2026-10-06

The receiver component now owns SDU worker start/stop and restart readiness.
Application provides its existing bounded consumer for eight post-stop calls;
LC3 decode and output diagnostics remain in the app. This reduces lifecycle
coupling but does not expose `esp_ble_iso_data_ind` or claim native HCI ISO
compatibility. Two-stream target reconnect passed with worker cleanup clean in
both runs, all three RF copy slots reacquired, and zero decode errors. Counts:
1927 valid/2 lost then 1930 valid/4 lost. See findings and
`notes/evidence/20261006_sdu_boundary_idfpy_summary.json`.

Next adapter seam: define an owned ISO-SDU delivery record from the current
worker delivery (payload, length, sequence/counter, timestamp, validity), keeping
its storage lifetime explicit. Compare it with the actual IDF public ISO data
callback contract before naming it as a compatible API; decoder and eventual
stereo PCM sink stay downstream.

## Native receive callback comparison — local IDF source

The Zephyr-facing channel contract in
`components/bt/esp_ble_iso/include/zephyr/bluetooth/iso.h` is
`bt_iso_chan_ops.recv(chan, info, data, len)`. `bt_iso_recv_info` carries a
32-bit timestamp (valid only with `BT_ISO_FLAGS_TS`), 16-bit first-fragment
sequence number, and flags. The callback's `data` is borrowed for the call; the
API does not give the application an owned buffer. The NimBLE adapter reaches
this callback from ISO task dispatch; the Bluedroid path instead routes through
`bt_le_iso_rx` and explicitly allocates/copies before posting to its ISO task.
The common header aliases the Zephyr types; it does not add an independent
receive-callback ABI.

Current C3 fixture delivery is a copied fixed record with 16-bit event counter,
validity, selected subevent, fixed payload, and 64-bit controller-derived anchor,
sync and presentation times. It is therefore a useful internal value-delivery
model, but is not layout or semantic compatible yet: timestamp units/range differ,
there is no native flag mapping or fragment metadata, and only one unframed
48-kHz mono fixture profile is handled. Next implementation step is a documented
conversion/view API which retains the component-owned value record and maps its
fields only when their meanings are confirmed; no native struct cast or pointer
escape should be used.

## 2026-10-07 — owned delivery and validated borrowed view

`c3_bis_sdu_view.h` now separates the fixed owned delivery from its borrowed
application view, without depending on FreeRTOS or `esp_err.h`. The pure-C
`c3_bis_sdu_view()` conversion rejects valid records with zero/oversize payloads
and missing records with nonzero length; refusal leaves output untouched.
Receiver dispatch uses the conversion before updating delivered-frame counters
or invoking the application. Payload borrowing lasts only as long as the owned
value remains alive and unchanged. No allocation or additional packet copy.

Source evidence: `c3_bis_plan_build()` initializes its local event counter from
BIGInfo.Payload_Count low16, and `c3_bis_plan_advance()` increments it for skipped
ISO intervals in the qualified BN1 mode. Public native receive metadata instead
comes from HCI ISO SDU header `sn` and optional `ts` in
`components/bt/esp_ble_iso/host/iso/iso.c:bt_iso_recv`. The parser sets TS only
when the incoming HCI packet supplies that field; without it timestamp is zero
and TS is clear. Therefore local half-us anchor/presentation references do not
establish a native timestamp or a native SDU sequence-number origin. Native
sequence mapping remains UNKNOWN. Existing application `event_counter` and
controller clock fields keep their explicit local meanings.

## 2026-10-07 — audit correction and explicit receiver SDU numbering

The restricted native relay was already delivering `esp_ble_iso_recv_info_t`
through the actual channel receive callback. Earlier status text suggesting the
callback adapter had not been implemented understated this existing support.
It supplies receiver-generated numbering relative to the first observed SDU,
with TS clear and ts=0. This does not recover the sender's host HCI sequence
origin. Compatibility remains restricted by backend discovery/ownership/profile.

Extracted that numbering into a pure-C fixed-state helper. Only forward BN1 event
counters advance state; duplicate and stale records leave both state and output
unchanged. The relay validates nonempty bounded valid payloads before connection,
filters duplicate/stale records before refreshing its valid-data timeout, and
advances numbering while OUTPUT is disabled so reinstating the path preserves
any omitted SDU gap. Reset occurs on bind and new BIG-sync acceptance. The
native timestamp flag remains clear, which the actual native header explicitly
allows. Estimated presentation references are not substituted for HCI timestamps.

Native probe cases now cover duplicate/stale valid records, null valid payload,
and callback numbering across a gated SDU in addition to existing wrap and
restart/timeout checks. These prove the restricted local numbering policy and
receive API behavior; they do not establish general ISOAL, framed SDUs, BN>1,
or a transmitter sequence-number correspondence.

## 2026-10-07 — periodic advertising payload ownership and initialization audit

Stock esp_ble_iso_common_init registers a GAP callback and starts bt_le_host_init,
which creates scan/mutex/ISO/task infrastructure. The isolated C3 backend already
has owners for scanning and reception; the stock CONFIG_BT_ISO component remains
disabled to avoid duplicate public symbols. Full public initialization cannot
be claimed from callback registration alone. Native initialization integration
therefore remains open while its discovery inputs are implemented individually.

Added BT_LE_GAP_APP_EVENT_PA_SYNC_RECV forwarding from NimBLE periodic reports.
The public common header aliases the native event struct but has no separate
ESP macro for this particular internal event enum. Native stock gap.c forwards
this event and frees its data after callback completion. C3 uses the same event
fields with fixed storage and borrowed callback lifetime: queue copies report
bytes, emit makes a private payload copy, callback must neither retain nor free
it. A255-byte source buffer is never retained. Status and handle are preserved;
fragments remain fragments, not fabricated complete announcements.

Eight ordered slots total2240 bytes (pa_ring symbol size0x8c0), +2048 bytes over
the pointer-free ring. Each normal-task emit uses255 bytes of stack payload.
No allocation/controller ISR change. Queue admission requires a registering
owner; optional report data leaves two slots for established/lost receipts.
Report overflow increments a separate counter and forces the next admitted
report's public data_status to2 (truncated), invalidating any broken chain.
Lifecycle overflow still increments the original fatal loss counter. The native
probe uses the existing512-byte static task reassembler, resetting on sync/lost,
to inspect complete BASE without retaining callback pointers.

Initial hardware attempt passed payload-copy tests and first audio stream but
failed second acquisition on queue-loss receipt. Repeated report fragments during
rearm/startup diagnostics filled the previously lifecycle-only queue. No reported
controller fault; source cleaned up after timeout. Owner admission and lifecycle
reservation/fragment invalidation were added before retry. Preserve this failed
attempt as evidence, not a reconnect pass:20261007_native_pa_payload_{c3,host}.log.


### Complete extended advertisements (2026-10-07)

Native EXT_SCAN_RECV now forwards complete periodic-capable NimBLE reports,
using stock address/SID/PHY/interval/status translation. Queue/dispatch own
payload copies; callback data is borrowed and must neither be freed nor retained.
Fragmented extended reports return NOT_SUPPORTED. Scan report drops are separate
from PA chain loss. Shared ordered ring is2272 bytes (+32).

Two-stream hardware test passed payload lifetime/status checks, broadcaster
address/type/SID verification and BASE-to-candidate agreement before handoff
(48kHz/155 bytes both). One optional PA report dropped in second acquisition;
fragment invalidation recovered BASE, no lifecycle loss or native callback error.
Evidence:20261007_native_ext_discovery_summary.json and matching C3/host logs.
Public common_init and native scan request ownership remain unimplemented;
callback discovery observation alone does not make official applications reusable.


### Restricted scan adapter (2026-10-07)

c3_native_scan.c now validates actual bt_le_scan_param and translates supported
1M unlimited scan requests to NimBLE. Active/passive and window/interval are
applied; nonzero native options, timeout and coded parameters are explicitly
unsupported. Duplicate filtering is an explicit backend argument. Existing
acquisition start/stop/rearm uses the adapter; no new allocations or callbacks
in controller context. Real native-header/build/refusal checks and two live
fixture sessions passed acquisition/rearm. One late audio delivery occurred;
first native advertiser identity was unobserved, BASE verified both sessions.
Public bt_le_scan_start/stop, external scan ownership and common_init are still
pending. Next ensure callback registration precedes discovery so duplicate
filtering cannot hide the first advertisement.


### Follow-up — callback registration before scan

Confirmed code ordering issue: on_sync previously started discovery before
receiver_backend_prepare registered the native observer; rearm likewise started
scan before the next prepare. Native-probe startup now defers discovery until
registration and host synchronization. Rearm resets acquisition state but defers
scan until next prepare. Non-native startup unchanged. Build/header check/flash
PASS; installed SHA-25686a9c1994d9631e4da3dfc4e491f47a5e9afe858d6e8f1cd1d95a96992c55b4e.

Live two-stream test:1875valid/3lost then2181valid/4lost, zero decoder errors.
Both native advertiser identities and BASE candidates verified (source1/1,
BASE1/1); scan reports1/2, scan/lifecycle drops0. First optional PA report drops4,
complete_BASE3; second drops0, complete_BASE2. Fragment invalidation recovered.
Late delivery counts3/2, max lateness440/798us: CONFIRMED remaining deadline
issue, not attributed to scanning without evidence. Both sessions cleaned up;
no reported controller fault. Evidence20261007_native_scan_order_{c3,host}.log
and _summary.json. Short fixture test proves registration ordering and working
scan/rearm, not general application ownership or production stability.

Next isolate the late-delivery timestamps/task load and implement external scan
ownership; public common_init remains pending. No stereo/encrypted/phone
interoperability claim.


## 2026-10-07 — Persistent application stop/idle/start service

IDF fff9895c82d744c7237be8847347bdd1b07c6643; C3rev0.4/controller51d9dfd.
Added c3_bis_receiver_service_run_controlled: explicit application stop completes
normal cleanup, disables acquisition, then waits on the same static owner task
for application START_PENDING. No automatic discovery while stopped. Source
termination/loss without application stop still rearms automatically. Baseline
continuous builds now use this service, preserving bounded/cancel experiment
routes. Rearm still requires qualified controller/activity/queue receipts and
callback registration precedes scanning. No public common_init claim.

Separated owner timeout retirement (request_retire) from application stop.
Native relay timeout uses retirement; native explicit BIG terminate remains an
application stop. Automatic retirement never clears a concurrent application
stop flag. Session initialization resets counters/flags before publishing
ACQUIRING, fixing the window where an accepted foreign stop could be erased by
begin. Plain C/no heap additions to receive paths. Test-only foreign task uses
static1024-byte stack and static task object; disabled by default.

Host lifecycle tests with C11 warnings-as-errors ASan/UBSan PASS: application
stop/queued restart, automatic retirement without application wait, failed
rearm, bounded completion. Initial host attempt lacked sdkconfig include; then
an old relative-counter assertion needed reset after added cases. Corrected
before flash. Build and actual native-header gate PASS.

Hardware probe requests stop from a foreign task after>=200 valid frames, waits
for IDLE, confirms it remains IDLE1500ms, then queues start. Test-only firmware
option C3_BIS_APP_RESTART_PROBE=ON; installed build intentionally performs this
one-time stop/restart on boot. Harness stops owned first source before second
BIG launch so early application stop cannot leave overlapping broadcasters.
First image e8096df8fd28f7696cad5e45a30f266ce6c8b10a21a768292e01b1bd4ab02433
passed foreign stop/idle/start and clean2-stream receive; two true late-first
offers in session2, not late duplicates. Evidence20261007_application_control.

Final installed SHA-256:
ca7b794e7c8338bc4eb83884166e33999d99e1d5a7aa925da0f52fdbe594d08b.
Final hardware foreign stop/idle1500ms/start PASS; clean sessions203valid/2lost
then2060valid/5lost, decodererrors0/nativecallbackbad0/completion_bad0. Native
source and BASE verified both, scan/lifecycle/optional PA drops0. Session2 had
3 late-first offers and0 late duplicates: CONFIRMED remaining deadline issue,
not solved by lifecycle work. Source disappearance led to session3 discovery,
confirming automatic reacquisition remains enabled. These short/unequal sessions
are control tests, not an RF-loss qualification. Evidence:
notes/evidence/20261007_application_control_final_{c3,host}.log and _summary.json.

Next expose reusable application discovery/selection/initialization independent
of probe callbacks; retain true late-first diagnostics for task-load/timestamp
investigation. Stereo/live encrypted/general broadcast profiles and I2S remain
unfinished/deferred. Final capture cleanup/result recorded below.


## 2026-10-07 — Runtime broadcaster selection

IDF fff9895c82d744c7237be8847347bdd1b07c6643; C3rev0.4/controller51d9dfd.
Added component APIs select/get_selection/source_matches using copied24-bit
Broadcast_ID and optional exact address/type/SID. NULL source means any advertiser
with matching ID. Set only while IDLE; START_PENDING/acquiring/receiving/stopping
refuse changes. request_start shares a nonblocking atomic flag guard so selection
copy finishes before command publication. Readers/writers never spin; contention
returns false and normal-task callers can retry. Output unchanged on failed read.
ELF selection storage16 bytes + ready1 + guard1; no receive-path allocation/ISR
change. Application pointers are not retained. Startup compile settings now feed
this runtime API; acquisition logger and native observer use one shared target.
Selected target persists across automatic source-loss recovery. Native builds
with ID selection disabled no longer auto-sync the first arbitrary PA advertiser;
an application must supply a runtime target.

Host C11 warnings-as-errors ASan/UBSan selection/lifecycle tests PASS: invalid ID,
copied source lifetime, exact/ID-only match, refusal while pending/acquiring,
unchanged output, stop/restart and timeout recovery. Build/native-header gate/flash
PASS; installed SHA-256
f47bd1dd488ee1f2485bdfe8b1e0b65991ec1c0a8016edc56dea4b95ab1c80fe.
Hardware foreign-task idle selection change/readback/restore PASS, then restart
and automatic post-source-end acquisition PASS. Native source/BASE verified both,
all3 slots reacquired, no reported controller faults, decoder/native callback/
completion errors0. Test restores same fixture source before scanning; switching
between two different actual broadcasters remains UNKNOWN/not demonstrated.

Audio201valid/3lost and2084valid/15lost; first late-first1, second0, late-duplicates0.
Second-stream combined SDU loss15/2099 (~0.715%), greater than prior control run;
492 later-copy recoveries. No RF improvement claim. Cause of this variation
UNKNOWN; this change adds no active radio timing changes. First optional PA report
drops2 with BASE recovery; second0. Source/BASE checks still pass. Stop/selection
probe makes sessions unequal; this is a lifecycle/selection test, not production
loss qualification. Evidence20261007_runtime_selection_{c3,host}.log and
_summary.json. Sources stopped and serial closed. Final summary asserts runtime
selection, application restart, source-loss reacquisition and3-slot delivery.

Next replace probe-specific callback initialization with reusable application
attachment, then map supported native initialization into backend ownership.
General discovery catalogue, true multi-source switching, stereo/encrypted/live
phone interoperability remain pending. Retain deadline/loss follow-up.


## 2026-10-07 — Reusable native attachment and retirement failure propagation

IDF fff9895c82d744c7237be8847347bdd1b07c6643; C3rev0.4/controller51d9dfd.
Added c3_native_receiver.c/.h: owner-task attach accepts actual native
esp_ble_iso_init_info_t and esp_ble_iso_chan_t; copies GAP callback, retains
borrowed channel/QoS/ops until detach. Null input/duplicate ownership rejected.
GAP registration failure rolls back relay bind. No new host task/pool/radio ABI;
module adds owner4+channel4 bytes static state. Probe uses this reusable module
rather than assembling GAP/relay ownership itself. Attach precedes discovery.

Detach requires IDLE or queued START_PENDING and disconnected channel, drains
GAP, clears callback, unbinds relay, releases ownership. Acquisition/receiving/
stopping/failed refuse detach; failure retains binding. Native completion now
returns a receipt; baseline marks FAILED on retirement/callback validation failure.
Receiver service checks completion failure before scheduling rearm. New host test
verifies failed complete never rearms or accepts another start. Host C11
warnings-as-errors ASan/UBSan lifecycle and completion-failure tests PASS.
Target startup null/rollback/duplicate/active-refusal/detach/reuse tests PASS.

Initial implementation build/type gate/flash PASS; live tested image
5662f92c99276086647c198540f3ed935dc9f19d6e04a4fb0a156dcb6317d1ce.
Two clean source sessions201valid/0lost then2078valid/12lost; decoder/native/
completion errors0, native detach rc0 both. Source/BASE verified both, all3 slots
reacquired; application idle/selection/restart and source-loss rearm PASS. True
late-first2/3, late-duplicates0; second loss12/2090 (~0.574%) remains a timing/RF
qualification issue. PA optional/lifecycle/scan drops0. No observed asserts,
panics/watchdogs. Evidence20261007_native_attachment_{c3,host}.log/_summary.json.

Consumer audit found native type includes and MAX_CHAN0 header compatibility
were private, preventing downstream attachment header use. Exported them PUBLIC
only in isolated native builds; stock CONFIG_BT_ISO remains disabled. Baseline
main now includes c3_native_receiver.h as an application consumer and builds.
This does not enable stock controller ISO or allocate stock host channels.
Final built/flashed SHA-256
b7d4b674d0785370a3aca338f030280d7c65268408959e6167282a84dacf40ac.
Final consumer build/native-header gate and8-second source-off startup PASS:
attachment tests and initial acquisition begin, no reported faults. Final header-
export build was not separately subjected to the two-source RF test; the tested
attachment/service implementation is unchanged. Evidence
20261007_native_attachment_consumer_boot.log. Owned sources stopped, serialclosed.
One type-check command initially used build cwd and failed to find its script;
rerun from workspace PASS before experiment; not a controller failure.

CONFIRMED reusable existing-host attachment, rollback and guarded retirement.
UNKNOWN full public esp_ble_iso_common_init/high-level host/application reuse:
stock host initialization, independent discovery catalogue/ownership and complete
API remain pending. Next move application channel/callback setup out of diagnostic
probe and expose a reusable receiver session configuration/backend entrypoint.
Stereo/encryption/phone interoperability and I2S still unfinished/deferred.


## 2026-10-07 — Application-owned native channel configuration

IDF fff9895c82d744c7237be8847347bdd1b07c6643; C3rev0.4/controller51d9dfd.
Added c3_native_receiver_application_t and constructor using actual public native
structs: owned RX QoS, QoS, callback vector, channel and init info. Struct size64
bytes measured by ELF application symbol0x40. Constructor commits only after
validation, points QoS/ops to final output members (never temporary stack), copies
callback vector, builds RX-only2M/155-byte SDU/NSE3. Max_PDU0/155/200 accepted;
other capacities refused. Requires receiver IDLE/unattached. Storage must remain
address-stable and live through detach. No realtime allocation/controller change.
Probe's private static channel/QoS wiring replaced by application-owned factory;
live attachment uses app.info/app.channel. Diagnostic callbacks remain in probe,
so this is reusable channel construction, not fully extracted baseline backend.

Build/native-header type gate/flash PASS. Target constructor/profile/callback-
copy/unchanged-output and active-reinitialization refusal checks PASS, plus prior
attachment rollback/retirement checks. Installed SHA-256
fad1802508cf5c70f86c689c2ca56671a305fd6b3500b669dd49396edc0ea114.
Hardware foreign stop/idle/runtime selection/restart PASS; source/BASE verified
both and all3 receive slots reacquired; source-loss begins third acquisition.
Audio202valid/0lost then1821valid/21lost, decoder/native/completion errors0,
late-first0/0 and late-duplicates0/0. Second-stream loss21/1842 (~1.140%) greater
than prior tests, cause UNKNOWN. Lost SDUs appear across13 first-channel buckets,
including4..14,21,26,31,35; not confined to31/32. First-channel attribution does
not identify which copy/RF channel failed. No RF improvement/stability claim.
Retain loss investigation before broadening supported transports. Native PA/scan
observation still passes; no reported controller asserts/panics/watchdogs.
Evidence20261007_native_application_{c3,host}.log and _summary.json.

Functional harness now uses an owned cooperative stop file: after2 clean sessions
and third-acquisition receipt, retains1s fault tail then closes capture/serial and
owned sources normally.95s remains maximum runtime/failure bound. Stop file must
not preexist and is removed during cleanup. Actual test completed around42s,
removing~50s idle observation; not a production-duration qualification. Python
syntax check and real two-stream flow/cleanup PASS, no stop receipt left behind.

Next extract baseline backend/session orchestration so applications configure
channel/callbacks without diagnostic probe entrypoints; full common_init, general
host/announcement catalogue, stereo/encryption/phone interoperability remain
pending. No I2S work added. Loss/timestamp follow-up remains open.


## 2026-10-07 — reusable native session dispatch

- IDF commit: fff9895c82d744c7237be8847347bdd1b07c6643; C3 rev0.4;
  controller51d9dfd. Installed image SHA256:
  38a89ecccd6fa0c0e1785d818a36c0a9d978f60caf218548d8402fc414463d1a.
- CONFIRMED: moved normal-owner BIG sync request/profile construction,
  announcement, transport configure, frame dispatch, polling and disconnect
  behind c3_native_receiver APIs. Owner/unattached and NULL argument guards;
  output BIG pointer committed only on success. Probe retains observations and
  deliberate foreign-task mailbox tests. No undocumented ABI changes.
- Tests: native actual-header gate PASS; IDF warnings-as-errors build PASS;
  flashed and live tested. Unbound session refusal checks PASS on target.
  Evidence: notes/evidence/20261007_native_session_{c3.log,host.log,summary.json}.
  Two clean sessions, application stop/held-IDLE/restart, runtime selection
  copy/restore and source-loss reacquisition PASS. All three slots reacquired.
  202+2077 valid LC3 decodes; decoder/native/completion errors0; no reported
  asserts/resets/watchdogs. Serial closed and owned Debian sources stopped.
- CONFIRMED loss: first short session31/233 (13.30%), second14/2091 (0.67%).
  First session had29 missing already at171 decoded, before application stop;
  not explained by stop or decoder errors. Completion loss records include
  both no descriptor data and error-bearing descriptors. Second session had
  four late first-arrival offers (max796us), not four late PCM deliveries.
  UNKNOWN cause of elevated first-session RF/descriptor loss; do not claim
  stable playback or reception improvement from this structural extraction.
- Remaining: baseline still owns radio acquisition/programming/retirement;
  diagnostic callback implementation remains in probe. Native announcement
  callback precedes sync publication (callback-initiated sync unsupported).
  No common_init, stereo/encryption or production interoperability claim.
- Next experiment: extract backend callback wiring from diagnostic callbacks,
  define/validate announcement-initiated sync ordering, and investigate variable
  loss with bounded comparative evidence before production qualification.


## 2026-10-07 — live packed stereo and rejection classification

- Environment unchanged: IDF fff9895c82d744c7237be8847347bdd1b07c6643,
  C3 rev0.4, controller51d9dfd. Installed image SHA256
  d4dec312190e58cb4d8c80f6a89476b81edef0f8143b95d8e5fa609e4e2659c9.
- CONFIRMED implementation: live candidate selects one BIS1 with explicit FL|FR
  allocation; profile distinguishes per-channel frame bytes from complete SDU
  bytes. Fixed155-byte buffers admit16k/40x2 and24k/60x2, reject48k/100x2 or
  larger before handoff. Profile also checks complete SDU against MaxSDU/MaxPDU
  and copy capacity. Existing mono selector remains unchanged; receiver helper
  adds packed stereo. Separate left/right BIS scheduling is still unsupported.
- Task decoder now uses two independent LC3 histories for stereo and emits
  interleaved signed16-bit PCM. Missing SDUs conceal both channels together.
  Same static stereo object supports mono and closes both decoders on retirement.
  Target static object size3884bytes; encoded pools unchanged. Decoder open/close
  vendor allocations remain outside packet paths; wrapper decode adds no heap.
  Native callback receives the full packed SDU, not separate channel callbacks.
- Source tooling: Debian liblc3 fixture generator emits two distinct tones in
  L/R order; BASE advertises allocation3; bounded sender accepts80/120byte packed
  SDUs. Test harness supports --stereo24k, --second-mono and bounded source length.
- Tests: actual native header check and IDF warnings-as-errors builds PASS;
  host C11 ASan/UBSan BASE truncation/selection, profile combined-size/failure
  atomicity, candidate early-capacity rejection and clock wrap/classification
  tests PASS. Initial host clock test failed because SCP closed before copying
  the updated header; retry transferred it and the test passed. No device fault.
- CONFIRMED live stereo: evidence/20261007_stereo24k_{c3.log,host.log,summary.json}.
  Two sessions1852+1825valid pairs,30+159missing; all valid pairs had distinct L/R
  PCM and matching per-channel counts; no decoder/native/completion errors.
  Paired decode maxima5951/7464us, estimated presentation late0, minimum margins
  21235/21538us. Loss1.59%/8.01%; no production-stability claim.
- CONFIRMED final-image mixed regression:
  evidence/20261007_stereo_mono_clock_{c3.log,host.log,summary.json}.
  Stereo24k/120bytes:855valid pairs,2missing (0.233%), paired decode max5869us;
  subsequent mono48k/155bytes:1031valid,33missing (3.10%), max5635us. All three
  copy slots reacquired; clean retirement and next acquisition; no resets,
  asserts/watchdogs or decoder/native/completion errors. Estimated presentation
  late0; margins21818/24814us. Serial closed; owned Debian sources stopped.
- Rejections analysis: SDU queue/frame sink/ownership rejected0. Existing clock
  rejected count includes deliberately excluded repeated copies. Added duplicate
  and stale counters, retain aggregate for compatibility, report remaining
  invalid observations separately. Final run: duplicate1605/1604, stale0/0,
  invalid0/0. CONFIRMED these clock exclusions are not packet loss. Clock policy
  and CRC/error gates unchanged; do not accept damaged data to reduce a counter.
- UNKNOWN RF loss cause: previous stereo descriptors included raw status0048
  (CRC-failure bit empirically identified by earlier DTM changed-CRC experiment,
  with mode-specific caveat), plus losses with no usable descriptors. Variable
  loss remains unresolved and is not fixed by stereo or counter classification.
- Next: investigate actual receive-error/no-descriptor loss with controlled
  source comparison; qualify larger SDU transport before48k stereo. Two-BIS
  stereo, high-fidelity48k live stereo, encryption, common_init and I2S remain.


## 2026-10-07 — 48kHz packed stereo,200-byte SDUs

Environment: IDF fff9895c82d744c7237be8847347bdd1b07c6643; C3 rev0.4;
controller51d9dfd. Installed SHA256
3e21f0940b090345d139546481ff092501952bfaef6718569e9f2e5e9b12ec05.

CONFIRMED changes:
- Shared fixed SDU capacity200; descriptor copy records, deadline queues and
  first-payload diagnostic storage use it. Native pool capacity still read-only
 272; no native pool, RF/PHY or recovered descriptor layout changes. Length is
  still uint8_t with a compile-time capacity<=255 check. Native application
  constructor advertises200-byte receive capacity. Encoded200byte SDU is split
  into100byte FL/FR frames,48kHz/10ms, total160kb/s; vendor decoder open/close
  remain outside realtime packet paths. No new realtime allocation.
- Pure profile airtime guard: unencrypted2M packet4*(11+SDUbytes)us plus explicit
 24us capture margin must fit configured deadline; output unchanged on failure.
 200bytes require844us before margin.240/310byte stereo still rejected.
- Isolated long-PDU build option uses930us occupancy/900us stop and10000HUS
  overall reservation. Cold owner selects per-session timing:<=155bytes restore
 780/750;156..200bytes use930/900. Changes refused with live native receive
  object or invalid length. IRAM getters verified at40383d24/40383d2e,10bytes
  each; state in fixed DRAM. Packet/clock callbacks remain minimal.
- Long SDUs with subinterval<1130us are refused. This is a conservative
  experiment policy (930+200us rearm gap), NOT a proven silicon limit. The
  actual qualified source uses1198us spacing through standard MaxSDU/MaxPDU251
  while transmitting200byte SDUs matching BASE. ISO/SDU intervals stay10ms.
- Harness stops promptly on clean=0, owns bounded sources, supports stereo48k
  and explicit wider source. Existing mono is retained.

Failed experiments, analyzed before progressing:
- evidence/20261007_stereo48k200_c3.log:200byte payload with old750us deadline,
 0delivered,162nonempty error descriptors(raw0048); native sync timeout. No
  controller assert/reset. Too-short deadline is LIKELY, not alone proven.
- evidence/20261007_stereo48k200_long_c3.log:900/930 at994us spacing, only one
  erroneous descriptor, owned shutdown unconfirmed, clean0. Source stopped,
  object retained and device reset via next flash. DISPROVEN that extending the
  deadline alone makes tight three-copy200byte operation safe. Exact stall
  mechanism UNKNOWN; scheduling/rearm gap is LIKELY contributor.
- evidence/20261007_stereo48k200_wide_c3.log: widened source+5000us reservation
  gave912valid stereo pairs/5missing,0codec errors,8099us max paired decode,
  clean retirement and no presentation lateness. Following mono retained long
  timing and failed retirement after33valid frames. This identified the need to
  restore short timing per session; no unstable state was reused after failure.

Final verification:
- C11 warnings-as-errors ASan/UBSan: profile complete-size/PDU/airtime guards,
 200byte queue-tail copy and201byte rejection, candidate200byte acceptance and
 240byte rejection PASS. IDF build/native actual-header gate PASS. Target cold
  timing switch/refusal checks PASS. Flashed verified image above.
- evidence/20261007_stereo48k_dynamic_{c3.log,host.log,summary.json}: stereo824
  valid pairs/6missing(0.723%), all valid L/R pairs distinct, both decoder counts
 824 and both PLC counts6; paired decode max8252us, owner free stack688bytes.
  Subsequent mono1188valid/5missing(0.419%), decode max6134us. All three copy
  slots reacquired. Decoder/native/completion errors0; ring drops0; estimated
  presentation late0; minimum margins17942/22998us. Late first-arrival offers
 3/1 are not PCM presentation lateness. Clock exclusions duplicate1516/2195,
  stale/invalid0. Both clean retirement receipts and next acquisition verified.
  Serial closed and owned Debian sources stopped; no reported asserts,
  watchdogs or resets. Bounded15second sources, not long-run qualification.

Current limitations / next experiment:
- CONFIRMED48k stereo receive/decode only with qualified wider spacing and one
  unencrypted unframed BIS, BN1/PTO0/NSE3/IRC3/2M. Do not claim arbitrary48k
  Auracast source compatibility, phone interoperability, or tight994us support.
- UNKNOWN exact tight-spacing stall and variable RF loss. Need compare callback
  and programmer deadlines, or qualify a reduced-copy approach; retain the
  conservative rejection until evidence supports changing it. Source-wide
  test changed reservation as well as spacing, so it does not isolate spacing
  as the sole causal fix.44.1kHz, larger bitrates/stereo SDUs, two-BIS stereo,
  common_init and I2S remain unsupported/unimplemented.
- H4 comparison remains architectural: distinct event records, scratch slots
  and completion ledger confirmed by prior disassembly. No evidence yet that
  H4 uses our900us timeout or identical C3 hardware/register semantics.


## 2026-10-07 — defer tight spacing; expose admitted receiver capabilities
User directs decode optimization deferred and asks continued implementation.
Tight994us200byte support remains a compatibility blocker for that source subset,
not for receiver/APIintegration on admitted mono/24kstereo/wide48kstereo streams.
Do not claim it can necessarily be repaired later; exactcause remainsUNKNOWN.
Currentcode alreadycalls Espressifesp_lc3_dec_decode; examples reuse vendorcodec,
so migrating application wrappers doesnot automatically eliminate10.73mselapsed.

Added c3_native_receiver_get_capabilities: allocation-free/purecomponent query
forbuildmaxSDU,oneBIS,twomaxchannels,2M,NSE3,unencrypted/unframed andlong-PDU
minsubintervalpolicy. Explicittiming_diagnostic flag preventsdefault-OFF bypass
frombeinghidden. Itisnot an inventedofficialEspressiffunction. No stockABIchange.
Header/typecheck andIDFbuild PASS. Normalguardedimageflashed (diagnosticOFF),SHA256
19c89327cffe27c0ceac79ee9eb3c334f9b9408216bbcb9dd2a4bc3a7f0a4285.
Environment IDFfff9895c82d744c7237be8847347bdd1b07c6643,C3rev0.4/controller51d9dfd.
Evidence evidence/20261007_receiver_capabilities_boot.log: capability200bytes,
1130us,diagnostic0; constructor,timing,scan,attachment,GAPcopy,foreignsync,
pathcancellation andlifecycle targettestsPASS; discovery sessionbegin1,no
reportedassert/watchdog. Eightsecond bootcapture,not a newRFqualification.
Serialclosed,nosourcelaunched. Next extract backend/application orchestration
andremaining supportednativeAPIlifecycle,keepingprofileadmission explicit.


## 2026-10-07 — first reusable owner orchestration extraction
Environment IDFfff9895c82d744c7237be8847347bdd1b07c6643,C3rev0.4/controller51d9dfd.
Image63ce8f53ec64a49d350517239c0a67793ed4be9004dec3bda8956ee625d81081.
Added c3_bis_receiver_owner.c/include: fixed caller storage, copied callback
vector, readiness gate, framebinding afterprepare/unbindingbeforecomplete,
completionreceipterror marksFAILED. Existingservice handlesstop/rearm; adapter
createsno tasks,allocations orcontrollercalls. Baselineusesadapter insteadof
private readiness/framebinding orchestration; discovery/radio callbacks remain.
Full backendextraction NOT complete; nativeprobe observers stillused.
Tests: IDFbuild/actualheadergate/verifiedflash PASS. DebianC11-Wall-Wextra-Werror
ASan/UBSan owner failurepaths PASS: NULLrefusal,preparefailure blocksrun,
callbackvector copied,successfulprepare binds correctcontext,completefailure
marksFAILED,successfulcomplete clearsbinding/readiness. InitialSCPauthentication
failed;retry succeeded beforecompilation; nohosttest falselymarkedPASS.
CONFIRMED evidence/20261007_receiver_owner_extract_{c3.log,host.log,summary.json}:
wide48kstereo407valid/3lost(0.732%),42latercopyrecoveries; mono679valid/2lost
(0.294%),51recoveries; all3slotsreacquired,decodeerrors0,completionbad0,
clean2sessionsandnextacquisition, no reportedassert/watchdog. SDUlate0/5,
latefirstarrivaloffers1/0, notsameaspresentationlate. Bounded10secondsource;
notdurationqualification. Owned sourcesstopped,serialclosed,diagnosticOFF.
Deferred spacing/decoderoptimization remain unchanged. Next remove native
application/channel initialization andsessionorchestration dependence ontest
observer beforeaddingunsupported officiallifecycle entrypoints.


## 2026-10-07 — live application storage separated from test fixture
IDFfff9895c82d744c7237be8847347bdd1b07c6643,C3rev0.4/controller51d9dfd.
Image617123d3cc947d1dd5f312708db988e7811353e332a953a43a4bf99b963e3c80.
Baseline now owns static nativeapplication/channel/QoS/callbackstorage andcalls
component constructor explicitly afterstartup checks. Selftests retainseparate
fixture; liveinitialization no longerrelies onselftestside effects. Diagnostic
callback export andborrowedapplicationselection added; validates selfreferences,
IDLE/taskcontext andnoattachedobserver. Failedcleanup doesnotclearborrowedbinding.
No packet/scheduler/PHYchanges, dynamicallocation orISRworkadded. Nativecallback
implementations and attach/detach session orchestration stilltest-dependent;
this ispartial extraction,not a standalone nativeapplication yet.
IDFbuild/headergate/hashverifiedflash PASS. Targetstartup testsPASS and explicit
Application-owned native receiver initialized receipt observed.
CONFIRMED evidence/20261007_application_owned_{c3.log,host.log,summary.json}:
stereo344valid/4lost(1.149%),29latercopyrecoveries; mono660valid/3lost(0.452%),
34recoveries. Bothclean,all3slotsreacquired,nextacquisitionstarted; decoder and
completionerrors0,no reportedcontroller/taskfault. SDUlate0/3; no latefirst
arrivaloffers inthisrun. Sourcesstopped,serialclosed. Bounded10secondsource,
not extendedplaybackqualification. Spacing/decoderoptimizationremain deferred.
Next replace diagnostic callbacks andnativeattach/detach/request wiring with
application-owned production paths,keeping diagnosticobserver optional.


## 2026-10-07 — application-controlled native session operations
IDFfff9895c82d744c7237be8847347bdd1b07c6643,C3rev0.4/controller51d9dfd.
Image91333a48072b330644913f566054eb93935ae71471420ea375a6e6037cd4d00a.
Baseline nowdirectlycalls componentattach,announcement,configure,disconnected,
detach. Diagnosticbegin resetsmetrics only; diagnosticend takesactual detach
receipt,doesnotcall drain/detach. Componentdetach retains existingGAPdrain and
ownershipchecks; failed disconnect preventsdetach andfailedcompletion prevents
rearm. Observerborrow flag clears only on successfulreceipt. Radio/PHYunchanged.
Remainingtestdependencies: native sync request, frameforwarding,polling andnative
receive/GAPcallback implementations. No fullcommon_init orstandaloneappclaim.
Build/headercontract/hashverifiedflash PASS. CONFIRMED
 evidence/20261007_application_session_{c3.log,host.log,summary.json}:
stereo378valid/4lost(1.047%),21latercopyrecoveries; mono635valid/2lost(0.314%),
46recoveries. Nativecallbackcounts match,connected/disconnected1/1 each,
GAPbad0/nativerecvbad0,completionbad0,decodeerrors0,all3slotsreacquired,
clean2sessionsandnextacquisition. SDUlate0/6,not presentationlateness.
No reportedcontroller/taskfault; source stopped andserialclosed. Bounded10s
source,notqualification. Deferredspacing/codecoptimization remain deferred.
Next move owner sync requests/frame dispatch/poll intoapplication productionpath,
then replace borrowed diagnostic callback implementation with optionalobservers.


## 2026-10-07 — owner sync/frame/poll production calls extracted
EnvironmentIDFfff9895c82d744c7237be8847347bdd1b07c6643,C3rev0.4/controller51d9dfd.
Image4d43c9851b7bdb5d6d75d9777e8e92c3e33c1db2106681fc161a3a75b7ed47a7.
Normalowner path nowcalls componentrequest_sync directly andobserves returnedBIG;
frameforwarding andcommandpolling alsoapplication-controlled. Diagnosticframe
function observesgating only; resultobserver checksactualcallreceipt. Pollobserver
retains optionalforeign testtasks butdoesnotpollrelay. Explicitforeignsyncdiagnostic
retained whenowneroptionOFF. Compileoption madePUBLIC forconsistentbaselinebranch.
No scheduler/PHY/packet changes ornewallocations. Callbackimplementations and
optionaltesttermination remain testdependent; extraction incomplete.
IDFbuild/actualheadergate/hashverifiedflash PASS. CONFIRMED
 evidence/20261007_application_dispatch_{c3.log,host.log,summary.json}:
wide48kstereo390valid/6lost(1.515%),38latercopyrecoveries;mono334valid/2lost
(0.595%),25recoveries. Nativecallbackcounts agree,bad0,connection/disconnection
1/1each; completionbad0,decodeerrors0,all3slotsreacquired,two cleanretirements
andnextacquisition. SDUlate3/3,no latefirstarrivaloffers;not necessarilyPCMlate.
No reportedcontroller/taskfault; owned sourcesstopped,serialclosed. Bounded10s
source; samplecounts are notextendedplaybackqualification. Spacing/decode deferred.
Next move native receive/connection/GAPapplication callbacks outofdiagnostic adapter;
keep test observers optional thenqualify a test-independent applicationbuild.


## 2026-10-07 — native client callbacks extracted into component
EnvironmentIDFfff9895c82d744c7237be8847347bdd1b07c6643,C3rev0.4/controller51d9dfd.
Imagee82bcf25c57b37b0e636e82d2ea7e6981b4565434785e5b1912a48cc36214635.
Added c3_native_receiver_client.c/include: fixed one-client storage, copied app
callback vector, production recv/connected/disconnected/GAP wrappers. Connected
opens transparentOUTPUTpath beforeappnotification; last_path_error reportsfailure.
Callbacktargets remainapp-owned, borrowedpayloadlifetime documented. Inituses
existingIDLE/unattachedconstructor checks; commitsactiveclient onlyonsuccess.
No newtasks/allocations/ISRwork/controllerABI orRFchanges. Baselineusesadapter;
testconnectedcallback onlyopenspath forfixture, avoidsduplicatelivepath setup.
Observerapplicationselection acceptsproductionwrapper callbacks+selfreferences.
Build/headergate/verifiedflash PASS. CONFIRMED
 evidence/20261007_native_client_{c3.log,host.log,summary.json}:
wide48kstereo362valid/4lost(1.093%),22latercopyrecoveries;mono626valid/2lost
(0.318%),34recoveries. Nativecallbacksvalid/missingmatch,bad0,connection/disconnection
1/1each,GAPbad0,completionbad0,decodeerrors0;all3slotsreacquired,clean2sessions
andnextacquisition. SDUlate1/0,notnecessarilyPCMlate. No reportedcontroller/task
fault. Owned sourcesstopped,serialclosed. Bounded10secondsource,notqualification.
Callbackadapterhasnotestdependency butbaseline stillsuppliesdiagnosticconsumers;
CMake nativebackend remainsgatedbycontractprobe. Not yettest-independentbuild.
Next split backend-enable/selftestoptions andprovideordinaryapplicationconsumers,
thenchecktestadapter isnotlinked. Spacing/decodeoptimizationremain deferred.


## Public compatibility target — user decision 2026-10-07
Goal: reuse IDF ISO and LE Audio example application code through actual official
headers. Additional C3 functions may extend limitations but must be optional and
kept separate from standard types/functions. Do not require reverse-engineered
controller declarations in application code. No full compatibility claim yet.

First acceptance target: big_receiver with NimBLE and one supported unencrypted
BIS. Current SDK example requests two BISes and encrypted broadcast code; both
exceed current receiver support and require documented configuration changes
until implemented. Preserve signatures and callback/lifecycle semantics.

Current component definitions cover esp_ble_iso_big_sync, big_terminate,
setup_data_path, remove_data_path and chan_get_info. Current sync validation
restricts one BIS/index1, unencrypted, 2M, supported timing/PDU configuration.
Common init, common data parsing and GAP post-event functions used by the example
are not defined by our adapter; internal GAP bridge is not common_init. Resolve
initialization and GAP routing explicitly before claiming example compatibility.
Existing native-header compile test verifies types, not complete example behavior.

Next acceptance sequence: audit init/scan/PA handoff and shutdown; link an example
using official headers only; exercise supported BIG lifecycle; then integrate BAP
broadcast_sink APIs and timestamped audio consumer. Controller startup/version
guards and reusable session extraction remain required. Extra playback settings
may be supplied by a separate audio component; ISO API alone does not drive I2S.


## 2026-10-07 — BIS API compatibility resumed
User directs focus to Bluetooth BIS; playback synchronization deferred.
Implemented official esp_ble_iso_data_parse in c3_native_iso_common.c using
exact parser from this IDF commitfff9895c82d744c7237be8847347bdd1b07c6643,
preserving Apache notices and strict malformed/empty/early-stop behavior.
Native backend CMake includes implementation; no controller writes or ABI changes.
Target playback build and actual native header gate PASS. Host ASan/UBSan checks
passed multiple items, empty value, callback stop, malformed length, null args
and zero-size input. No image flash needed for pure parser addition; integration
with example remains pending. Common init and GAP post-event ownership remain
next: stock init starts bt_le_host_init, so aliasing registration alone is not
full ISO initialization. Existing adapter still requires explicit owner drains.
Do not claim unmodified IDF example compatibility or expand accepted RF modes.


## 2026-10-07 — official GAP posting integration
Implemented esp_ble_iso_gap_app_post_event using recovered stock NimBLE source
contract: type ignored, param ble_gap_event. Uses fixed copied queue/no callback
allocation; public void failure diagnostic added internally. Acquisition now uses
standard function for extended reports/PA sync/report/lost. Build/header/verified
flash PASS; bounded20second hardware gate running. Common-init audit found channel
binding occurs too early for official example; refactor documented in
notes/common_init_integration.md. Not yet full example compatibility.

### Public GAP hardware result
CONFIRMED20second source:1649valid/6lost,183later-copy recoveries,0late/
decode/completion errors, clean retirement and next acquisition. No reported
controller/task faults. Source stopped/serial closed. Evidence
20261007_public_gap20_c3.log/summary.json. This qualifies public posting on the
existing owner path, not common_init or unmodified example execution.
Next separate common registration from channel/session attachment.


## 2026-10-07 — persistent common GAP initialization
Restricted official common_init added: owner-task/IDLE, non-null GAP callback,
no channel binding or controller commands. Duplicate init invalid; successful
registration persists across session detach. Attach checks same callback/owner.
Legacy session-scoped path retained. Baseline calls init once before request_start.
Build/header/hash-verified flash PASS; two-stream reconnect gate in progress.
Full example startup still requires component owner service and deferred BIG
channel binding; NULL callback behavior narrower than stock. No compatibility
claim beyond implemented subset. See notes/common_init_integration.md.

### Persistent common initialization hardware result
CONFIRMED IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd/C3rev0.4:
stereo484valid/1lost then mono599valid/2lost;41/34later-copy recoveries;
0late/decoder/completion errors. Native callbacks match,1connected/1disconnected
per session. Both clean; all3slots/source-loss reacquisition verified.
Common initialized once before both sessions. No reported faults, sources stopped
and serial closed. Evidence20261007_common_init_{c3.log,host.log,summary.json}.
Next deferred channel binding at BIG request and reusable startup/owner service.


## 2026-10-07 — deferred relay channel binding
Persistent-common session attach starts relay with NULL channel after validating
existing application channel shape. Relay publishes verified PA without channel.
Owner-task official big_sync selects/binds request channel after QoS, timeout,
PA handle, disconnected state and no existing ISO attachment checks. Failed
accept restores NULL binding; output BIG unchanged on failure. Legacy prebound
mode preserved. Build/header/hash-verified flash PASS; two-stream gate running.
Scope: relay binding deferred; application/backend still stages a channel before
discovery. Foreign-task arbitrary unbound-channel requests and independent IDF
example startup not implemented. Existing public BIGInfo/owner helpers remain.
Next separate backend discovery preparation from application channel selection
and service external requests on the component owner task.

### Deferred binding hardware result
CONFIRMED IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd/C3rev0.4:
stereo320valid/0lost then mono678valid/3lost; no native callback, decoder or
completion errors. Both clean; source-loss/all3slot reacquisition verified.
No reported controller/task fault. Sources stopped/serial closed. Evidence
20261007_deferred_bind_{c3.log,host.log,summary.json}. Scope remains owner-task
relay selection, not independent official example startup or foreign-task binding.


## 2026-10-07 — standard BIGInfo callback request ordering
CONFIRMED official big_receiver requests big_sync inside BIGInfo callback.
Fixed receiver announcement to publish verified PA capability before callback
dispatch. Non-probe application now makes standard big_sync there using public
BIGInfo fields and official channel types. Owner handoff reuses accepted result
and does not issue a duplicate request. Probe/legacy fallback retained.
Build/header/hash-verified flash PASS; two-session hardware gate running.
Callback is owner-task dispatched; foreign application-task startup still open.
Discovery/BASE/freshness and physical PA release remain in backend; no RF changes.
This tests official example request ordering, not full independent example build.

### BIGInfo callback request hardware result
CONFIRMED both sessions logged standard callback BIG sync rc=0; native callbacks
match and all3slots reacquired. Both clean, no reported controller/task faults,
no decoder/completion errors. Source stopped/serial closed. Evidence
20261007_biginfo_callback_{c3.log,host.log,summary.json}. Reconnect harness now
checks both callback results when these markers are present (Python syntax PASS).
Next independent component discovery/owner startup, retaining verified callback
ordering; do not claim the unmodified official example runs yet.

### Application-owned data-path setup
Added preattachment client auto-path policy, legacy default preserved. Ordinary
application opts out and connected callback calls standard setup_data_path,
matching IDF example. Path error is retained for cleanup admission. Probe mode
keeps old automatic policy. Build/header PASS; listening image flashed next
for two-session callback/setup/reacquisition gate.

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


### Channel selection boundary (2026-10-07)
`c3_native_receiver_prepare(info)` acquires the component task ownership after
common_init without a channel. Discovery can therefore precede application BIG
selection. Session startup takes exactly one of info or the legacy client.
The official owner-task BIGInfo callback binds the request channel. Detach reads
the actual relay channel, allowing clean teardown even before a BIG is selected.
This is still a restricted backend serviced by an existing owner task; it does
not claim stock common_init host startup or foreign unbound BIG request support.


### 2026-10-08: independent owner task boundary
Optional C3 owner-task launch uses fixed4096-byte stack/TCB and retained terminal
state. Normal application main starts NVS/NimBLE then returns; receiver entry
registers common/GAP and runs service on component task. No callback-owner transfer
or heap task allocation. This is NOT automatic stock common_init startup: backend
entry/profile/radio wiring is still supplied by baseline. Official API callbacks
run on receiver task; foreign unbound channel requests remain restricted.


### Native cold profile entry (2026-10-08)
Optional c3_native_receiver_prepare_profile composes existing radio/BASE admission
and native transport configuration after pending BIG acceptance. Checks ownership,
unconfigured/disconnected state before backing access. Native prepare-ready guard
uses our own relay state, not any guessed controller ABI. Results report radio and
transport stage separately; only profile output is transactional, no controller
rollback guarantee. Header/build PASS, live two-stream gate pending.

Native cold profile hardware gate PASS in playback and encoded-only modes,
including source loss/all3slot reacquisition; exact results in evidence sidecars.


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


### 2026-10-12 — complete link surface, restricted receive behavior
All21 esp_err_t common-header APIs now have component symbols. Newly added
CIS/server/CIG, broadcast creation/advertising/BIG callback and TX functions
explicitly reject unsupported operations. This does not implement those roles.
Configured RX capacities must cover discovered SDU/PDU maxima; unspecified zero
retains prior behavior. Both builds and public-header checks pass, target gates
pending. Official big_receiver requests two BIS by default and remains unsupported
unchanged; a one-BIS adapted example still needs independent backend wiring.


### 2026-10-12 — application timeout compatibility
Official big_sync now honors per-session sync_timeout throughout pending sync
and active reception. Backend supervision reads the accepted timeout on its owner
task. Request range still comes from official header constants. The previous
requirement to match RX_SILENCE_MS is removed. Default100 remains1s. No functional
change to other supported profile restrictions. Both builds pass; target tests
for non-default200 remain pending. Header gate additionally audits archive symbols.


### 2026-10-12 — direct native application and confirmed retirement
- IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd; C3rev0.4 target, no flashing/runtime test.
- CONFIRMED source: normal playback/payload-only application owns c3_native_receiver_application_t directly; legacy client remains diagnostic-only. connected callback invokes official setup_data_path, BIGInfo invokes official big_sync; direct path-error receipt remains veto on cleanup. This removes client auto-path/callback trampolines from normal operation, not backend startup dependencies.
- New component owner retirement helper requires radio_clean and IDLE/START_PENDING before callback/detach. False or active lifecycle leaves attachment and callbacks unchanged. Existing diagnostic client delegates to same helper. Probe assertions cover refusal while active and false receipt even after clean state; target runtime pending.
- Local gates: playback and encoded builds PASS; six host suites PASS. Header checker expanded to syntax-check diagnostic baseline branch separately and audit21 archive APIs. Saved qualified image untouched. Candidate playback SHA256 7d59afa04ad1792586fced682ebce025433edffd34689bb40da0a624b00786e5. Build logs /tmp/c3_iso_direct_playback_final.log and /tmp/c3_iso_direct_live_final.log.
- API coverage:21/21 esp_err_t symbols,7 restricted behavioral implementations,14 explicit unsupported rejections; GAP void post-event adapter implemented separately. Functional percentage33% counts APIs only, not protocol compliance. Independent official-example backend startup, multiple BIS/encryption/framed/timestamps remain pending. No new ABI/radio assumptions or hardware crash evidence.


### 2026-10-12 — transport admission precedes radio preparation
- IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd; targetC3rev0.4; no device/flash operations.
- CONFIRMED source: component prepare_profile checks existing native transport/timing/QoS admission before calling radio preparation. New ADMISSION stage appended (existing stage numbers unchanged). Read-only relay check is shared by configure; connection output remains unpublished until configure/connected. Later-stage failures still do not promise radio rollback.
- Admission revalidates borrowed channel/ops/QoS using real official request validator, rejects max_sdu above fixed200-byte component capacity, then checks discovered transport against specified application capacities. This prevents null RX QoS dereference and rejects oversized native SDUs before radio work. Does not authorize application mutation during callbacks or infer an undocumented layout.
- Added target probe cases: read-only successful admission without published info, insufficient capacity, missing RX QoS,201-byte SDU rejection. Syntax-checked, not runtime-executed.
- Local gates: playback and encoded builds PASS; six receiver host suites PASS; official-header, diagnostic-branch and21 archive-symbol checks PASS. Build logs /tmp/c3_iso_admission_playback_final.log and /tmp/c3_iso_admission_live_final.log. Playback candidate SHA256 afb5235194b5110b84107513fe7608b29a59ae27b77235838fd87656ab03e560. Installed/saved qualified image unchanged. No hardware crashes/asserts evaluated.
- Remaining principal compatibility work: independent startup/discovery owner integration and adapted one-BIS official receiver; timestamps and broader protocol support unchanged. Functional API count remains7/21 with14 explicit rejections.


### 2026-10-12 — official-header one-BIS application extraction
- IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd; C3rev0.4 target; no flashing/device test.
- CONFIRMED source: baseline/main/native_bis_app.c/.h now own fixed application channel/QoS/ops/init/BIG/counters using official ISO public types. Normal baseline delegates application common_init and callbacks to this module, retaining existing backend session start/retirement/reset policy. Diagnostic client path remains separate. No component receiver constructor or adapter trampoline inside the application module.
- CONFIRMED binary: native_bis_app object undefined dependencies are official common_init/big_sync/setup_data_path, esp_log/timestamp and memset only. Header checker now enforces portable application dependency allowlist, syntax-checks application plus diagnostic branch, and audits21 APIs. This is a wired one-BIS application boundary, NOT independent startup or unchanged official-example interoperability.
- Local gates playback/encoded builds PASS, six host suites PASS, expanded header/dependency checks PASS. Logs /tmp/c3_iso_app_playback.log and /tmp/c3_iso_app_live.log. Playback candidate SHA256 afb5235194b5110b84107513fe7608b29a59ae27b77235838fd87656ab03e560; size0xb72a0. Qualified saved firmware unchanged. Hardware playback/regression gate pending.
- A local edit script initially failed to locate the nested conditional before changing main; corrected the match and completed integration. No hardware instability tested.
- Next: separate backend startup/discovery/run wiring from baseline so the portable application can be hosted by a reusable component entry point. Existing subset/encryption/framing/multiple-BIS/timestamp restrictions remain unchanged.


### 2026-10-12 — component-owned receiver start sequence
- IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd; C3rev0.4 target; no flash/device operations.
- CONFIRMED source: new c3_bis_receiver_start accepts backend operations, application initialization, frame/lifecycle callbacks, owner mode and session limit. Validates callback/mode combinations and IDLE before application initialization; constructs fixed owner, queues initial START, binds lifecycle and runs existing service. Stage receipt identifies rejection point. No tasks/heap/controller resets added. Terminal lifecycle callback completes before borrowed observer is unbound on return. Partial backend/application ownership remains retained on failure.
- Baseline receiver entry now passes this configuration; native common_init remains in portable application init and executes on same owner. Priority and optional restart-probe setup remain application initialization policy. Backend discovery/profile/raw radio callbacks still supplied by baseline; not yet independent official-example bootstrap.
- CONFIRMED host: new receiver_start suite exercises invalid arguments/mode/ops, refusal to consume another pending start, failed initialization without backend activity, two-session automatic run/rearm, controlled mode, until-stop, lifecycle context unbinding, and failed cleanup leading retained FAILED/no restart. All seven host suites PASS.
- Playback and codec-free builds PASS, expanded native-header/diagnostic/archive/application dependency checks PASS. Logs /tmp/c3_component_start_playback.log and /tmp/c3_component_start_live.log. Playback candidate SHA256 de3256fb35585b9bff29c864c1b50747117871ca76e1093b06eb9d30c9fb0a08; qualified saved firmware unchanged. Target regression and recent startup/capacity/timeout gates still pending. No hardware crashes/asserts evaluated.
- Next: migrate acquisition/run backend configuration out of baseline; one-BIS official API application already isolated. Functional API count unchanged7/21, unsupported roles unchanged.


### 2026-10-12 — component discovery restart and attachment preflight
- IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd; C3rev0.4 target, no flash/device operations.
- CONFIRMED source: component c3_native_receiver_session_rearm owns native acquisition reset/rescan callback and delegates existing owned-advertising/reacquisition receipts. It does not scan early: next session attaches before discovery. Baseline native restart callback removed; non-native branch retains prior start policy. ACL-busy admission now rejects before stopping advertising. No radio register/ABI changes.
- Session begin validates the component's existing self-bindings and public NimBLE own-address range before acquiring native attachment. Public bindings query checks our own structs only, no controller reads. Added ARGUMENT stage at enum end, preserving prior numbers. Invalid output pointers leave no ownership; valid outputs receive deterministic rejection stage/status.
- Target probe cases added for uninitialized acquisition rejection and rearm refusal; subsequent attach test exercises absence of leaked ownership when run. Syntax PASS only; target runtime gate pending.
- Local checks: playback and encoded builds PASS without reported compiler warnings/errors; seven host suites PASS; official header/diagnostic branch/21 archive APIs/portable application dependencies PASS. Build logs /tmp/c3_discovery_rearm_playback.log and /tmp/c3_discovery_rearm_live.log. Playback candidate SHA256 4b720db6df868cd79380dcb71893e219f21e99d1d76b5a5f3bc601933b40652e, size0xb7190. Qualified installed artifact unchanged. No hardware crashes/asserts evaluated.
- Remaining: backend run/profile/payload/control configuration still partly supplied by baseline; independent official example startup not complete. No increase claimed in functional official API coverage.


### 2026-10-12 — component BIG control application
- IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd; C3rev0.4 target; no flash or device operations.
- CONFIRMED source: c3_big_control_apply moves normal-task decoded control decisions into component. Caller supplies CRC-qualified decoded packet, fixed watch/termination state and explicit map-publication callback. CSSN acknowledged only after callback confirms publication; termination latched once; duplicate preserves first reason/instant. Invalid/rejected inputs do not publish. No logs, allocations, guessed ABI, scheduler changes or direct radio reads in helper.
- Baseline control branch now calls helper; existing map mailbox callback, diagnostic messages and deliberate first-control loss test remain. Control still excluded from audio decoder/phase tracking. Existing treatment of later map controls after termination unchanged.
- CONFIRMED host: extended real big_control suite covers missing packet/publisher, rejected control, publication failure retaining watch pending state, confirmed publication acknowledgment, first termination and duplicate preservation. All seven host suites PASS.
- Playback and encoded builds PASS without reported compiler warnings/errors; official header, diagnostic branch,21-symbol and application dependency checks PASS. Build logs /tmp/c3_control_apply_playback.log and /tmp/c3_control_apply_live.log. Playback candidate SHA256 0314aadc202b4ec84927730c3b2147cda5b7fd863277275e42fabb87e7f6c2bc. Saved qualified installed image unchanged; hardware control-map/termination regression pending. No device crash/assert evidence this step.
- Remaining backend extraction: payload/clock diagnostic wiring and radio/run/profile configuration still partly in baseline. Independent official-example startup not complete; API functional count unchanged.


### 2026-10-13 — first available broadcast selection
- IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd; C3rev0.4 target; no flash/device test.
- CONFIRMED source: IDLE-only c3_bis_receiver_select_first sets explicit automatic selection policy. Source matcher accepts any valid24bit Broadcast_ID/public-or-random address/SID0..15. Existing announcement parser and nonzero periodic interval gate still required. Existing sync_requested/pending source copy locks acquisition to the first chosen advertiser; no new scheduler/radio state. Clean reacquisition may choose another source.
- CMake option C3_CIS_RE_FIRST_BROADCAST defaultsOFF for reusable component; enabledON in current playback and encoded candidate caches. Baseline auto policy supersedes fixed ID/address at startup. Existing fixed-ID/address API remains available. Restart diagnostic now restores automatic policy rather than silently converting it into ID0 filter.
- CONFIRMED host: seven suites PASS; selection cases include ID0/arbitrary/max24bit, invalid ID/NULL source/SID, fixed-ID/address fallback and rejecting policy changes once START_PENDING. Existing PA locking behavior source-reviewed, not tested over air.
- Both configured firmware builds PASS; official header/diagnostic/archive/application dependency checks PASS. Config logs /tmp/c3_first_broadcast_config_playback.log and /tmp/c3_first_broadcast_config_live.log; builds /tmp/c3_first_broadcast_build_playback.log and /tmp/c3_first_broadcast_build_live.log. Playback SHA256 1b211aef0b3c5519caf28758e7cb81e02d1bbe179dce571d7e3022280bbf5a55. Saved installed artifact unchanged.
- UNKNOWN hardware auto-discovery/acquisition behavior, Samsung transport parameters. Automatic mode selects the first valid periodic broadcast announcement, NOT the first guaranteed compatible audio stream: encrypted/unsupported BASE/BIGInfo still reject and are not automatically skipped. No compatibility restrictions relaxed and no Samsung reception claimed.
- Next device gate when flashing authorized: two nearby broadcasters, verify chosen address/SID/ID retained for acquisition; Samsung BASE/BIGInfo capture and explicit rejection analysis if needed.


### 2026-10-13 — official BIG callback registration and receiver notifications
- IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd; targetC3rev0.4, no flashing/device execution.
- CONFIRMED stock source: despite source-oriented header wording, host/iso/iso.c hci_le_big_sync_established dispatches BIG started callbacks for receivers (around3075); big_disconnect dispatches stopped after channel callbacks/cleanup (around2343). Previous assertion that registration is broadcaster-only was incomplete. Registration around2391 rejects duplicate object; public wrapper maps duplicate to ESP_FAIL.
- Implemented esp_ble_iso_big_register_cb: four permanent borrowed listeners, normal-task registration, NULL rejection, duplicateESP_FAIL, fullESP_ERR_NO_MEM. Snapshots copied under component lock; callback invocation outside lock, no allocation. Objects must remain address-stable/alive/immutable; no official unregister exists. New listeners added during dispatch take effect at next notification.
- Receiver relay started delivered after channel connected and first validated frame establishes accepted BIG. Stopped delivered once after channel disconnected/confirmed production retirement; pending cancelled/expired BIG may stop without started. BIG contents cleared before stopped, following stock order. Existing local channel-info lifetime through explicit detach remains; immediate new BIG sync inside stopped is NOT supported by this backend. Owner BIG terminate rejected during channel/BIG lifecycle callbacks per actual header restriction. Foreign requests remain queued for owner.
- Portable one-BIS application now registers official BIG callbacks and logs start/stop. Functional common-header API count8/21 (13 explicit unsupported operations), with existing receiver/profile limits.
- Local playback/encoded builds PASS; seven existing host suites PASS; expanded public-header/diagnostic/archive/application dependency gates PASS. New target probe checks NULL/duplicate/capacity, channel-before-BIG order, once-only start/stop, and lifecycle terminate refusal: syntax PASS, NOT runtime-executed. No new callback registry hardware qualification claimed. Logs /tmp/c3_big_callbacks_playback.log and /tmp/c3_big_callbacks_live.log. Playback SHA256 2fb9dfe63df4f77179f0ac984dacf0482034224457b5e26d3ec53c1cedfdee31,size0xb75b0; auto-first-broadcast remains enabled. Qualified installed firmware unchanged.
- Next hardware gate when flashing authorized: callback order/count across successful sync, source disappearance, pending sync timeout/cancel and clean reacquisition. No controller ABI/radio programming changes or device crash evidence.


### 2026-10-13 — encrypted BIS crypto foundation
- IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd; C3rev0.4 target; no device/flash operations.
- CONFIRMED standard/stock evidence: details in notes/bis_encryption.md. Added fixed TinyCrypt key derivation/authenticated decryption, separate encrypted BIGInfo parser and39bit counter-preview helper. No allocation/logging/guessed ABI. Raw ring optional204byte wire capacity prepared, normal200byte copy policy retained.
- CONFIRMED local: eight host suites PASS, including published GSK vector and independently generated200byte AESCCM fixture, MIC/code/counter/AAD rejection and counter wraps. Playback and encoded builds PASS; official header/diagnostic/archive/application dependency checks PASS. Crypto object imports only existing TinyCrypt primitives, memcpy/memset and BIGInfo parser, no allocator. Logs /tmp/c3_bis_crypto_playback_verified.log and /tmp/c3_bis_crypto_live_verified.log. Playback SHA256 1ff2c0faa621b630597062ce83bba30a37970f98eb9fb2548ac0981e0c7d98ac. Unused crypto helpers may be removed from executable by linker; definitions reside in component archive.
- UNKNOWN target encrypted capture, MIC preservation, crypto task latency and exact live39bit reference propagation. Official encrypted requests and legacy encrypted BIGInfo still reject deliberately; this is NOT encrypted playback support yet. Integration steps recorded in notes/bis_encryption.md.
- Saved installed firmware unchanged. No hardware crashes/asserts evaluated. Next implement metadata/key/counter owner path, then known encrypted packet capture gate when flashing permitted.


### 2026-10-13 — exact encryption counter in receive plan
- IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd; C3rev0.4 target; no flash/device execution.
- CONFIRMED source: component-owned c3_bis_plan_t now retains39bit payload_count from BIGInfo. BN1 plan advance updates full count modulo2^39 with skipped events, then derives low16 event_counter for channel scheduling. Build rejects oversized count; advance rejects inconsistent low16/full references before output mutation. No controller ABI/structure changes.
- CONFIRMED host: added plan suite to common runner; tests16bit rollover retaining high bits,39bit rollover, inconsistency rejection and existing controller-clock-wrap/channel plan cases. All nine host suites PASS, including crypto vectors. Playback/encoded builds and official header/diagnostic/archive/application checks PASS. Logs /tmp/c3_crypto_plan_playback.log and /tmp/c3_crypto_plan_live.log. Playback SHA256 22bcee43dcb14735c6a80ebcc2122e4a3294a9eeb12bdf165dc52461d4b34a29. Saved installed firmware unchanged.
- UNKNOWN target timing/performance regression. Full counter is in acquisition/handoff plan only; live radio packet records still low16. Encrypted official requests remain unsupported until security metadata/key propagation, complete wire/MIC capture and task-side authenticated delivery are integrated and validated.
- Next carry the exact plan reference through radio job/record metadata; avoid reconstructing it from the latest mutable controller state after a queued packet arrives.


### 2026-10-13 — full counter in owned packet records
- IDFfff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd; C3rev0.4 target; no flash/device operation.
- CONFIRMED source: exact plan39bit count seeds component scheduler state; normal event increments and skipped events update count modulo2^39 with low16 counter. Controller callback captures active reference, job specs retain count/valid flag, callback metadata latches immutable per-job label, and DTM copied record preserves it. Non-job/diagnostic records explicitly invalid. No C3 ROM/baseband structure changed.
- Job preparation validates common full reference/validity,39bit bounds and low16 correspondence before mutation/publication. Read-only full-count accessor restricted to serialized controller callback; it is NOT a normal-task64bit atomic query. Later task must use copied record, never latest global state. Payload callback signature unchanged; full record label not yet exposed to decryption.
- CONFIRMED host: new radio_jobs gate retains existing ownership/stale-token tests and verifies full reference copying, mismatch/validity rejection without pool mutation. Ten host suites PASS. Both firmware builds PASS without reported compiler warnings/errors; header/diagnostic/archive/application dependency checks PASS. Logs /tmp/c3_crypto_records_playback.log and /tmp/c3_crypto_records_live.log. Playback SHA256 b803cee91f189e895999f89d696ce8a08f737a9dce33da9f48231db51940ea9c. Saved qualified firmware unchanged.
- UNKNOWN target ISR timing/regression from added fixed metadata/counter arithmetic. Encrypted receive gate remains disabled. Next expose packet-specific reference to crypto intake, transport security/key metadata and decrypt audio/control before downstream admission; encrypted packet hardware/MIC capture gate still pending.

### 2026-10-14 — BIS2 and officialAPI progress
Samsungdeferredbyuser. OfficialBIGsyncsinglechannelmask2 selectsBIS2; selectedBASE/anchor/AA/CRC/hopping/controloffset and publicchan_get_info reflectindex2. Livepasses recordedfindings. QoS100bytecapacitiesacceptedwithtransportfitgates; SDKbig_receiver selectableBISmask override/syntaxgates added. Simultaneous2BIS remainsunsupported; existing8functionalAPIs broaderparametercoverage, no newAPIcount. Nativeexample startupbackendextraction and ISOtimestamps remainTODO. InstalledBIS2artifactmanifestsaved.
