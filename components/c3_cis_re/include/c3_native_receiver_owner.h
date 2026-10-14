#pragma once
#include "c3_native_receiver_discovery.h"
#include "c3_bis_receiver_owner.h"
/* Fixed native owner configuration. Application hooks remain task-side:
 * initialize official ISO callbacks, reset per-session playback/diagnostics,
 * run the prepared stream, and finish application output receipts. Native
 * attachment/discovery/rearm/retirement/idle-wait are component defaults. */
typedef struct {
    c3_native_session_start_t startup; /* Common-initialized info only; no legacy client. */
    bool recover_lost_sync;
    uint8_t advertising_instance;
    c3_bis_owner_mode_t mode;
    uint32_t max_sessions;
    bool (*acl_idle)(void *);
    bool (*initialize)(void *);
    bool (*prepare)(uint32_t,void *);
    bool (*run)(void *);
    bool (*complete)(uint32_t,bool,void *);
    esp_err_t (*path_status)(void *);
    uint8_t (*reason)(void *);
    c3_bis_receiver_frame_cb_t frame; /* Optional observer; not an ISO re-dispatcher. */
    c3_bis_receiver_lifecycle_cb_t lifecycle;
    void *context;
} c3_native_owner_config_t;
typedef struct {
    c3_native_owner_config_t config;
    c3_native_discovery_t discovery;
    c3_native_session_stage_t startup_stage;
    int discovery_status;
    esp_err_t startup_rc,retire_rc,path_rc;
    bool running,disable_ok;
} c3_native_receiver_owner_t;
/* Zero-initialize address-stable storage once. Call on the persistent owner
 * task while IDLE. Configuration is copied; pointed-to storage must outlive the
 * service and remain retained after a failed ownership receipt. No BLE/task
 * creation, allocation, forced reset or teardown on failed receipts. */
bool c3_native_receiver_owner_start(c3_native_receiver_owner_t *,
    const c3_native_owner_config_t *,c3_bis_receiver_start_stage_t *);
