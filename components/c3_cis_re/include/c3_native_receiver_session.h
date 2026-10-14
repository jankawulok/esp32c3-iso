#pragma once
#include "c3_native_receiver_client.h"
#include "c3_bis_acquisition.h"
/* Serialized receiver owner startup. Pointers remain application/component-owned.
 * Attach precedes optional observer and discovery. Failure retains attachment
 * and acquisition state; do not issue blind teardown or controller reset. */
typedef enum { C3_NATIVE_SESSION_ATTACH, C3_NATIVE_SESSION_OBSERVER,
    C3_NATIVE_SESSION_DISCOVERY, C3_NATIVE_SESSION_READY, C3_NATIVE_SESSION_ARGUMENT } c3_native_session_stage_t;
typedef struct {
    /* Exactly one: legacy client attachment, or common-initialized info. */
    c3_native_receiver_client_t *client;
    const esp_ble_iso_init_info_t *info;
    c3_bis_acquisition_t *acquisition;
    const c3_bis_acquisition_observers_t *observers;
    void *observation;
    void (*tick)(void *);
    bool (*after_attach)(void);
    uint8_t own_addr_type;
    bool duplicates;
    uint32_t host_wait_ms;
} c3_native_session_start_t;
esp_err_t c3_native_receiver_session_begin(const c3_native_session_start_t *,
    c3_native_session_stage_t *stage,int *discovery_status);

/* Between clean sessions, stop owned advertising and confirm acquisition
 * reset/rescan readiness. Next session_begin attaches before actual scan start.
 * Does not start scanning early or reset controller on failure. */
bool c3_native_receiver_session_rearm(c3_bis_acquisition_t *,
    uint8_t advertising_instance,bool acl_idle);
