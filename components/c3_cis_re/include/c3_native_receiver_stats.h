#pragma once
#include "esp_ble_iso_common_api.h"
/* Optional component extension, not an Espressif API. Normal receiver owner
 * task only, including recv/disconnected callbacks. Fixed counters reset on
 * successful attachment; query after transport configure through disconnect,
 * before detach. Counts wrap modulo2^32. No controller reads or allocation.
 * Valid/lost/recovered count sequence-admitted SDUs after connection, including
 * while the output path is disabled; these are not RF packet/CRC counters.
 * Callback counters/last_info cover actual recv delivery only. */
typedef struct {
    uint32_t valid_sdus,lost_sdus,recovered_sdus,sequence_rejections;
    uint32_t callback_sdus,callback_bytes;
    esp_ble_iso_recv_info_t last_info;
    bool have_info;
} c3_native_receiver_rx_stats_t;
/* Output unchanged on error; foreign task/ISR or unconfigured/detached channel
 * is rejected. To log elsewhere, publish a fixed snapshot from the owner. */
esp_err_t c3_native_receiver_get_rx_stats(const esp_ble_iso_chan_t *,
    c3_native_receiver_rx_stats_t *);
