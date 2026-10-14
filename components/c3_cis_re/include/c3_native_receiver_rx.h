#pragma once
#include "c3_native_receiver.h"
#include "c3_bis_rx_loop.h"
#include "c3_dtm_probe.h"
/* Owner-task qualified receive bootstrap after profile/transport preparation.
 * Existing fixed 2M backend uses stock Test RX as bootstrap; BIS channel/AA/CRC
 * come from the prepared plan, not the seed Test RX channel. No codec calls.
 * Sink/context remain valid through confirmed retirement. Failure retains partial
 * worker/listener/radio ownership and the receipt; never blindly advertise/reset. */
typedef enum {
    C3_NATIVE_RX_ARGUMENT, C3_NATIVE_RX_HOST, C3_NATIVE_RX_PROBE,
    C3_NATIVE_RX_WORKER, C3_NATIVE_RX_OPEN, C3_NATIVE_RX_READY
} c3_native_rx_stage_t;
typedef struct {
    c3_native_rx_stage_t stage;
    esp_err_t probe_rc,worker_rc;
    bool worker_started,sink_installed;
    c3_bis_rx_open_t open;
} c3_native_rx_receipt_t;
esp_err_t c3_native_receiver_start_rx(const c3_bis_timing_t *,c3_dtm_payload_fn,
    void *sink_context,bool (*acl_idle)(void *),void *acl_context,c3_native_rx_receipt_t *);

/* Native owner service and codec-independent radio run/retirement. Native
 * commands are polled before optional application poll. Application hooks own
 * encoded consumption and stop policy; no decoder/I2S calls in this service.
 * Native service errors request orderly retirement, then retain a failed receipt.
 * Never detach or infer cleanup from a false return. */
typedef struct {
    c3_bis_rx_session_receipt_t radio;
    esp_err_t service_rc;
} c3_native_run_receipt_t;
bool c3_native_receiver_run(const c3_bis_rx_loop_hooks_t *,void *context,
    int64_t begin_us,uint32_t run_seconds,uint32_t drain_period_ms,
    c3_bis_sdu_task_stats_t *,void (*final_consume)(void),c3_native_run_receipt_t *);
