#pragma once

#include "c3_le_audio_gatt.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const char *device_name;
    uint8_t initial_volume;
    bool initial_muted;
    void (*on_acl_connected)(uint16_t conn_handle);
    void (*on_acl_disconnected)(void);
    c3_le_audio_gatt_cb_t gatt;
} c3_le_audio_peripheral_config_t;

int c3_le_audio_peripheral_init(const c3_le_audio_peripheral_config_t *config);
void c3_le_audio_peripheral_on_host_sync(void);

int c3_le_audio_peripheral_start_adv(void);
void c3_le_audio_peripheral_stop_adv(void);
void c3_le_audio_peripheral_set_adv_resume(bool enabled);

bool c3_le_audio_peripheral_is_connected(void);
int c3_le_audio_peripheral_request_disconnect(void);
