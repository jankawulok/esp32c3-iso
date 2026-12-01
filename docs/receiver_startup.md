# Reusable discovery and receiver startup

> [!NOTE]
> Sections describing `"host suites pass / not flashed"` or `"build-checked only"` below are dated October 14–15, 2026 extraction notes. Both `c3_native_receiver_owner` and the stream-run / BAP frontend adapters have since run bounded silicon tests and full `esp-emu` + Bumble host verification; see [`status.md`](status.md) and [`validation.md`](validation.md) for current receipts.

Normal discovery no longer needs a player-specific selection loop or native BIG/PA handoff callbacks. `c3_native_receiver_discovery.h` supplies the backend owner operations. These are component integration helpers; no new Espressif header symbols are invented.

## Owner sequence

Use `c3_native_receiver_owner_start` with zero-initialized, address-stable owner storage and initialize the acquisition once. The generic `c3_bis_receiver_start` remains available for legacy/diagnostic backends. NimBLE initialization and host synchronization remain project setup. The application initializes/registers its official ISO callbacks on the owner task before scanning.

1. Populate `c3_native_session_start_t` with common-initialized ISO info (or the legacy client), acquisition, optional observer/metrics hooks, scan address/duplicate policy and host wait budget.
2. Call `c3_native_receiver_discovery_begin` with the ACL-idle callback and recovery policy. This attaches first, starts scanning, and commits a reusable discovery configuration only on success. Observer/context storage must remain alive throughout discovery/recovery. An attach/scan failure retains state and its startup stage; it is not permission to detach/reset blindly.
3. The normal player uses `c3_native_receiver_acquire` with a compact `c3_native_acquire_t` (committed discovery config, BIG pointer, timeout and anchor lead), combining selection and handoff. The lower-level stages remain available for diagnostics. Call `c3_native_receiver_discovery_wait` with the committed configuration, timeout and selected BIGInfo/plan/BASE candidate outputs. Normal operation needs no custom service callback. The component drains native PA events, honors application stop, rejects a disabled acquisition service and performs guarded lost-sync recovery when enabled. The optional service hook supports cancellation diagnostics, not controller manipulation.
4. On CANCELLED, obtain the existing acquisition cancellation receipt. On READY, call `c3_native_receiver_discovery_handoff` with the same configuration and application's address-stable BIG pointer. It publishes verified BIGInfo, accepts the application's official `esp_ble_iso_big_sync` request, obtains PA release/reset/freshness receipts, and returns the future plan. The application can assign the BIG pointer synchronously from its BIGInfo callback; the legacy single-channel fallback runs only if no BIG was assigned.
5. Use `c3_native_receiver_prepare_candidate` to select the official requested BIS, validate the paired BASE profile and prepare radio/transport backing. It commits plan/candidate/profile only on success; a radio-stage failure still retains changed backing and its receipt. Open any application codec/output, then call `c3_native_receiver_start_rx`. Successful handoff/profile setup does not mean packets have been received or that a BIG-connected callback has occurred.
6. `c3_native_receiver_run` polls native commands and runs the existing radio loop plus ordered retirement/HCI-end/worker drain/listener release. Application hooks consume encoded data and provide stop/audio policy; an optional poll hook is only for application/diagnostic service. Native service errors request orderly retirement and leave a failed receipt. Do not detach based on a false return.
7. Stop and retire with the existing radio/worker receipts. Use `c3_native_receiver_session_rearm` between clean sessions. Failed ownership receipts retain state; no automatic reset or force reuse was added.

All operations above are serialized normal-task calls. Discovery configuration retains callback pointers, not the temporary startup structure itself. There are no new tasks, allocation paths, controller ABI declarations or RF settings in this extraction. Existing acquisition task/rings and ownership gates are reused.

## Validation

2026-10-14: normal two-BIS player target build and sixteen existing host suites pass. Those host suites cover existing task-side receiver logic, not live discovery; this relocation has not been flashed or RF-qualified. Legacy/contract diagnostics retain their specialized handoff paths. The fixed scan recovery parameters now come from the successful startup configuration rather than duplicated player settings.

## Encoded pair delivery and remaining integration

`c3_native_receiver_pair` validates borrowed paired SDU views and delivers both official receive channels. Both views carry the common BIG timing; a usable channel is dispatched first so a missing left SDU can be delivered after right establishes the connection. The optional returned views allow the example to decode immediately, outside controller callbacks. `c3_bis_dual_view` is the pure task-side view constructor; it rejects mismatched counters, malformed payload lengths/copy indexes or invalid timing without mutating outputs.

The normal example uses component candidate preparation, paired delivery and native run/shutdown. Codec/I2S close and application diagnostics remain outside the backend, followed by the existing final native retire/detach once lifecycle and cleanup receipts allow it. Do not detach early while application outputs remain owned.

## Packet and BIG-control routing

After candidate/profile preparation, call `c3_native_receiver_router_init` with the admitted frame size and optional diagnostic map filter. It binds the current official BIS identities/channel count, compiled logical control slot and existing map mailbox publisher. State is fixed and task-owned. No new radio structures or register layouts are defined.

Inside the CRC-qualified DTM record drain, `c3_native_receiver_route` obtains BIS/copy identity from the compact record metadata. Control-slot packets require control BIS identity0 and a valid control header; audio requires the selected BIS identity, admitted size/copy and unframed header. Audio-shaped packets cannot publish a channel map. Map CSSN is acknowledged only after successful publication; malformed or filtered controls do not acknowledge it. Termination bypasses the optional map-loss filter, latches the first reason and blocks subsequent audio. A faulted CSSN watch also blocks audio while normal radio retirement runs.

The router returns classification and decoded control/application result; the example formats diagnostics in its task and submits admitted encoded audio to its fixed queues. It adds no logging, allocation or packet storage. Input must already be CRC/identity qualified by the radio record path; this is not an arbitrary over-the-air PDU decoder. Shape checks now precede audio CSSN observation, preventing wrong-BIS/size packets from altering the watch.

## Encoded SDU service

`c3_bis_encoded_t` now holds the encoded configuration and single-channel delivery sequence. For one channel it submits through the existing fixed SDU worker. For two channels it references caller-supplied fixed `c3_bis_dual_t` storage; this avoids allocating a second pair queue or reserving dual queues in single-channel projects.

After profile and timing preparation, call `c3_native_receiver_encoded_init`. It binds the actual official channel count/BIS, frame size, timing and existing SDU delay. Initialization requires the acquiring lifecycle and a stopped/drained worker receipt before changing queue state. `c3_native_receiver_encoded_offer` takes already packet-router-admitted payloads and uses the current record's BIS/copy metadata. It reports admission/backpressure without turning RF loss or duplicate rejection into an API ownership failure.

For one BIS, take the next worker delivery and call `c3_native_receiver_encoded_deliver`. The component admits its shape/counter, dispatches the official ISO callback once for a forward SDU, then calls the existing optional receiver observer. Observers must not re-dispatch the same SDU through ISO; the player now only performs application diagnostics there. Duplicate/stale delivery does not decode or dispatch. Missing SDUs retain the scheduled timing and emit a null payload for PLC.

For two BISes, `c3_native_receiver_encoded_pair` polls at most one due pair and dispatches both channels using the existing common-timing path. It returns borrowed views into the caller's pair storage for optional task-side decoding. The player keeps its four-pair service budget, one-channel decoder policy and existing buffering. Deadline/retransmission algorithms and radio windows are unchanged.

The stream-run adapter below now provides the common run/packet-sink assembly. Official `common_init` plus `big_sync` alone still requires the backend owner and NimBLE startup integration.

2026-10-14 follow-up: player target build passes without compiler warnings; sixteen host suites pass, including expanded pair-view and dual-profile rejection checks. No flashing or live run of this extraction. Callback scheduling, stack headroom and native error retirement remain hardware qualification tasks.

2026-10-14 packet/acquisition follow-up: warning-free player target build and seventeen host suites PASS. The new router suite covers two-BIS and selected BIS2 identity, wrong control provenance, malformed headers/lengths, failed map publication without CSSN acknowledgment, filtered map loss, termination/duplicate reason preservation and blocking after a CSSN fault. Native metadata bridging and combined acquisition are build-verified only; no flashing or live RF tests.

2026-10-14 encoded-service follow-up: warning-free player target build and eighteen host suites PASS. New encoded tests cover selected BIS2 admission, fixed submit copying/backpressure, low16 counter wrap/gaps, duplicate/stale delivery, transactional malformed-delivery rejection, common clock wrap, and independent dual loss/recovery. Official callback bridging/startup guards are target-build checked only. No flashing or live callback/stack/latency qualification.

## Native owner configuration

`c3_native_owner_config_t` now combines startup/scan settings, ACL-idle admission, owner mode and session limit. The application may initialize its official ISO callbacks, reset session-local playback/diagnostics, run the stream, and validate application completion. Optional frame/lifecycle hooks are observers; frame observers must not repeat ISO dispatch. Optional path-status and reason hooks supply existing application API/stop policy. No application rearm, acquisition-disable or controlled wait callback is required.

`c3_native_receiver_owner_start` copies the configuration into fixed owner storage and calls the existing lifecycle service. Default prepare attaches and starts discovery, default rearm obtains the acquisition/advertising receipts, default complete checks path status and performs native retire/detach only after clean radio/application run receipts, and default disable stops acquisition. An application completion hook cannot turn a failed native receipt into success. Controlled mode waits at20ms intervals while IDLE for START_PENDING; source loss still follows existing automatic reacquisition policy.

The owner must be zero initialized and called from a normal task while IDLE. Pointed-to application/acquisition/observer storage must remain address-stable through clean completion and remain retained after failure. BLE/task creation, codec/I2S shutdown and runtime stream work are still project integration. Last startup stage/status and path/retire receipts remain in the owner object for diagnostics. Initialization hooks must match the application's lifetime policy; this entry does not silently unregister/reinitialize persistent common callbacks.

Fixed generic controlled-wait callback context: the service previously passed its owner-adapter pointer directly to the application wait callback. The adapter now forwards the original application context, matching prepare/run/complete and other hooks. The old player ignored the argument, hiding this bug; the regression test checks its exact non-null context during a controlled stop.

2026-10-14 owner follow-up: warning-free player target build and eighteen host suites PASS, including the controlled-wait context regression. Native default startup/rearm/retirement/idle-wait are target-build checked only. No flashing or live lifecycle/stack qualification.

## Stream-run adapter (2026-10-15)

`c3_native_receiver_stream_run` combines acquisition/handoff, candidate/profile preparation, packet routing, encoded SDU delivery, source/control supervision and ordered radio/worker retirement. Call it from the native owner's `run` hook with fixed, zero-initialized `c3_native_receiver_stream_t` storage, the owner's discovery configuration and the official BIG pointer. It blocks for the session. See [the encoded-only example](../examples/iso_receiver/README.md) for a complete application.

Single-channel delivery uses the existing fixed worker; two-channel delivery requires caller-owned `dual_storage`. The default delivery budget is one single SDU or four stereo pairs per drain. Optional `prepare_output`, `frames`, `poll` and `finish_output` hooks keep codec/I2S policy outside the component. Frame views are borrowed only for the hook duration. Public ISO callbacks are already dispatched once; hooks must not dispatch them again. Packet/control/output hooks run in normal tasks and should remain bounded.

The adapter monitors source silence, termination, CSSN/map faults and application stop. After confirmed radio retirement, it drains valid queued dual copies through their deadlines with a 100 ms bound; it does not generate an endless tail of future PLC frames. Output completion runs after clean radio/worker retirement. Final BIG detach remains the native owner's completion operation.

One fixed active-stream pointer bridges the existing context-free final-consume hook. Failures retain it and the stream/storage receipts, preventing a new session from overwriting uncertain ownership. Do not clear or reuse failed state. Confirmed acquisition cancellation and fully clean completion release it. The adapter does not create tasks, initialize NimBLE, allocate packet storage or decode audio.

The new example demonstrates official common initialization, BIG sync, data-path setup and encoded receive callbacks plus the component owner/stream extensions. It does not advertise or initiate ACL connections. General ACL/playback coexistence remains unsupported. Fresh defaults explicitly enable periodic sync/trace, DTM backing, cache-safe GPTimer controls, 1 kHz FreeRTOS ticks and ECO3 minimum silicon rather than depending on a previous local sdkconfig.

## Encoded two-BIS packaging

Two-BIS backend/recovery no longer requires a codec-enabled component. That historical CMake restriction belonged to the original stereo proof application; radio metadata, packet routing, pair queues, profile admission and official callback dispatch have no decoder dependency. Capacity, timing, seven-job/control and ownership gates are preserved. `examples/iso_receiver` now demonstrates the same stream adapter with two fixed channels and dual storage; its paired build option includes the required radio flags and eight-activity SDK overlay. Configure distinct build/sdkconfig paths for different profiles. No decoder source or vendor codec archive is required for this mode.

## Player integration

`examples/bis_player` now offers `C3_SAMPLE_STREAM_ADAPTER=ON` as an opt-in run path. It supplies codec/PCM prepare, borrowed-frame decode, task poll/progress, control diagnostics and clean-output completion hooks. The adapter's optional `poll` runs after native command service in the normal owner task, before the usual record drain/consume/stop loop. It must remain bounded; the player only publishes snapshots and wakes its existing logger.

Shared decoder helpers keep single SDU diagnostics/packed stereo and independent dual PLC outside ISO dispatch. The component dispatches once before the player's frame hook. Existing decoder, dual storage, PCM output and logger resources are reused. The original run remains the default comparison path until live qualification. Failed receipts retain stream/decoder/output ownership; no blind restart or close is introduced.

## Owner-managed stream run

The native owner now accepts exactly one run mode: an application `run` callback, or `.stream` pointing to fixed `c3_native_receiver_stream_t` storage plus `.stream_config`. For the built-in mode leave `stream_config.discovery=NULL`; the owner binds its own discovery after startup. Other stream hooks, context and pointers keep their independent lifetime contract; stream context is not implicitly replaced with owner context.

Before initialization/discovery, the owner rejects both/neither run modes, an already active stream, a competing discovery binding, or invalid stream pointer/range settings. `c3_native_receiver_stream_config_valid` is a shape check only: it does not access host/controller state or establish runtime ownership. The owner uses it with its discovery binding; runtime stream entry retains the existing owner/lifecycle/worker checks.

Per-session `stream_rc` records the actual built-in run result and resets before prepare. The default disconnect reason comes from that stream; an explicit application reason hook still takes precedence. The run must return both ESP_OK and a clean stream receipt before native completion can detach. Custom run mode remains available for diagnostics and the original player path.

The encoded example and adapter-backed player now configure this built-in mode directly; no run/reason glue is required. The player restarts advertising from its completion hook only after successful native detach and application checks. Previously the opt-in wrapper resumed advertising after radio/output cleanup but before path-status/native-detach checks, allowing advertising even if those later checks failed. Failed completion now retains suppression. This ordering is build-checked, not live-qualified.

Source liveness counts radio-admitted encoded offers except REJECTED metadata. Duplicate/late copies and local queue backpressure still prove source presence; malformed encoded metadata does not postpone source-silence retirement. The adapter keeps the rejected-record counter for task-side diagnosis.
