#pragma once
#include "esp_ble_iso_common_api.h"
/* Type-contract validator only. ESP_OK means request shape supported, not that
 * synchronization occurred or timeout/QoS was applied by a native backend. */
esp_err_t c3_native_iso_validate_big_sync(const esp_ble_iso_big_sync_param_t *param);
