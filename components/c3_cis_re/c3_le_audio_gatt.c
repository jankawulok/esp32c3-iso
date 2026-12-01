#include "c3_le_audio_gatt.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "host/ble_att.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_mbuf.h"
#include "host/ble_uuid.h"
#include <string.h>

static const char *TAG = "c3_le_audio_gatt";

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static c3_le_audio_gatt_cb_t s_cb;
static c3_le_audio_vcs_state_t s_vcs;
static c3_le_audio_bass_t s_bass;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;

static uint16_t s_vcs_state_handle;
static uint16_t s_vcs_flags_handle;
static uint16_t s_bass_recv_handles[C3_LE_AUDIO_BASS_MAX_SLOTS];
static bool s_vcs_notify;
static bool s_vcs_flags_notify;
static bool s_bass_notify[C3_LE_AUDIO_BASS_MAX_SLOTS];

static int append_bytes(struct os_mbuf *om, const void *buf, size_t len)
{
    if (!len) {
        return 0;
    }
    return os_mbuf_append(om, buf, (uint16_t)len) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int read_mbuf(struct os_mbuf *om, uint8_t *out, size_t cap, size_t *out_len)
{
    uint16_t len = OS_MBUF_PKTLEN(om);
    if (len > cap) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    uint16_t copied = 0u;
    if (len > 0u && ble_hs_mbuf_to_flat(om, out, (uint16_t)cap, &copied) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    *out_len = copied;
    return 0;
}

static void notify_handle(uint16_t conn_handle, uint16_t val_handle, const uint8_t *data, size_t len)
{
    if (conn_handle == BLE_HS_CONN_HANDLE_NONE || val_handle == 0u) {
        return;
    }
    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, (uint16_t)len);
    if (!om) {
        return;
    }
    int rc = ble_gatts_notify_custom(conn_handle, val_handle, om);
    if (rc != 0) {
        ESP_LOGW(TAG, "notify handle=%u rc=%d", (unsigned)val_handle, rc);
    }
}

static int dis_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                         struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_READ_NOT_PERMITTED;
    }
    const char *str = "";
    switch (ble_uuid_u16(ctxt->chr->uuid)) {
    case C3_LE_AUDIO_UUID_MFR_NAME:
        str = "Espressif";
        break;
    case C3_LE_AUDIO_UUID_MODEL_NUM:
        str = "ESP32-C3 Auracast";
        break;
    case C3_LE_AUDIO_UUID_FW_REV:
        str = "c3_cis_re";
        break;
    default:
        return BLE_ATT_ERR_ATTR_NOT_FOUND;
    }
    return append_bytes(ctxt->om, str, strlen(str));
}

static int pacs_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                          struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_READ_NOT_PERMITTED;
    }
    uint16_t uuid16 = ble_uuid_u16(ctxt->chr->uuid);
    size_t len = 0u;
    const uint8_t *ptr = NULL;
    if (uuid16 == C3_LE_AUDIO_UUID_PACS_SNK) {
        ptr = c3_le_audio_pacs_sink_pac(&len);
    } else if (uuid16 == C3_LE_AUDIO_UUID_PACS_SNK_LOC) {
        ptr = c3_le_audio_pacs_sink_locations(&len);
    } else if (uuid16 == C3_LE_AUDIO_UUID_PACS_AVAIL_CTX ||
               uuid16 == C3_LE_AUDIO_UUID_PACS_SUPP_CTX) {
        ptr = c3_le_audio_pacs_contexts(&len);
    } else {
        return BLE_ATT_ERR_ATTR_NOT_FOUND;
    }
    return append_bytes(ctxt->om, ptr, len);
}

static int tmas_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                          struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_READ_NOT_PERMITTED;
    }
    size_t len = 0u;
    const uint8_t *ptr = c3_le_audio_tmas_role_bytes(&len);
    return append_bytes(ctxt->om, ptr, len);
}

static int vcs_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                         struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;
    uint16_t uuid16 = ble_uuid_u16(ctxt->chr->uuid);

    if (uuid16 == C3_LE_AUDIO_UUID_VCS_STATE) {
        if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
            return BLE_ATT_ERR_READ_NOT_PERMITTED;
        }
        uint8_t state[3];
        portENTER_CRITICAL(&s_lock);
        c3_le_audio_vcs_encode_state(&s_vcs, state);
        portEXIT_CRITICAL(&s_lock);
        return append_bytes(ctxt->om, state, sizeof(state));
    }

    if (uuid16 == C3_LE_AUDIO_UUID_VCS_FLAGS) {
        if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
            return BLE_ATT_ERR_READ_NOT_PERMITTED;
        }
        uint8_t flags;
        portENTER_CRITICAL(&s_lock);
        flags = s_vcs.flags;
        portEXIT_CRITICAL(&s_lock);
        return append_bytes(ctxt->om, &flags, sizeof(flags));
    }

    if (uuid16 == C3_LE_AUDIO_UUID_VCS_CONTROL) {
        if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
            return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
        }
        uint8_t buf[8];
        size_t len = 0u;
        int rc = read_mbuf(ctxt->om, buf, sizeof(buf), &len);
        if (rc != 0) {
            return rc;
        }
        bool changed = false;
        uint8_t state[3] = {0};
        uint16_t ch = BLE_HS_CONN_HANDLE_NONE;
        bool do_notify = false;
        uint8_t vol = 0u;
        bool muted = false;

        portENTER_CRITICAL(&s_lock);
        uint8_t att_rc = c3_le_audio_vcs_handle_cp(&s_vcs, buf, len, &changed);
        if (att_rc == 0u && changed) {
            c3_le_audio_vcs_encode_state(&s_vcs, state);
            ch = s_conn_handle;
            do_notify = s_vcs_notify;
            vol = s_vcs.volume;
            muted = (s_vcs.mute != 0u);
        }
        portEXIT_CRITICAL(&s_lock);

        if (att_rc != 0u) {
            return att_rc;
        }
        if (changed) {
            if (do_notify) {
                notify_handle(ch, s_vcs_state_handle, state, sizeof(state));
            }
            if (s_cb.on_vcs_changed) {
                s_cb.on_vcs_changed(vol, muted);
            }
        }
        return 0;
    }

    return BLE_ATT_ERR_ATTR_NOT_FOUND;
}

static int bass_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                          struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    uint16_t uuid16 = ble_uuid_u16(ctxt->chr->uuid);

    if (uuid16 == C3_LE_AUDIO_UUID_BASS_RECV_STATE) {
        if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
            return BLE_ATT_ERR_READ_NOT_PERMITTED;
        }
        uint8_t slot = (uint8_t)(uintptr_t)arg;
        uint8_t buf[C3_LE_AUDIO_BASS_RECV_STATE_MAX];
        size_t len;
        portENTER_CRITICAL(&s_lock);
        len = c3_le_audio_bass_encode_recv_state(&s_bass, slot, buf, sizeof(buf));
        portEXIT_CRITICAL(&s_lock);
        return append_bytes(ctxt->om, buf, len);
    }

    if (uuid16 == C3_LE_AUDIO_UUID_BASS_CP) {
        if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
            return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
        }
        uint8_t buf[96];
        size_t len = 0u;
        int rc = read_mbuf(ctxt->om, buf, sizeof(buf), &len);
        if (rc != 0) {
            return rc;
        }

        c3_le_audio_bass_action_t action = C3_LE_AUDIO_BASS_ACTION_NONE;
        uint8_t slot = 0u;
        c3_le_audio_bass_slot_t snap = {0};
        uint8_t notify_buf[C3_LE_AUDIO_BASS_RECV_STATE_MAX];
        size_t notify_len = 0u;
        uint16_t ch = BLE_HS_CONN_HANDLE_NONE;
        uint16_t notify_attr = 0u;
        bool do_notify = false;

        portENTER_CRITICAL(&s_lock);
        uint8_t att_rc = c3_le_audio_bass_handle_cp(&s_bass, buf, len, &action, &slot);
        if (slot < C3_LE_AUDIO_BASS_MAX_SLOTS) {
            snap = s_bass.slots[slot];
            if (att_rc == 0u && len > 0u && buf[0] >= 0x02u) {
                notify_len = c3_le_audio_bass_encode_recv_state(
                    &s_bass, slot, notify_buf, sizeof(notify_buf));
                ch = s_conn_handle;
                notify_attr = s_bass_recv_handles[slot];
                do_notify = s_bass_notify[slot];
            }
        }
        portEXIT_CRITICAL(&s_lock);

        if (att_rc != 0u) {
            return att_rc;
        }
        if (do_notify) {
            notify_handle(ch, notify_attr, notify_buf, notify_len);
        }
        if (action != C3_LE_AUDIO_BASS_ACTION_NONE && s_cb.on_bass_action) {
            s_cb.on_bass_action(action, slot, &snap);
        }
        return 0;
    }

    return BLE_ATT_ERR_ATTR_NOT_FOUND;
}

static const struct ble_gatt_svc_def s_le_audio_svcs[] = {
    {
        /* Device Information Service (DIS 0x180A) */
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_DIS),
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_MFR_NAME),
                .access_cb = dis_access_cb,
                .flags = BLE_GATT_CHR_F_READ,
            },
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_MODEL_NUM),
                .access_cb = dis_access_cb,
                .flags = BLE_GATT_CHR_F_READ,
            },
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_FW_REV),
                .access_cb = dis_access_cb,
                .flags = BLE_GATT_CHR_F_READ,
            },
            {0},
        },
    },
    {
        /* Common Audio Service (CAS 0x1853) */
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_CAS),
        .characteristics = (struct ble_gatt_chr_def[]){{0}},
    },
    {
        /* Telephony and Media Audio Service (TMAS 0x1855) */
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_TMAS),
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_TMAP_ROLE),
                .access_cb = tmas_access_cb,
                .flags = BLE_GATT_CHR_F_READ,
            },
            {0},
        },
    },
    {
        /* Published Audio Capabilities Service (PACS 0x1850) */
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_PACS),
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_PACS_SNK),
                .access_cb = pacs_access_cb,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
                .min_key_size = 16,
            },
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_PACS_SNK_LOC),
                .access_cb = pacs_access_cb,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
                .min_key_size = 16,
            },
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_PACS_AVAIL_CTX),
                .access_cb = pacs_access_cb,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
                .min_key_size = 16,
            },
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_PACS_SUPP_CTX),
                .access_cb = pacs_access_cb,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
                .min_key_size = 16,
            },
            {0},
        },
    },
    {
        /* Broadcast Audio Scan Service (BASS 0x184F) */
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_BASS),
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_BASS_CP),
                .access_cb = bass_access_cb,
                .flags = BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC,
                .min_key_size = 16,
            },
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_BASS_RECV_STATE),
                .access_cb = bass_access_cb,
                .arg = (void *)(uintptr_t)0u,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
                .min_key_size = 16,
                .val_handle = &s_bass_recv_handles[0],
            },
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_BASS_RECV_STATE),
                .access_cb = bass_access_cb,
                .arg = (void *)(uintptr_t)1u,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
                .min_key_size = 16,
                .val_handle = &s_bass_recv_handles[1],
            },
            {0},
        },
    },
    {
        /* Volume Control Service (VCS 0x1844) */
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_VCS),
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_VCS_STATE),
                .access_cb = vcs_access_cb,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
                .min_key_size = 16,
                .val_handle = &s_vcs_state_handle,
            },
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_VCS_CONTROL),
                .access_cb = vcs_access_cb,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC,
                .min_key_size = 16,
            },
            {
                .uuid = BLE_UUID16_DECLARE(C3_LE_AUDIO_UUID_VCS_FLAGS),
                .access_cb = vcs_access_cb,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
                .min_key_size = 16,
                .val_handle = &s_vcs_flags_handle,
            },
            {0},
        },
    },
    {0},
};

int c3_le_audio_gatt_init(const c3_le_audio_gatt_cb_t *cb,
                          uint8_t initial_volume,
                          bool initial_muted)
{
    portENTER_CRITICAL(&s_lock);
    s_cb = cb ? *cb : (c3_le_audio_gatt_cb_t){0};
    c3_le_audio_vcs_init(&s_vcs, initial_volume, 16u);
    s_vcs.mute = initial_muted ? 1u : 0u;
    c3_le_audio_bass_init(&s_bass);
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_vcs_notify = false;
    s_vcs_flags_notify = false;
    memset(s_bass_notify, 0, sizeof(s_bass_notify));
    portEXIT_CRITICAL(&s_lock);

    int rc = ble_gatts_count_cfg(s_le_audio_svcs);
    if (rc != 0) {
        return rc;
    }
    return ble_gatts_add_svcs(s_le_audio_svcs);
}

void c3_le_audio_gatt_on_connect(uint16_t conn_handle)
{
    portENTER_CRITICAL(&s_lock);
    s_conn_handle = conn_handle;
    s_vcs_notify = false;
    s_vcs_flags_notify = false;
    memset(s_bass_notify, 0, sizeof(s_bass_notify));
    portEXIT_CRITICAL(&s_lock);
}

void c3_le_audio_gatt_on_disconnect(uint16_t conn_handle)
{
    portENTER_CRITICAL(&s_lock);
    if (s_conn_handle == conn_handle) {
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_vcs_notify = false;
        s_vcs_flags_notify = false;
        memset(s_bass_notify, 0, sizeof(s_bass_notify));
    }
    portEXIT_CRITICAL(&s_lock);
}

void c3_le_audio_gatt_on_subscribe(const struct ble_gap_event *event)
{
    if (!event) {
        return;
    }
    portENTER_CRITICAL(&s_lock);
    if (event->subscribe.attr_handle == s_vcs_state_handle) {
        s_vcs_notify = event->subscribe.cur_notify != 0u;
    } else if (event->subscribe.attr_handle == s_vcs_flags_handle) {
        s_vcs_flags_notify = event->subscribe.cur_notify != 0u;
    } else {
        for (unsigned i = 0u; i < C3_LE_AUDIO_BASS_MAX_SLOTS; ++i) {
            if (event->subscribe.attr_handle == s_bass_recv_handles[i]) {
                s_bass_notify[i] = event->subscribe.cur_notify != 0u;
                break;
            }
        }
    }
    portEXIT_CRITICAL(&s_lock);
}

void c3_le_audio_gatt_set_bass_state(uint8_t slot,
                                     uint8_t pa_sync_state,
                                     uint8_t big_enc_state,
                                     uint32_t bis_sync_state)
{
    uint8_t buf[C3_LE_AUDIO_BASS_RECV_STATE_MAX];
    size_t len = 0u;
    uint16_t ch = BLE_HS_CONN_HANDLE_NONE;
    uint16_t attr = 0u;
    bool do_notify = false;

    portENTER_CRITICAL(&s_lock);
    if (c3_le_audio_bass_set_state(&s_bass, slot, pa_sync_state, big_enc_state, bis_sync_state)) {
        len = c3_le_audio_bass_encode_recv_state(&s_bass, slot, buf, sizeof(buf));
        ch = s_conn_handle;
        attr = s_bass_recv_handles[slot];
        do_notify = s_bass_notify[slot];
    }
    portEXIT_CRITICAL(&s_lock);

    if (do_notify) {
        notify_handle(ch, attr, buf, len);
    }
}

void c3_le_audio_gatt_set_bass_bad_code(uint8_t slot, const uint8_t bad_code[16])
{
    uint8_t buf[C3_LE_AUDIO_BASS_RECV_STATE_MAX];
    size_t len = 0u;
    uint16_t ch = BLE_HS_CONN_HANDLE_NONE;
    uint16_t attr = 0u;
    bool do_notify = false;

    portENTER_CRITICAL(&s_lock);
    if (c3_le_audio_bass_set_bad_code(&s_bass, slot, bad_code)) {
        len = c3_le_audio_bass_encode_recv_state(&s_bass, slot, buf, sizeof(buf));
        ch = s_conn_handle;
        attr = s_bass_recv_handles[slot];
        do_notify = s_bass_notify[slot];
    }
    portEXIT_CRITICAL(&s_lock);

    if (do_notify) {
        notify_handle(ch, attr, buf, len);
    }
}

bool c3_le_audio_gatt_get_bass_slot(uint8_t slot, c3_le_audio_bass_slot_t *out)
{
    if (!out || slot >= C3_LE_AUDIO_BASS_MAX_SLOTS) {
        return false;
    }
    portENTER_CRITICAL(&s_lock);
    bool ok = s_bass.slots[slot].occupied;
    *out = s_bass.slots[slot];
    portEXIT_CRITICAL(&s_lock);
    return ok;
}

void c3_le_audio_gatt_get_volume(uint8_t *out_volume, bool *out_muted)
{
    portENTER_CRITICAL(&s_lock);
    if (out_volume) {
        *out_volume = s_vcs.volume;
    }
    if (out_muted) {
        *out_muted = (s_vcs.mute != 0u);
    }
    portEXIT_CRITICAL(&s_lock);
}
