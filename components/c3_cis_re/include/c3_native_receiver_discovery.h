#pragma once
#include "c3_native_receiver_session.h"
/* Serialized normal-task discovery, after successful session_begin. The same
 * acquisition/observer bindings must be used for scan startup and recovery.
 * Storage and callbacks remain valid for the blocking wait. No controller reset
 * or implicit cleanup on failure. Codec/audio policy is not part of discovery. */
typedef struct {
    c3_bis_acquisition_t *acquisition;
    const c3_bis_acquisition_observers_t *observers;
    void *observation;
    void (*tick)(void *);
    uint8_t own_addr_type;
    bool duplicates, recover_lost_sync;
    bool (*acl_idle)(void *);
    /* Optional diagnostic/application service before stop admission. Only
     * WAITING/CANCELLED/FAILED are allowed. NULL is normal operation. */
    c3_bis_acquisition_wait_result_t (*service)(void *);
    void *context;
} c3_native_discovery_t;
/* Attach and start scanning, then commit the matching discovery configuration.
 * Outputs retain caller state on failure; startup stage/status describe retained
 * attachment/acquisition state. Observers/context follow session lifetime rules. */
esp_err_t c3_native_receiver_discovery_begin(const c3_native_session_start_t *,
    bool recover_lost_sync,bool (*acl_idle)(void *),void *context,
    c3_native_discovery_t *,c3_native_session_stage_t *,int *discovery_status);
typedef enum {
    C3_NATIVE_DISCOVERY_ARGUMENT, C3_NATIVE_DISCOVERY_PA_EVENTS,
    C3_NATIVE_DISCOVERY_SERVICE, C3_NATIVE_DISCOVERY_CANCELLED,
    C3_NATIVE_DISCOVERY_DISABLED, C3_NATIVE_DISCOVERY_RECOVERY,
    C3_NATIVE_DISCOVERY_SELECTION, C3_NATIVE_DISCOVERY_READY
} c3_native_discovery_stage_t;
c3_bis_acquisition_wait_result_t c3_native_receiver_discovery_wait(
    const c3_native_discovery_t *,uint32_t timeout_ms,c3_biginfo_t *,
    c3_bis_plan_t *,c3_bis_rx_candidate_t *,c3_native_discovery_stage_t *);
/* Default handoff bridge: drain PA events, publish verified BIGInfo and obtain
 * the application's accepted official BIG request. BIG is in/out: the
 * application may populate it during the synchronous announcement callback.
 * Otherwise the legacy single-channel fallback is used. Commit on success.
 * Rejection retains state; caller owns the existing handoff/retirement receipt. */
esp_err_t c3_native_receiver_discovery_request(uint16_t pa_handle,
    const c3_biginfo_t *,esp_ble_iso_big_t **);
bool c3_native_receiver_discovery_release_notify(void);

#include "c3_bis_acquisition_handoff.h"
/* Default native PA-to-BIS handoff. Reuses the verified release/reset/freshness
 * gates. No codec, scheduler profile or RX start is implied by success. */
bool c3_native_receiver_discovery_handoff(const c3_native_discovery_t *,
    c3_biginfo_t *,c3_bis_plan_t *,c3_bis_rx_candidate_t *,
    esp_ble_iso_big_t **big,uint32_t lead_hus,c3_bis_acquisition_handoff_result_t *);

/* Compact owner acquisition configuration after discovery_begin. Selection
 * and handoff are one operation; cancellation remains an explicit caller-owned
 * acquisition receipt. No automatic cleanup, profile setup or radio start. */
typedef struct {
    const c3_native_discovery_t *discovery;
    esp_ble_iso_big_t **big;
    uint32_t timeout_ms,lead_hus;
} c3_native_acquire_t;
typedef struct {
    c3_bis_acquisition_wait_result_t selection;
    c3_native_discovery_stage_t discovery_stage;
    c3_bis_acquisition_handoff_result_t handoff;
} c3_native_acquire_result_t;
esp_err_t c3_native_receiver_acquire(const c3_native_acquire_t *,c3_biginfo_t *,
    c3_bis_plan_t *,c3_bis_rx_candidate_t *,c3_native_acquire_result_t *);
