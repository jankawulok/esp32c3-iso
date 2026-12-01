#pragma once

#include "c3_le_audio_gatt_core.h"
#include "host/ble_gap.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    void (*on_bass_action)(c3_le_audio_bass_action_t action,
                           uint8_t slot,
                           const c3_le_audio_bass_slot_t *snapshot);
    void (*on_vcs_changed)(uint8_t volume, bool muted);
} c3_le_audio_gatt_cb_t;

int c3_le_audio_gatt_init(const c3_le_audio_gatt_cb_t *cb,
                          uint8_t initial_volume,
                          bool initial_muted);

void c3_le_audio_gatt_on_connect(uint16_t conn_handle);
void c3_le_audio_gatt_on_disconnect(uint16_t conn_handle);
void c3_le_audio_gatt_on_subscribe(const struct ble_gap_event *event);

void c3_le_audio_gatt_set_bass_state(uint8_t slot,
                                     uint8_t pa_sync_state,
                                     uint8_t big_enc_state,
                                     uint32_t bis_sync_state);
void c3_le_audio_gatt_set_bass_bad_code(uint8_t slot, const uint8_t bad_code[16]);
bool c3_le_audio_gatt_get_bass_slot(uint8_t slot, c3_le_audio_bass_slot_t *out);
void c3_le_audio_gatt_get_volume(uint8_t *out_volume, bool *out_muted);
