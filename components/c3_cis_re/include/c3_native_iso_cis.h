#pragma once
#include "esp_ble_iso_common_api.h"
#include <stdbool.h>
#include <stdint.h>

#define C3_NATIVE_ISO_CIS_MAX_CHANS 2u
#define C3_NATIVE_ISO_TX_RING_CAP 4u
#define C3_NATIVE_ISO_MAX_TX_SDU 251u

typedef struct {
    uint32_t latency_us;
    uint32_t flush_timeout;
    uint32_t sdu_interval_us;
    uint16_t max_pdu;
    uint16_t max_sdu;
    uint8_t phy;
    uint8_t bn;
} c3_native_iso_cis_dir_params_t;

typedef struct {
    uint8_t cig_id;
    uint8_t cis_id;
    uint8_t max_subevent;
    uint16_t iso_interval;
    uint32_t cig_sync_delay_us;
    uint32_t cis_sync_delay_us;
    uint32_t subinterval_us;
    c3_native_iso_cis_dir_params_t c_to_p;
    c3_native_iso_cis_dir_params_t p_to_c;
} c3_native_iso_cis_params_t;

typedef struct {
    uint32_t ts_us;
    uint16_t seq_num;
    uint16_t length;
    bool has_ts;
    uint8_t data[C3_NATIVE_ISO_MAX_TX_SDU];
} c3_native_iso_tx_sdu_t;

typedef void (*c3_native_iso_cis_disc_cb_t)(esp_ble_iso_chan_t *chan,
                                            uint16_t acl_handle,
                                            uint8_t reason,
                                            void *ctx);

bool c3_native_iso_cis_owns(const esp_ble_iso_chan_t *chan);

esp_err_t c3_native_iso_cis_get_info(const esp_ble_iso_chan_t *chan,
                                     esp_ble_iso_info_t *out);

esp_err_t c3_native_iso_cis_setup_data_path(const esp_ble_iso_chan_t *chan,
                                            uint8_t dir,
                                            const esp_ble_iso_chan_path_t *path);

esp_err_t c3_native_iso_cis_remove_data_path(const esp_ble_iso_chan_t *chan,
                                             uint8_t dir);

void c3_native_iso_cis_set_disconnect_hook(c3_native_iso_cis_disc_cb_t cb, void *ctx);

esp_err_t c3_native_iso_cis_incoming_req(uint16_t acl_handle,
                                         const c3_native_iso_cis_params_t *params,
                                         esp_ble_iso_chan_t **out_chan);

esp_err_t c3_native_iso_cis_established(esp_ble_iso_chan_t *chan);

esp_err_t c3_native_iso_cis_deliver_rx(esp_ble_iso_chan_t *chan,
                                       uint16_t seq_num,
                                       uint32_t ts_us,
                                       bool valid,
                                       bool ts_valid,
                                       const uint8_t *data,
                                       uint16_t len);

bool c3_native_iso_cis_tx_pop(esp_ble_iso_chan_t *chan,
                              c3_native_iso_tx_sdu_t *out);

esp_err_t c3_native_iso_cis_tx_complete(esp_ble_iso_chan_t *chan,
                                        uint16_t seq_num,
                                        uint32_t anchor_ts_us,
                                        uint32_t offset_us);

void c3_native_iso_cis_remote_disconnect(esp_ble_iso_chan_t *chan, uint8_t reason);

void c3_native_iso_cis_reset_all(void);
