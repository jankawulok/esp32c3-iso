#pragma once

#include "c3_broadcast_select.h"
#include "c3_le_audio_gatt_core.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SPEAKER_POLL_NONE = 0,
    SPEAKER_POLL_DISCONNECT_ACL,
    SPEAKER_POLL_START_BASS_BIS,
    SPEAKER_POLL_START_FIRST_BIS,
} speaker_poll_action_t;

typedef enum {
    SPEAKER_BIG_REJECT = 0,
    SPEAKER_BIG_NEED_BCODE,
    SPEAKER_BIG_SYNC,
} speaker_big_action_t;

typedef struct {
    speaker_big_action_t action;
    uint8_t num_bis;
    uint32_t bis_bitfield;
    bool encrypted;
    uint8_t bcode[16];
} speaker_big_decision_t;

typedef struct {
    bool auto_scan_enabled;
    bool auto_disconnect_enabled;
    bool concurrent_acl_bis;
    uint8_t max_channels;
    bool acl_connected;
    bool waiting_bcode;
    bool bass_pending;
    bool bass_session_active;
    uint8_t active_slot;
    uint32_t pending_broadcast_id;
    c3_broadcast_source_t pending_source;
    uint32_t pending_bis_sync;
    bool pending_has_bcode;
    uint8_t pending_bcode[16];
    uint32_t active_bis_sync;
    int64_t grace_deadline_us;
    int64_t idle_since_us;
} speaker_control_t;

#define SPEAKER_BASS_GRACE_US   (300000LL)
#define SPEAKER_AUTO_SCAN_US    (8000000LL)

void speaker_control_init(speaker_control_t *ctrl,
                          bool auto_scan_enabled,
                          bool auto_disconnect_enabled,
                          uint8_t max_channels,
                          int64_t now_us);
void speaker_control_set_concurrent_acl_bis(speaker_control_t *ctrl, bool enabled);
void speaker_control_on_acl_connected(speaker_control_t *ctrl);
void speaker_control_on_acl_disconnected(speaker_control_t *ctrl, int64_t now_us);
void speaker_control_on_bass_action(speaker_control_t *ctrl,
                                    c3_le_audio_bass_action_t action,
                                    uint8_t slot,
                                    const c3_le_audio_bass_slot_t *snapshot,
                                    int64_t now_us,
                                    bool *out_request_stop);
speaker_poll_action_t speaker_control_poll(speaker_control_t *ctrl,
                                           bool receiver_idle,
                                           int64_t now_us);
void speaker_control_mark_bass_started(speaker_control_t *ctrl, uint32_t bis_sync);
void speaker_control_on_session_complete(speaker_control_t *ctrl,
                                         int64_t now_us,
                                         bool *out_clear_bass,
                                         uint8_t *out_slot);
void speaker_control_resolve_biginfo(speaker_control_t *ctrl,
                                     uint8_t num_bis_avail,
                                     bool encrypted,
                                     speaker_big_decision_t *out);
