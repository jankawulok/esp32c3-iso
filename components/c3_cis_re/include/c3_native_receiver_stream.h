#pragma once
#include "c3_native_receiver_discovery.h"
#include "c3_native_receiver_profile.h"
#include "c3_native_receiver_rx.h"
#include "c3_native_receiver_router.h"
#include "c3_native_receiver_encoded.h"
#include "c3_bis_rx_policy.h"
typedef struct {
    const c3_native_discovery_t *discovery;
    esp_ble_iso_big_t **big;
    uint32_t selection_timeout_ms,lead_hus,run_seconds,drain_period_ms;
    uint8_t delivery_budget; /* 0 defaults to1 single/4 dual; maximum8. */
    c3_bis_dual_t *dual_storage; /* Required only for two official channels. */
    /* Optional owner-side acquisition frontend. NULL uses the standard ISO
     * discovery path. Must preserve selection/cancellation/handoff receipts;
     * failure retains attachment and storage just like default acquisition. */
    esp_err_t (*acquire)(const c3_native_acquire_t *,c3_biginfo_t *,c3_bis_plan_t *,
        c3_bis_rx_candidate_t *,c3_native_acquire_result_t *,void *);
    esp_err_t (*prepare_output)(const c3_bis_profile_t *,uint8_t channels,void *);
    bool (*finish_output)(bool radio_clean,void *);
    void (*poll)(void *); /* Optional bounded owner-task service; no ISO re-dispatch. */
    /* Optional nonblocking capacity check before consuming an encoded frame. */
    bool (*can_deliver)(void *);
    void (*frames)(const c3_bis_receiver_frame_t *,uint8_t channels,void *);
    void (*control)(const c3_bis_packet_result_t *,uint16_t counter,void *);
    bool (*admit_map)(const c3_big_control_packet_t *,void *);
    void *context;
} c3_native_stream_config_t;
typedef enum {
    C3_NATIVE_STREAM_ARGUMENT, C3_NATIVE_STREAM_ACQUIRE, C3_NATIVE_STREAM_CANCELLED,
    C3_NATIVE_STREAM_PROFILE, C3_NATIVE_STREAM_ROUTING, C3_NATIVE_STREAM_OUTPUT,
    C3_NATIVE_STREAM_OPEN, C3_NATIVE_STREAM_RUNNING, C3_NATIVE_STREAM_DRAIN,
    C3_NATIVE_STREAM_FINISH, C3_NATIVE_STREAM_CLEAN
} c3_native_stream_stage_t;
/* Fixed, zero-initialized/address-stable storage. Configuration is copied;
 * pointed-to callback/discovery/BIG/dual storage must outlive failed receipts. */
typedef struct {
    c3_native_stream_config_t config;
    c3_native_acquire_result_t acquisition;
    c3_native_profile_result_t preparation;
    c3_native_rx_receipt_t opened;
    c3_native_run_receipt_t run;
    c3_biginfo_t info;
    c3_bis_plan_t plan;
    c3_bis_rx_candidate_t candidate;
    c3_bis_profile_t profile;
    c3_bis_packet_router_t router;
    c3_bis_encoded_t encoded;
    c3_bis_sdu_task_stats_t sdu_stats;
    union { c3_bis_sdu_delivery_t single;c3_bis_dual_pair_t pair; } scratch;
    c3_bis_receiver_frame_t views[2];
    c3_native_stream_stage_t stage;
    c3_bis_rx_stop_reason_t stop_reason;
    esp_err_t error;
    int64_t begin_us,last_audio_us;
    uint32_t audio_packets,rejected_packets,delivered_sdus,delivery_backpressure;
    bool active,clean;
} c3_native_receiver_stream_t;
/* Blocking ACQUIRING owner operation after discovery_begin. Acquires/adopts
 * official BIG request, prepares backing, routes packets, dispatches encoded
 * SDUs, supervises source/control/stop, and retires the radio/worker. No codec,
 * I2S, heap, task creation or final native detach. Owner service performs detach
 * only after this returns a clean receipt. Failure retains the active singleton
 * and state; never automatically reuse or reset it. */
/* Configuration shape/range check only; no host/controller/state access.
 * Discovery must be bound, but its runtime ownership is checked by run. */
bool c3_native_receiver_stream_config_valid(const c3_native_stream_config_t *);
esp_err_t c3_native_receiver_stream_run(c3_native_receiver_stream_t *,const c3_native_stream_config_t *);
uint8_t c3_native_receiver_stream_reason(const c3_native_receiver_stream_t *);
