/* Source-level subset of the pinned ESP-IDF BAP Scan Delegator API. */
#include "c3_bap_scan_delegator_bridge.h"
#include "c3_le_audio_gatt_core.h"
#include "esp_ble_audio_bap_api.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static esp_ble_audio_bap_scan_delegator_cb_t s_delegator_cb;
static bool s_registered = false;
static c3_le_audio_bass_t s_bass;
static struct bt_bap_bass_subgroup s_subgroups[C3_LE_AUDIO_BASS_MAX_SLOTS];
static uint8_t s_subgroup_meta[C3_LE_AUDIO_BASS_MAX_SLOTS][C3_LE_AUDIO_BASS_MAX_META];

static bool in_task_ctx(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() != NULL;
}

static int find_slot(uint8_t src_id)
{
    for (unsigned i = 0u; i < C3_LE_AUDIO_BASS_MAX_SLOTS; ++i) {
        if (s_bass.slots[i].occupied && s_bass.slots[i].src_id == src_id) {
            return (int)i;
        }
    }
    return -1;
}

static void build_recv_state(uint8_t slot, esp_ble_audio_bap_scan_delegator_recv_state_t *out)
{
    const c3_le_audio_bass_slot_t *s = &s_bass.slots[slot];
    memset(out, 0, sizeof(*out));
    out->src_id = s->src_id;
    out->addr.type = s->addr_type;
    memcpy(out->addr.a.val, s->addr, 6u);
    out->adv_sid = s->adv_sid;
    out->pa_sync_state = (enum bt_bap_pa_state)s->pa_sync_state;
    out->encrypt_state = (enum bt_bap_big_enc_state)s->big_enc_state;
    out->broadcast_id = s->broadcast_id;
    memcpy(out->bad_code, s->bad_code, sizeof(out->bad_code));

    uint8_t sg_count = s->num_subgroups ? 1u : 0u;
    out->num_subgroups = sg_count;
    if (sg_count > 0u) {
        s_subgroups[slot].bis_sync = s->bis_sync_state;
        s_subgroups[slot].metadata_len = s->metadata_len;
        if (s->metadata_len > 0u) {
            memcpy(s_subgroup_meta[slot], s->metadata, s->metadata_len);
            s_subgroups[slot].metadata = s_subgroup_meta[slot];
        } else {
            s_subgroups[slot].metadata = NULL;
        }
        out->subgroups = &s_subgroups[slot];
    } else {
        out->subgroups = NULL;
    }
}

static void notify_recv_state(uint8_t slot)
{
    if (!s_registered || slot >= C3_LE_AUDIO_BASS_MAX_SLOTS) {
        return;
    }
    if (s_delegator_cb.recv_state_updated) {
        esp_ble_audio_bap_scan_delegator_recv_state_t st;
        build_recv_state(slot, &st);
        s_delegator_cb.recv_state_updated(NULL, &st);
    }
}

esp_err_t esp_ble_audio_bap_scan_delegator_register(esp_ble_audio_bap_scan_delegator_cb_t *cb)
{
    if (!cb) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    c3_le_audio_bass_init(&s_bass);
    s_delegator_cb = *cb;
    s_registered = true;
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_scan_delegator_unregister(void)
{
    if (!in_task_ctx() || !s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    s_registered = false;
    memset(&s_delegator_cb, 0, sizeof(s_delegator_cb));
    c3_le_audio_bass_init(&s_bass);
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_scan_delegator_set_pa_state(uint8_t src_id,
                                                        esp_ble_audio_bap_pa_state_t pa_state)
{
    if (!in_task_ctx() || !s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    int slot = find_slot(src_id);
    if (slot < 0) {
        return ESP_ERR_NOT_FOUND;
    }
    if ((uint8_t)pa_state > C3_LE_AUDIO_BASS_PA_NO_PAST) {
        return ESP_ERR_INVALID_ARG;
    }
    s_bass.slots[slot].pa_sync_state = (uint8_t)pa_state;
    notify_recv_state((uint8_t)slot);
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_scan_delegator_set_bis_sync_state(
    uint8_t src_id,
    uint32_t bis_synced[CONFIG_BT_BAP_BASS_MAX_SUBGROUPS])
{
    if (!bis_synced) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    int slot = find_slot(src_id);
    if (slot < 0) {
        return ESP_ERR_NOT_FOUND;
    }
    s_bass.slots[slot].bis_sync_state = bis_synced[0];
    notify_recv_state((uint8_t)slot);
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_scan_delegator_add_src(
    const esp_ble_audio_bap_scan_delegator_add_src_param_t *param,
    uint8_t *src_id)
{
    if (!param || !src_id || (param->num_subgroups > 0u && !param->subgroups)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    if (param->addr.type > 1u || param->sid > 0x0Fu ||
        param->num_subgroups > CONFIG_BT_BAP_BASS_MAX_SUBGROUPS) {
        return ESP_ERR_INVALID_ARG;
    }

    int slot = -1;
    for (unsigned i = 0u; i < C3_LE_AUDIO_BASS_MAX_SLOTS; ++i) {
        if (!s_bass.slots[i].occupied) {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0) {
        return ESP_ERR_NO_MEM;
    }

    c3_le_audio_bass_slot_t *s = &s_bass.slots[slot];
    memset(s, 0, sizeof(*s));
    s->occupied = true;
    s->src_id = (uint8_t)(slot + 1);
    s->addr_type = param->addr.type;
    memcpy(s->addr, param->addr.a.val, 6u);
    s->adv_sid = param->sid;
    s->pa_sync_state = (uint8_t)param->pa_state;
    s->big_enc_state = (uint8_t)param->encrypt_state;
    s->broadcast_id = param->broadcast_id;
    s->num_subgroups = param->num_subgroups;
    if (param->num_subgroups > 0u) {
        const struct bt_bap_bass_subgroup *sg = &param->subgroups[0];
        if (sg->metadata_len > C3_LE_AUDIO_BASS_MAX_META || (sg->metadata_len > 0u && !sg->metadata)) {
            memset(s, 0, sizeof(*s));
            return ESP_ERR_INVALID_ARG;
        }
        s->bis_sync_req = sg->bis_sync;
        s->bis_sync_state = sg->bis_sync;
        s->metadata_len = sg->metadata_len;
        if (sg->metadata_len > 0u) {
            memcpy(s->metadata, sg->metadata, sg->metadata_len);
        }
    }
    *src_id = s->src_id;
    notify_recv_state((uint8_t)slot);
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_scan_delegator_mod_src(
    const esp_ble_audio_bap_scan_delegator_mod_src_param_t *param)
{
    if (!param || (param->num_subgroups > 0u && !param->subgroups)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    if (param->num_subgroups > CONFIG_BT_BAP_BASS_MAX_SUBGROUPS) {
        return ESP_ERR_INVALID_ARG;
    }
    int slot = find_slot(param->src_id);
    if (slot < 0) {
        return ESP_ERR_NOT_FOUND;
    }

    c3_le_audio_bass_slot_t *s = &s_bass.slots[slot];
    if (param->num_subgroups > 0u) {
        const struct bt_bap_bass_subgroup *sg = &param->subgroups[0];
        if (sg->metadata_len > C3_LE_AUDIO_BASS_MAX_META || (sg->metadata_len > 0u && !sg->metadata)) {
            return ESP_ERR_INVALID_ARG;
        }
        s->bis_sync_state = sg->bis_sync;
        if (sg->metadata_len > 0u) {
            s->metadata_len = sg->metadata_len;
            memcpy(s->metadata, sg->metadata, sg->metadata_len);
        }
    }
    s->big_enc_state = (uint8_t)param->encrypt_state;
    s->broadcast_id = param->broadcast_id;
    s->num_subgroups = param->num_subgroups;
    notify_recv_state((uint8_t)slot);
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_scan_delegator_rem_src(uint8_t src_id)
{
    if (!in_task_ctx() || !s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    int slot = find_slot(src_id);
    if (slot < 0) {
        return ESP_ERR_NOT_FOUND;
    }
    esp_ble_audio_bap_scan_delegator_recv_state_t cleared;
    build_recv_state((uint8_t)slot, &cleared);
    memset(&s_bass.slots[slot], 0, sizeof(s_bass.slots[slot]));
    if (s_delegator_cb.recv_state_updated) {
        cleared.pa_sync_state = BT_BAP_PA_STATE_NOT_SYNCED;
        cleared.broadcast_id = 0u;
        cleared.num_subgroups = 0u;
        cleared.subgroups = NULL;
        s_delegator_cb.recv_state_updated(NULL, &cleared);
    }
    return ESP_OK;
}

uint8_t c3_bap_scan_delegator_feed_cp(const uint8_t *data, size_t len)
{
    if (!s_registered || !data || len < 1u) {
        return C3_LE_AUDIO_ATT_ERR_INVALID_LEN;
    }
    uint8_t op = data[0];
    c3_le_audio_bass_t saved_bass = s_bass;
    c3_le_audio_bass_action_t action = C3_LE_AUDIO_BASS_ACTION_NONE;
    uint8_t slot = 0u;
    uint8_t rc = c3_le_audio_bass_handle_cp(&s_bass, data, len, &action, &slot);
    if (rc != 0u) {
        return rc;
    }

    if (op == 0x00u || op == 0x01u) {
        if (s_delegator_cb.scanning_state) {
            s_delegator_cb.scanning_state(NULL, s_bass.scanning_remote);
        }
        return 0u;
    }

    esp_ble_audio_bap_scan_delegator_recv_state_t st;
    if (op == 0x05u) {
        /* Build cleared receive state matching local rem_src() semantics. */
        memset(&st, 0, sizeof(st));
        st.src_id = saved_bass.slots[slot].src_id;
        st.addr.type = saved_bass.slots[slot].addr_type;
        memcpy(st.addr.a.val, saved_bass.slots[slot].addr, 6u);
        st.adv_sid = saved_bass.slots[slot].adv_sid;
        st.pa_sync_state = BT_BAP_PA_STATE_NOT_SYNCED;
        st.encrypt_state = (enum bt_bap_big_enc_state)saved_bass.slots[slot].big_enc_state;
        st.broadcast_id = 0u;
        st.num_subgroups = 0u;
        st.subgroups = NULL;
    } else {
        build_recv_state(slot, &st);
    }

    if (op == 0x02u && s_delegator_cb.add_source) {
        if (s_delegator_cb.add_source(NULL, &st) != 0) {
            s_bass = saved_bass;
            return C3_LE_AUDIO_BASS_ERR_BAD_OPCODE;
        }
    } else if (op == 0x03u && s_delegator_cb.modify_source) {
        if (s_delegator_cb.modify_source(NULL, &st) != 0) {
            s_bass = saved_bass;
            return C3_LE_AUDIO_BASS_ERR_BAD_OPCODE;
        }
    } else if (op == 0x04u && s_delegator_cb.broadcast_code) {
        s_delegator_cb.broadcast_code(NULL, &st, s_bass.slots[slot].bcode);
    } else if (op == 0x05u && s_delegator_cb.remove_source) {
        if (s_delegator_cb.remove_source(NULL, saved_bass.slots[slot].src_id) != 0) {
            s_bass = saved_bass;
            return C3_LE_AUDIO_BASS_ERR_BAD_OPCODE;
        }
    }

    if (action == C3_LE_AUDIO_BASS_ACTION_SYNC_REQUESTED) {
        if (s_delegator_cb.pa_sync_req && s_bass.slots[slot].pa_sync_req != 0u) {
            (void)s_delegator_cb.pa_sync_req(NULL, &st, s_bass.slots[slot].pa_sync_req == 1u, 0u);
        }
        if (s_delegator_cb.bis_sync_req) {
            uint32_t req[CONFIG_BT_BAP_BASS_MAX_SUBGROUPS] = {0};
            req[0] = s_bass.slots[slot].bis_sync_req;
            (void)s_delegator_cb.bis_sync_req(NULL, &st, req);
        }
    } else if (action == C3_LE_AUDIO_BASS_ACTION_STOP_REQUESTED && s_delegator_cb.pa_sync_term_req) {
        (void)s_delegator_cb.pa_sync_term_req(NULL, &st);
    }

    if (s_delegator_cb.recv_state_updated) {
        s_delegator_cb.recv_state_updated(NULL, &st);
    }
    return 0u;
}

size_t c3_bap_scan_delegator_encode_slot(uint8_t slot, uint8_t *out, size_t cap)
{
    return c3_le_audio_bass_encode_recv_state(&s_bass, slot, out, cap);
}
