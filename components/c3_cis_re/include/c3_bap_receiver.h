#pragma once
#include "c3_bap_stream_binding.h"
#include "c3_native_receiver_discovery.h"
/* Experimental source-level BAP frontend, one fixed singleton for the existing
 * native controller/owner. Normal persistent owner task only; no heap/ISR work.
 * Not official opaque BAP sink entry points. C3_CIS_RE_BAP_RX_CONTRACT required.
 * Prepare each session before discovery; init_info.gap_cb forwards to gap().
 * stream_config.acquire may point directly to acquire(); its context is ignored.
 * After native disconnect/detach, complete(clean) retires the binding. Failed
 * receipts retain all storage. Never migrate tasks or force reset on failure. */
/* BAP masks:2=BIS1,4=BIS2,6=both; channels must match. Timeout uses public
 * BIG sync units (10ms), includes cold startup and governs source supervision;
 * it does not alter ISO SDU delivery deadlines or presentation delay. */
bool c3_bap_receiver_prepare(uint8_t channels,uint32_t bap_mask,uint16_t sync_timeout);
void c3_bap_receiver_gap(esp_ble_iso_gap_app_event_t *);
esp_ble_iso_chan_t *c3_bap_receiver_channel(unsigned);
esp_err_t c3_bap_receiver_error(void);
bool c3_bap_receiver_complete(bool clean);
esp_err_t c3_bap_receiver_acquire(const c3_native_acquire_t *,c3_biginfo_t *,
    c3_bis_plan_t *,c3_bis_rx_candidate_t *,c3_native_acquire_result_t *,void *);
