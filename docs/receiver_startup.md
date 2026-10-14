# Reusable discovery and receiver startup

Normal discovery no longer needs a player-specific selection loop or native BIG/PA handoff callbacks. `c3_native_receiver_discovery.h` supplies the backend owner operations. These are component integration helpers; no new Espressif header symbols are invented.

## Owner sequence

Use the existing fixed receiver owner/lifecycle service (`c3_bis_receiver_start`) and initialize the address-stable acquisition once. NimBLE initialization and host synchronization remain project setup. The application initializes/registers its official ISO callbacks on the owner task before scanning.

1. Populate `c3_native_session_start_t` with common-initialized ISO info (or the legacy client), acquisition, optional observer/metrics hooks, scan address/duplicate policy and host wait budget.
2. Call `c3_native_receiver_discovery_begin` with the ACL-idle callback and recovery policy. This attaches first, starts scanning, and commits a reusable discovery configuration only on success. Observer/context storage must remain alive throughout discovery/recovery. An attach/scan failure retains state and its startup stage; it is not permission to detach/reset blindly.
3. Call `c3_native_receiver_discovery_wait` with the committed configuration, timeout and selected BIGInfo/plan/BASE candidate outputs. Normal operation needs no custom service callback. The component drains native PA events, honors application stop, rejects a disabled acquisition service and performs guarded lost-sync recovery when enabled. The optional service hook supports cancellation diagnostics, not controller manipulation.
4. On CANCELLED, obtain the existing acquisition cancellation receipt. On READY, call `c3_native_receiver_discovery_handoff` with the same configuration and application's address-stable BIG pointer. It publishes verified BIGInfo, accepts the application's official `esp_ble_iso_big_sync` request, obtains PA release/reset/freshness receipts, and returns the future plan. The application can assign the BIG pointer synchronously from its BIGInfo callback; the legacy single-channel fallback runs only if no BIG was assigned.
5. Use `c3_native_receiver_prepare_profile` and `c3_native_receiver_start_rx` for radio/profile startup. Codec, payload routing and playback remain task-side integration work. Successful discovery/handoff does not mean packets have been received or that a BIG-connected callback has occurred.
6. Stop and retire with the existing radio/worker receipts. Use `c3_native_receiver_session_rearm` between clean sessions. Failed ownership receipts retain state; no automatic reset or force reuse was added.

All operations above are serialized normal-task calls. Discovery configuration retains callback pointers, not the temporary startup structure itself. There are no new tasks, allocation paths, controller ABI declarations or RF settings in this extraction. Existing acquisition task/rings and ownership gates are reused.

## Validation

2026-10-14: normal two-BIS player target build and sixteen existing host suites pass. Those host suites cover existing task-side receiver logic, not live discovery; this relocation has not been flashed or RF-qualified. Legacy/contract diagnostics retain their specialized handoff paths. The fixed scan recovery parameters now come from the successful startup configuration rather than duplicated player settings.

Remaining extraction: a single backend run service owning profile preparation, SDU routing and session cleanup, with audio optional. Current applications still supply the owner lifecycle and encoded payload sink. Official `common_init` plus `big_sync` alone is not yet a complete receiver startup interface.
