# Reusable discovery and receiver startup

Normal discovery no longer needs a player-specific selection loop or native BIG/PA handoff callbacks. `c3_native_receiver_discovery.h` supplies the backend owner operations. These are component integration helpers; no new Espressif header symbols are invented.

## Owner sequence

Use the existing fixed receiver owner/lifecycle service (`c3_bis_receiver_start`) and initialize the address-stable acquisition once. NimBLE initialization and host synchronization remain project setup. The application initializes/registers its official ISO callbacks on the owner task before scanning.

1. Populate `c3_native_session_start_t` with common-initialized ISO info (or the legacy client), acquisition, optional observer/metrics hooks, scan address/duplicate policy and host wait budget.
2. Call `c3_native_receiver_discovery_begin` with the ACL-idle callback and recovery policy. This attaches first, starts scanning, and commits a reusable discovery configuration only on success. Observer/context storage must remain alive throughout discovery/recovery. An attach/scan failure retains state and its startup stage; it is not permission to detach/reset blindly.
3. Call `c3_native_receiver_discovery_wait` with the committed configuration, timeout and selected BIGInfo/plan/BASE candidate outputs. Normal operation needs no custom service callback. The component drains native PA events, honors application stop, rejects a disabled acquisition service and performs guarded lost-sync recovery when enabled. The optional service hook supports cancellation diagnostics, not controller manipulation.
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

Remaining extraction: packet/control routing and single-channel encoded delivery orchestration, followed by a compact top-level run configuration requiring fewer hooks. Applications still supply the owner lifecycle and packet sink. Official `common_init` plus `big_sync` alone is not yet a complete receiver startup interface.

2026-10-14 follow-up: player target build passes without compiler warnings; sixteen host suites pass, including expanded pair-view and dual-profile rejection checks. No flashing or live run of this extraction. Callback scheduling, stack headroom and native error retirement remain hardware qualification tasks.
