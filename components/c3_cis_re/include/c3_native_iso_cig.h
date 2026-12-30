#pragma once

#include "c3_native_iso_cis.h"
#include <stdbool.h>
#include <stdint.h>

#define C3_NATIVE_ISO_CIG_MAX_CIS 2u

bool c3_native_iso_cig_owns(const esp_ble_iso_chan_t *chan);

esp_err_t c3_native_iso_cig_get_info(const esp_ble_iso_chan_t *chan,
                                     esp_ble_iso_info_t *out);

esp_err_t c3_native_iso_cig_setup_data_path(const esp_ble_iso_chan_t *chan,
                                            uint8_t dir,
                                            const esp_ble_iso_chan_path_t *path);

esp_err_t c3_native_iso_cig_remove_data_path(const esp_ble_iso_chan_t *chan,
                                             uint8_t dir);

esp_err_t c3_native_iso_cig_disconnect(esp_ble_iso_chan_t *chan);

esp_err_t c3_native_iso_cig_send(esp_ble_iso_chan_t *chan,
                                 const uint8_t *sdu,
                                 uint16_t sdu_len,
                                 uint16_t seq_num,
                                 bool has_ts,
                                 uint32_t ts_us);

esp_err_t c3_native_iso_cig_get_tx_sync(esp_ble_iso_chan_t *chan,
                                        esp_ble_iso_tx_info_t *info);

esp_err_t c3_native_iso_cig_established(esp_ble_iso_chan_t *chan);

esp_err_t c3_native_iso_cig_deliver_rx(esp_ble_iso_chan_t *chan,
                                       uint16_t seq_num,
                                       uint32_t ts_us,
                                       bool valid,
                                       bool ts_valid,
                                       const uint8_t *data,
                                       uint16_t len);

bool c3_native_iso_cig_tx_pop(esp_ble_iso_chan_t *chan,
                              c3_native_iso_tx_sdu_t *out);

esp_err_t c3_native_iso_cig_tx_complete(esp_ble_iso_chan_t *chan,
                                        uint16_t seq_num,
                                        uint32_t anchor_ts_us,
                                        uint32_t offset_us);

void c3_native_iso_cig_remote_disconnect(esp_ble_iso_chan_t *chan,
                                         uint8_t reason);

typedef struct {
    esp_err_t (*on_cis_connect)(esp_ble_iso_chan_t *const *chans,
                                const uint16_t *acl_handles,
                                size_t count);
    void (*on_cis_disconnect)(esp_ble_iso_chan_t *chan);
    void (*on_sdu_queued)(esp_ble_iso_chan_t *chan);
} c3_native_iso_cig_rf_ops_t;

void c3_native_iso_cig_set_rf_ops(const c3_native_iso_cig_rf_ops_t *ops);

void c3_native_iso_cig_reset_all(void);
