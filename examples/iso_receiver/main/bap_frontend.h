#pragma once
#include "c3_bap_stream_binding.h"
#include "c3_native_receiver_discovery.h"
/* Experimental example frontend; all calls on the persistent receiver owner. */
bool example_bap_prepare(void);
void example_bap_gap(esp_ble_iso_gap_app_event_t *);
esp_ble_iso_chan_t *example_bap_channel(unsigned);
esp_err_t example_bap_error(void);
bool example_bap_complete(bool clean);
esp_err_t example_bap_acquire(const c3_native_acquire_t *,c3_biginfo_t *,
    c3_bis_plan_t *,c3_bis_rx_candidate_t *,c3_native_acquire_result_t *,void *);
