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
