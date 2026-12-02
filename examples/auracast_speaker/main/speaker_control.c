#include "speaker_control.h"

#include <string.h>

void speaker_control_init(speaker_control_t *ctrl,
                          bool auto_scan_enabled,
                          bool auto_disconnect_enabled,
                          uint8_t max_channels,
                          int64_t now_us)
{
    if (!ctrl) {
        return;
    }
    memset(ctrl, 0, sizeof(*ctrl));
    ctrl->auto_scan_enabled = auto_scan_enabled;
    ctrl->auto_disconnect_enabled = auto_disconnect_enabled;
    ctrl->max_channels = max_channels ? max_channels : 1u;
    ctrl->idle_since_us = now_us;
}

void speaker_control_set_concurrent_acl_bis(speaker_control_t *ctrl, bool enabled)
{
    if (!ctrl) {
        return;
    }
    ctrl->concurrent_acl_bis = enabled;
}

void speaker_control_on_acl_connected(speaker_control_t *ctrl)
{
    if (!ctrl) {
        return;
    }
    ctrl->acl_connected = true;
    ctrl->idle_since_us = 0;
}

void speaker_control_on_acl_disconnected(speaker_control_t *ctrl, int64_t now_us)
{
    if (!ctrl) {
        return;
    }
    ctrl->acl_connected = false;
    ctrl->idle_since_us = now_us;
}

void speaker_control_on_bass_action(speaker_control_t *ctrl,
                                    c3_le_audio_bass_action_t action,
                                    uint8_t slot,
                                    const c3_le_audio_bass_slot_t *snapshot,
                                    int64_t now_us,
                                    bool *out_request_stop)
{
    if (out_request_stop) {
        *out_request_stop = false;
    }
    if (!ctrl || !snapshot) {
        return;
    }

    if (action == C3_LE_AUDIO_BASS_ACTION_SYNC_REQUESTED) {
        ctrl->active_slot = slot;
        ctrl->pending_broadcast_id = snapshot->broadcast_id;
        memcpy(ctrl->pending_source.address, snapshot->addr, sizeof(ctrl->pending_source.address));
        ctrl->pending_source.address_type = snapshot->addr_type;
        ctrl->pending_source.sid = snapshot->adv_sid;
        ctrl->pending_bis_sync = snapshot->bis_sync_req;
        ctrl->pending_has_bcode = snapshot->has_bcode;
        if (snapshot->has_bcode) {
            memcpy(ctrl->pending_bcode, snapshot->bcode, sizeof(ctrl->pending_bcode));
        } else {
            memset(ctrl->pending_bcode, 0, sizeof(ctrl->pending_bcode));
        }
        ctrl->waiting_bcode = false;
        ctrl->grace_deadline_us = now_us + SPEAKER_BASS_GRACE_US;
        ctrl->bass_pending = true;
        if (out_request_stop) {
            *out_request_stop = true;
        }
    } else if (action == C3_LE_AUDIO_BASS_ACTION_BCODE_UPDATED) {
        ctrl->active_slot = slot;
        ctrl->pending_has_bcode = snapshot->has_bcode;
        if (snapshot->has_bcode) {
            memcpy(ctrl->pending_bcode, snapshot->bcode, sizeof(ctrl->pending_bcode));
        }
        if (ctrl->waiting_bcode || (!ctrl->bass_session_active && snapshot->pa_sync_req != 0u)) {
            ctrl->waiting_bcode = false;
            ctrl->grace_deadline_us = now_us + SPEAKER_BASS_GRACE_US;
            ctrl->bass_pending = true;
        }
    } else if (action == C3_LE_AUDIO_BASS_ACTION_STOP_REQUESTED ||
               action == C3_LE_AUDIO_BASS_ACTION_SOURCE_REMOVED) {
        ctrl->bass_pending = false;
        ctrl->waiting_bcode = false;
        ctrl->bass_session_active = false;
        ctrl->pending_has_bcode = false;
        memset(ctrl->pending_bcode, 0, sizeof(ctrl->pending_bcode));
        ctrl->idle_since_us = now_us;
        if (out_request_stop) {
            *out_request_stop = true;
        }
    }
}

speaker_poll_action_t speaker_control_poll(speaker_control_t *ctrl,
                                           bool receiver_idle,
                                           int64_t now_us)
{
    if (!ctrl) {
        return SPEAKER_POLL_NONE;
    }
    if (ctrl->bass_pending && now_us >= ctrl->grace_deadline_us) {
        if (ctrl->acl_connected && !ctrl->concurrent_acl_bis) {
            return ctrl->auto_disconnect_enabled ? SPEAKER_POLL_DISCONNECT_ACL : SPEAKER_POLL_NONE;
        }
        if (receiver_idle) {
            ctrl->bass_pending = false;
            return SPEAKER_POLL_START_BASS_BIS;
        }
        return SPEAKER_POLL_NONE;
    }
    if (ctrl->auto_scan_enabled &&
        !ctrl->bass_pending &&
        !ctrl->waiting_bcode &&
        receiver_idle &&
        !ctrl->acl_connected &&
        ctrl->idle_since_us > 0 &&
        (now_us - ctrl->idle_since_us) >= SPEAKER_AUTO_SCAN_US) {
        return SPEAKER_POLL_START_FIRST_BIS;
    }
    return SPEAKER_POLL_NONE;
}

void speaker_control_mark_bass_started(speaker_control_t *ctrl, uint32_t bis_sync)
{
    if (!ctrl) {
        return;
    }
    ctrl->bass_session_active = true;
    ctrl->active_bis_sync = bis_sync;
}

void speaker_control_on_session_complete(speaker_control_t *ctrl,
                                         int64_t now_us,
                                         bool *out_clear_bass,
                                         uint8_t *out_slot)
{
    if (!ctrl) {
        if (out_clear_bass) {
            *out_clear_bass = false;
        }
        return;
    }
    if (out_clear_bass) {
        *out_clear_bass = ctrl->bass_session_active && !ctrl->waiting_bcode;
    }
    if (out_slot) {
        *out_slot = ctrl->active_slot;
    }
    ctrl->bass_session_active = false;
    ctrl->active_bis_sync = 0u;
    ctrl->idle_since_us = now_us;
}

void speaker_control_resolve_biginfo(speaker_control_t *ctrl,
                                     uint8_t num_bis_avail,
                                     bool encrypted,
                                     speaker_big_decision_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (!ctrl) {
        out->action = SPEAKER_BIG_REJECT;
        return;
    }
    if (encrypted && !ctrl->pending_has_bcode) {
        ctrl->waiting_bcode = true;
        out->action = SPEAKER_BIG_NEED_BCODE;
        return;
    }

    uint32_t req = ctrl->bass_session_active ? ctrl->pending_bis_sync : C3_LE_AUDIO_BASS_NO_PREF;
    uint8_t num_bis = 0u;
    uint32_t bitfield = c3_le_audio_bass_resolve_bis_bitfield(
        req, num_bis_avail, ctrl->max_channels, &num_bis);
    if (bitfield == 0u || num_bis == 0u) {
        out->action = SPEAKER_BIG_REJECT;
        return;
    }

    out->action = SPEAKER_BIG_SYNC;
    out->num_bis = num_bis;
    out->bis_bitfield = bitfield;
    out->encrypted = encrypted;
    if (encrypted) {
        memcpy(out->bcode, ctrl->pending_bcode, sizeof(out->bcode));
    }
}
