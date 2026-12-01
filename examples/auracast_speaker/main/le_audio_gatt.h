#pragma once

#include "le_audio_gatt_core.h"
#include "host/ble_gap.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    void (*on_bass_action)(le_audio_bass_action_t action,
                           const le_audio_bass_state_t *snapshot);
    void (*on_vcs_changed)(uint8_t volume, bool muted);
} le_audio_gatt_cb_t;

int le_audio_gatt_init(const le_audio_gatt_cb_t *cb, uint8_t initial_volume);

void le_audio_gatt_on_connect(uint16_t conn_handle);
void le_audio_gatt_on_disconnect(uint16_t conn_handle);
void le_audio_gatt_on_subscribe(const struct ble_gap_event *event);

void le_audio_gatt_set_bass_state(uint8_t pa_sync_state,
                                  uint8_t big_enc_state,
                                  uint32_t bis_sync_state);
void le_audio_gatt_get_bass_snapshot(le_audio_bass_state_t *out);
void le_audio_gatt_get_volume(uint8_t *out_volume, bool *out_muted);
