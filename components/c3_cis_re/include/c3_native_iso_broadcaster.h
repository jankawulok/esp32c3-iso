#pragma once

#include "c3_native_iso_cis.h"
#include <stdbool.h>
#include <stdint.h>

#define C3_NATIVE_ISO_MAX_EXT_ADV 4u
#define C3_NATIVE_ISO_BIG_TX_MAX_BIS 2u

bool c3_native_iso_broadcaster_owns_big(const esp_ble_iso_big_t *big);

bool c3_native_iso_broadcaster_owns_chan(const esp_ble_iso_chan_t *chan);

esp_err_t c3_native_iso_broadcaster_terminate(esp_ble_iso_big_t *big);

esp_err_t c3_native_iso_broadcaster_get_info(const esp_ble_iso_chan_t *chan,
                                             esp_ble_iso_info_t *out);

esp_err_t c3_native_iso_broadcaster_setup_data_path(const esp_ble_iso_chan_t *chan,
                                                    uint8_t dir,
                                                    const esp_ble_iso_chan_path_t *path);

esp_err_t c3_native_iso_broadcaster_remove_data_path(const esp_ble_iso_chan_t *chan,
                                                     uint8_t dir);

esp_err_t c3_native_iso_broadcaster_send(esp_ble_iso_chan_t *chan,
                                         const uint8_t *sdu,
                                         uint16_t sdu_len,
                                         uint16_t seq_num,
                                         bool has_ts,
                                         uint32_t ts_us);

esp_err_t c3_native_iso_broadcaster_get_tx_sync(esp_ble_iso_chan_t *chan,
                                                esp_ble_iso_tx_info_t *info);

bool c3_native_iso_broadcaster_tx_pop(esp_ble_iso_chan_t *chan,
                                      c3_native_iso_tx_sdu_t *out);

esp_err_t c3_native_iso_broadcaster_tx_complete(esp_ble_iso_chan_t *chan,
                                                uint16_t seq_num,
                                                uint32_t anchor_ts_us,
                                                uint32_t offset_us);

bool c3_native_iso_broadcaster_get_security(bool *encrypted,
                                            uint8_t bcode[ESP_BLE_ISO_BROADCAST_CODE_SIZE]);

typedef struct {
    esp_err_t (*on_big_create)(uint8_t adv_handle,
                               const esp_ble_iso_big_create_param_t *param,
                               esp_ble_iso_chan_t *const *chans,
                               uint8_t num_bis);
    void (*on_big_terminate)(void);
    void (*on_sdu_queued)(uint8_t bis_idx);
} c3_native_iso_broadcaster_rf_ops_t;

void c3_native_iso_broadcaster_set_rf_ops(const c3_native_iso_broadcaster_rf_ops_t *ops);

void c3_native_iso_broadcaster_reset_all(void);
