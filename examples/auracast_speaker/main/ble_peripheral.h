#pragma once

#include "le_audio_gatt.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    void (*on_acl_connected)(uint16_t conn_handle);
    void (*on_acl_disconnected)(void);
    le_audio_gatt_cb_t gatt;
} ble_peripheral_cb_t;

int ble_peripheral_init(const ble_peripheral_cb_t *cb, uint8_t initial_volume);
void ble_peripheral_on_host_sync(void);

int ble_peripheral_start_adv(void);
void ble_peripheral_stop_adv(void);
void ble_peripheral_set_adv_resume(bool enabled);

bool ble_peripheral_is_connected(void);
int ble_peripheral_request_disconnect(void);
