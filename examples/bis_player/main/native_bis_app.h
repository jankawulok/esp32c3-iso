#pragma once
#include "esp_ble_iso_common_api.h"
/* Example-side storage only. All ISO types/operations use the official header.
 * One owner task initializes and services callbacks. Address-stable for the
 * entire application lifetime; payloads are borrowed during recv only. */
typedef struct {
    esp_ble_iso_chan_io_qos_t rx;
    esp_ble_iso_chan_qos_t qos;
    esp_ble_iso_chan_ops_t ops;
    esp_ble_iso_chan_t channel,second_channel;
    esp_ble_iso_init_info_t info;
    esp_ble_iso_big_t *big;
    unsigned valid,missing,errors,connections,disconnections;
    esp_err_t path_error;
} native_bis_app_t;
esp_err_t native_bis_app_init(native_bis_app_t *application);
