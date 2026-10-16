# Packaging validation

2026-10-14, ESP-IDF commit fff9895c82d744c7237be8847347bdd1b07c6643:

- Fresh BIS player project build from the standalone repository: PASS.
- Compile commands resolve controller-extension sources to this repository, not the original investigation component.
- Fourteen host receiver suites: PASS. These do not test the radio.
- Generated firmware/captures are ignored and excluded from the initial commit.
- No hardware flashing performed for packaging; normal BIS2 speaker image remains installed.

Known runtime limitations and diagnostic results are recorded in status.md. A standalone build is not a new interoperability or radio stability qualification.

Delivery observer change: target build and all fourteen host suites PASS. Live single-BIS1 player capture confirmed advancing decoded frames and observation counters; no radio timing or reservation setting changed. Captures remain outside the repository. Advisory snapshots are not ownership/restart receipts.

Asynchronous progress logging: relocated player build and fourteen host suites PASS. Live single-BIS1 run55s, radio/SDU/I2S timing unchanged. Output wait maximum8,741us stayed flat through all reports; previous21,696us was not reproduced. Logs excluded from commit. Two-BIS behavior not tested in this step.

Profile/delivery/run extraction: target player build PASS without compiler warnings; sixteen host suites PASS. Expanded dual-BIS tests cover borrowed payload pointers, common sync/presentation references across controller wrap, matching counters, independent missing views and unchanged outputs on malformed pairs. Profile tests cover matched FL/FR, capacity, subgroup, frame size, presentation delay and unsupported-second-BIS rejection. Native controller run/error-retirement paths are target-build checked, not host or hardware validated. No flash performed.

Packet router/compact acquisition: player target build PASS without compiler warnings; seventeen host suites PASS. New task-side router tests exercise provenance/shape rejection, map filter/publication failure, CSSN acknowledgment, termination latching and fault blocking. Combined native acquisition and metadata bridging are target-build checked only. No flash, live RF, callback/stack or runtime recovery qualification was performed.

Encoded service: player target build PASS without compiler warnings; eighteen host suites PASS. New tests cover selected BIS identity/copy validation, submit backpressure/copying, sequence wrap/gaps, duplicate/stale rejection, unchanged state/output for invalid deliveries and dual loss/recovery across controller wrap. Native official dispatch and worker ownership admission are target-build checked, not live-tested. No flash performed.

Native owner lifecycle: warning-free player target build PASS; eighteen host suites PASS. Added a controlled stop/idle-wait regression requiring the original non-null application context. Native startup/rearm/detach and default20ms wait are target-build checked only, with no flash/live qualification. Failed native completion stays failed even if an application hook returns true.

Stream adapter / encoded-only example, 2026-10-15: fresh `examples/iso_receiver` configuration and target build PASS, linked `c3_native_receiver_stream_run` confirmed in the map; no LC3/ADF dependency. Binary size 0x8eea0 (44% app partition free). Existing player regression target build PASS (0xb84a0, 28% free). Both final builds have no compiler warnings/errors. Eighteen host suites PASS, including pending dual-copy counts before/after wrapped deadline delivery. `git diff --check` PASS. Initial compile/header and wrapper archive-link failures were fixed and rebuilt. The stream adapter itself is target-build checked, not host lifecycle or live RF qualified. No flashing; callback cadence, task stack headroom, cancellation/retained-failure cleanup and continuous reacquisition remain hardware checks.

Codec-independent paired receiver, 2026-10-15: fresh isolated two-BIS encoded example build PASS without compiler warnings/errors; effective native activities8, dual backend/recoveryON, 780/750 windows/deadlines. Compile manifest confirms two application channels, native stream adapter and no LC3/esp_audio_codec sources. Linked image 0x8db00 bytes (45% app partition free). Single encoded example and existing stereo player regression builds PASS; eighteen host suites PASS; diff check PASS. Initial paired build invocation used an incorrect SDK output directory; corrected to explicit build/sdkconfig paths and rebuilt successfully. These are packaging/compile and existing pure-logic checks, not a live paired receiver/lifecycle/stack qualification. No flashing or radio tests performed.

Player stream integration, 2026-10-15: adapterON build with the current experimental two-BIS/three-copy player profile PASS without compiler warnings/errors (image0xb43d0, 30% app partition free); map confirms component stream-run linkage. Final CMake admission guards also build successfully. AdapterOFF original-path regression build PASS (0xb8480, 28% free); local player cache returned toOFF. Single and dual encoded receiver regression builds PASS with the added optional poll hook. Eighteen host suites PASS; diff check PASS. Shared decoder helpers remove ISO re-dispatch from the new playback hooks and retain the original decode/PLC/output logic. No flash/live audio, single-BIS player adapter, restart/stop/cancellation, callback cadence or stack qualification was performed. Build/host success is not evidence of runtime audio equivalence.

Built-in native stream ownership, 2026-10-15: warning-free target builds PASS for single encoded receiver (0x8f080), dual encoded receiver (0x8dbc0), adapterON two-BIS player (0xb4440) and adapterOFF original player (0xb8cb0). Both examples now use the owner's embedded stream configuration; original custom-run mode still builds. Eighteen existing host suites PASS; diff check PASS. Host suites cover the existing pure receiver/queue/service logic, not the new native-owner branch/preflight or advertising-after-detach ordering. No live/error-injection/stack or RF qualification, no flashing. Player cache restored toOFF. Specific terminal stream errors in the encoded example are preserved rather than overwritten by its generic service-failure fallback.

Native-owner host failure injection, 2026-10-15: added a nineteenth host suite compiling production native-owner, stream-configuration and generic lifecycle/service code against the real pinned IDF ISO/NimBLE headers. Sixteen isolated process scenarios cover admission rejection without owner mutation/initialization/scan, ISR rejection, two-session clean run, controlled idle/restart, explicit/default reasons, custom/built-in runs, initialization/prepare/discovery errors, failed/unclean stream receipts, path failure, detach failure, permissive application completion, acquisition disable failure and rearm failure. Host OS services and discovery/stream/retire boundaries are mocked; no controller/radio structures are copied or emulated. Actual radio retirement, RTOS concurrency and RF/timing are not tested. Host RTOS substitute headers are excluded from firmware builds. The shape validator moved into its own small component source so the test executes production validation without linking a radio implementation.

The test also requires callback information initialized by the application initialization hook to be visible at discovery: checking those populated fields before initialize would reject valid existing applications. No new production failure was reproduced by these scenarios; all native failure receipts remain failures. Nineteen suites PASS on the local Mac. This supersedes the earlier native-owner-branch host-coverage limitation only for the mocked lifecycle/admission contracts, not physical controller/advertising/stack behavior.

After the validator extraction, encoded receiver and original player target builds PASS without compiler warnings. Both compile manifests include the production validator and exclude host fixture includes. The configured player remains adapterOFF; no flashing.

Stream adapter host failure injection, 2026-10-15: added suite20, using the production stream adapter, shape validator, encoded queue/sequence/views and source/control stop policy against the actual IDF headers. Native acquisition/profile/router/encoded bridges, worker delivery and radio run/retire services are mocked. Twenty-five isolated scenarios PASS: clean/reuse/budget/duplicate, dual tail drain, cancellation, ownership/worker admission, startup stages, native run/service, route/offer/delivery/pair errors, output failure, cancellation failure, frozen clock timeout, backpressure and rejection liveness. Successful reuse follows a confirmed clean receipt; failures cannot start another stream object. Final callbacks are checked after mocked retirement, and bridge dispatch counts precede playback hooks. These checks do not execute actual public ISO relay callbacks or RF/RTOS concurrency.

Regression initially failed on invalid encoded metadata refreshing liveness. After fixing REJECTED handling, the suite verifies no audio/liveness credit and silence expiry, while valid backpressure retains liveness. All twenty suites PASS. Target builds: single encoded0x8f090, dual encoded0x8dbd0 and adapterON player0xb4450 PASS without compiler warnings. Original player regression and local adapterOFF restoration recorded after completion below. No flashing.

Original player regression PASS without compiler warnings (0xb8cc0); local cache restored to adapterOFF. All four target builds passed. No flashing performed.

## Native relay observations, 2026-10-15

Twenty-one host suites PASS. The new native-relay suite compiles the actual relay,
public parameter validator and BIG callback registry against the pinned SDK
headers. Host task/time/critical-section services are test substitutes, never
firmware ABI definitions. Checks cover callback-visible statistics/ISO metadata,
sequence wrap, duplicate/stale rejection, missing SDUs, later-copy recovery
counts, disabled paths, foreign-task/ISR rejection, unchanged error output,
disconnect visibility and reset after reattachment. It does not simulate RF,
controller ownership, concurrency or paired-channel scheduling.

Target builds PASS: single encoded receiver, dual encoded receiver and original
player (adapterOFF retained). No flashing performed.

## Paired public ISO relay, 2026-10-15

Twenty-two host suites PASS. Added a dual-channel test compiling the actual ISO
relay, public request validator and BIG callback registry against pinned SDK
headers. Its dual-backend option is explicitly enabled for this host case,
independently of the configured player's option. No firmware options are changed.

The test submits a two-channel request via `esp_ble_iso_big_sync`, establishes
connection on the first valid BIS2 frame, and checks both channel callbacks
precede BIG-start notification and receive delivery. Per-channel information
reports the correct BIS identity. Both channels share timestamps across controller
wrap and maintain independent sequence/rejection/recovery counters. A missing
BIS1 SDU does not affect valid BIS2 delivery. Removing either output path leaves
the other channel delivering; reinstalling resumes without resetting sequence
or clock state. BIG termination requests stop but emits no premature completion;
backend disconnect notification completes both channels then BIG exactly once.
Statistics remain readable in disconnect callbacks and become unavailable after
detach; frames after disconnect emit no callbacks.

These are deterministic task-side checks with simulated RTOS/time services, not
RF, baseband, scheduler or concurrency qualification. No production code changed;
no firmware rebuild or flashing was needed for this test/documentation change.


## Coverage guard and encoded example statistics, 2026-10-15

The host gate now includes a source-level official API check: all 21 pinned
functions have exactly one component definition, declaration tokens match the
saved reviewed baseline, functional/unsupported classification matches source
placement, and README names/counts match. Six checker tests cover clean/whitespace
input, missing/duplicate definitions, SDK additions/removals/signature changes,
stale documentation/classification and nested callback parameters/comments.
These checks do not validate public type layouts, preprocessor branches, semantic
implementation coverage or binary ABI compatibility.

CONFIRMED: six checker tests, the real-tree coverage check (8/21 functional) and
all 22 receiver host suites PASS. Single/dual encoded example builds PASS without
compiler warnings. The encoded example now snapshots component statistics from
the owner poll and disconnect callback into a static one-item overwrite queue;
the logger peeks copied records, with no owner-only query from another task.
Per-SDU duplicated application counters were removed. No flashing or live stack,
logging-load, scheduling or RF qualification performed.

## Reusable player startup live check, 2026-10-15

Flashed player source7e4bc52 with `C3_SAMPLE_STREAM_ADAPTER=ON` to the C3 revision0.4
on USB JTAG/serial. Controller51d9dfd; runtime identifies IDFv6.1-dirty (local SDK).
Retained dual-BIS recovery,9ms reservation,12dB amplifier gain/unity PCM,
one-frame prebuffer and two5ms DMA buffers. App SHA256:
`41a9bf13da2152268bae18530c36e59284f77fc8ed36e579571f70cc96d3b56c`.
Esptool verified flash hashes. Initial capture with console control lines inactive
was empty; a normal reset with console DTR asserted yielded a30-second capture.
Serial closed afterward; the adapterON player remains installed/running.

CONFIRMED in this bounded run: initial acquisition timed out (BIG stopped08),
returned a clean stream receipt and automatically reacquired the source. Both
public channel data paths and BIS identity queries succeeded; BIG started and
48kHz stereo decoding progressed. At29.6s: valid2596/2597, lost5/4 (unchanged
from the first successful-stream progress), recovered13/50, decode_errors0.
SDU input/output drops0; PCM drops1 and underruns1 at final progress. No observed
assert/panic/watchdog/reset after startup. These counters do not establish zero
steady-state playback artifacts: one PCM drop occurred during the capture.
Logger minimum observed free stack572bytes. No source interruption or final
active-stream retirement test was performed. Timestamp accuracy, long-run behavior
and tighter reservations remain unqualified. Raw captures stay outside Git.


## BAP compatibility boundary audit, 2026-10-15

SDK source and H4 archive inspected read-only with ar/nm/objdump/readelf.
`audit_bap_boundary.py` reproduces extraction/attributes/call-relocation inventory
for sink, ISO and stream objects using temporary files; generated evidence stays
outside Git. SDK and archive hashes are recorded in the integration audit.
Confirmed receiver dependencies: internal BIG register/sync/terminate and path
setup/remove, rather than the corresponding public esp_ble_iso_* symbols.
A relocatable link probe combining the actual C3 main object and H4 BAP sink object
failed as expected: single-float versus soft-float ABI. No device code executed,
no crashes/asserts, no firmware edits/build/flash. This does not qualify a shim,
prove full call-graph reachability or establish hardware incompatibility.

## BAP path compile probe and SDR evidence, 2026-10-16

`check_bap_layout.py --idf <pinned SDK>` PASS: real C3 compiler/header layout
assertions agree with recovered H4 codec/path accesses and public constants.
The probe preserves the manifest's toolchain response file, uses temporary output,
and is not part of firmware sources. No opaque BAP layout or runtime qualified.

Read-only nm/objdump of local C3 librftest adctrig corroborates external SDR
capture-control/SRAM-owner addresses; link-map comparison confirms capture SRAM
would overlap the player's live data. External SDR code was not executed.
No device interaction, new asserts/crashes, RF/PHY changes or firmware flashing.

## Source-level BAP mask/path helpers, 2026-10-16

CONFIRMED: all 23 receiver host suites plus six API-checker tests PASS. New helper
checks cover BAP/ISO mask conversion, ascending stream order, deterministic
NO_PREF selection, explicit overcapacity/unavailable/unsupported rejection and
unchanged error outputs. Path tests use actual SDK codec/path types: codec LTV
is not copied into a transparent controller path; controller transcoding/vendor
paths are rejected. The actual paired ISO relay test now builds its request and
path through these helpers before running existing lifecycle/timestamp checks.

Single and dual encoded firmware builds with C3_CIS_RE_BAP_RX_CONTRACT=ON PASS
without compiler warnings; player regression with option OFF PASS. Default stays
OFF, player local stream-adapter option remains ON, no flash. No BAP sink creation,
stock object adaptation, PA/ACL coexistence or library execution was tested.

## Fixed source-level BAP sink state, 2026-10-16

CONFIRMED: all 24 receiver host suites and six API-checker tests PASS. New tests
exercise parsed-profile admission and rejection, metadata freshness, explicit
paired-profile mismatch, stable distinct unbound stream objects, selected BIS2,
armed local PA handoff versus real loss, connection gating, stale generations
across reused PA handles, generation exhaustion, retained failed retirement and
blocked reopen. The state model emits no callbacks or radio operations.

Initial header compilation exposed the SDK's unconditional BAP subgroup-bound
prototypes and audio common-header dependency. The experimental option now exports
those actual include directories and supplies the pinned Kconfig default 1 only
when undefined; it does not enable stock Audio/ISO or a BASS service. Both single
and dual encoded target builds with the option ON PASS without compiler warnings.
No live backend wiring, firmware flashing or BAP interoperability qualified.

## BAP stream binding through the native relay, 2026-10-16

New bridge suite uses actual SDK BAP/ISO types, the real native ISO relay and
fixed sink state, with simulated OS/time services and no radio. Nine isolated
scenarios cover clean paired reception, pending cancellation, path failure,
wrong SDU length, foreign-task/ISR callbacks, refused BIG sync, pointer-ownership
violation, clean reuse and single selected BIS2 at24kHz/60bytes. Generated codec
LTV round-trips through the independent BASE parser. Paired lost/valid data,
sequence wrap and matching timestamps are forwarded unchanged; selected BIS2's
synchronization reference normalizes to the common BIG time.

Failures request retirement without early stopped callbacks. Accepted pending
cancellation notifies disconnected then stopped for every stream, even without
started. Release during callbacks, before native detach, after pointer ownership
changes or with a failed cleanup receipt is refused; storage/pointers remain
retained. Successful release restores original application codec/QoS pointers.
Tests cover reuse and no premature release, not actual RTOS concurrency or RF.

Review found and removed a timeout-based ownership inference: the bridge now
uses an explicit native owner query. Its suite compiles with fallback silence0
to ensure that valid configuration does not prevent owner-side BIG sync. No
controller layouts or undocumented ABI declarations introduced.

Final gate: all 25 receiver suites, nine bridge scenarios and six API-checker tests
PASS. Single/dual encoded builds with the experimental bridge enabled and player
regression with it disabled PASS without compiler warnings. Installed firmware
was not changed. These are host/build checks, not live BAP startup, callback-load,
stack-headroom, PA handoff or interoperability qualification.

### 2026-10-16: BAP event admission

CONFIRMED (host): mismatched generation, PA handle, Broadcast_ID, advertiser
address/type/SID and out-of-range ID cannot mutate the sink model. Unknown event
kinds and metadata attached to a release are rejected. Confirmed armed release
preserves pending state, duplicate release is rejected, and real loss stops even
an armed handoff. Existing stream-binding lifecycle scenarios remain passing.
All 25 host suites and six API-checker tests pass. Single encoded C3 target build
with `C3_CIS_RE_BAP_RX_CONTRACT=ON` passes. SDK/controller pin unchanged from the
preceding entry; no hardware test or flash, no new ABI or RF claims.

### 2026-10-16: BAP acquisition handoff and final refresh

CONFIRMED (host/build): existing 25 suites and six API-checker tests pass. Binding
suite now has eleven scenarios; BIS2 exercises the callable acquisition bridge
with simulated release/refresh receipts and real ISO relay delivery. Foreign-task
and duplicate handoff are refused. Simulated release failure retains armed PA;
selected-profile refresh failure retains released pending state. Both retire via
normal accepted BIG disconnect and native detach, with no started callback.
State tests reject changes to selected frequency/frame size/presentation delay/
location/subgroup/topology, missing BIS2, changed transport and backwards count;
rejections preserve state. Advancing count/offset is accepted.

Single encoded C3 build with BAP option enabled and player regression build with
it disabled pass without compiler warnings. SDK/controller pin unchanged; no
silicon experiments, firmware flash or new ABI evidence. The optional final
acquisition callback runs before controller preparation; NULL preserves current
callers. Live frontend adoption, RF timing and callback-load tests remain UNKNOWN.

### 2026-10-16: opt-in encoded BAP frontend

CONFIRMED (host/build): real example frontend + BAP binding + ISO relay exercise
announcement/PA matching, parsed metadata selection, official BIG request,
confirmed local release, encoded delivery, disconnect/detach and pointer release.
Both one/two-channel builds run clean and reused sessions, missing announcement,
wrong advertiser, wrong established handle and real PA-loss-before-release
scenarios (six each). Positive local release drains a simulated queued PA-loss
notification without retiring the logical sink. Real loss blocks handoff and
retains the accepted BIG until normal termination/disconnect/detach. A false
completion receipt retains storage. Generic stream tests verify dispatch through
the new optional acquisition callback and correct context propagation.

All 25 host suites, six API-checker tests, single/two-BIS opt-in target builds and
normal player regression build PASS without compiler warnings. Pin remains IDF
fff9895c82d744c7237be8847347bdd1b07c6643 / controller51d9dfd; no new ROM ABI,
MMIO or silicon claims. No firmware flashed. Hardware discovery, native ownership
receipts, RF timing and task/stack headroom are not simulated-test conclusions.
