#pragma once
#include "c3_bis_receiver.h"
#include "esp_err.h"
bool c3_native_iso_probe_test(void);
/* Call only after successful application attachment; diagnostics only. */
bool c3_native_iso_probe_begin(void);
void c3_native_iso_probe_frame(const c3_bis_receiver_frame_t *frame);
bool c3_native_iso_probe_end(esp_err_t detach_receipt);

/* Diagnostic checks after successful application transport operations. */
bool c3_native_iso_probe_configure(const c3_biginfo_t *info);
void c3_native_iso_probe_lifecycle(const c3_bis_receiver_status_t *status);

bool c3_native_iso_probe_request(uint16_t handle);
bool c3_native_iso_probe_announcement(uint16_t handle,const c3_biginfo_t *info);

bool c3_native_iso_probe_terminate(void);

void c3_native_iso_probe_poll(void);

#include "c3_bis_rx_candidate.h"
bool c3_native_iso_probe_candidate(const c3_bis_rx_candidate_t *candidate);

#include "c3_native_receiver.h"
/* Diagnostic callbacks only. Application owns and initializes final storage.
 * Select it while IDLE after self-tests; borrowed until diagnostics end. */
bool c3_native_iso_probe_callbacks(esp_ble_iso_init_info_t *info,
    esp_ble_iso_chan_ops_t *ops);
bool c3_native_iso_probe_observe_application(c3_native_receiver_application_t *application);

/* Observe successful application sync and component-call receipts only. */
void c3_native_iso_probe_sync_received(esp_ble_iso_big_t *big);
void c3_native_iso_probe_result(esp_err_t receipt);
