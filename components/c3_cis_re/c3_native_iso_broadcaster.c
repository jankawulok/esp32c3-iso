#include "c3_native_iso_broadcaster.h"
#include "c3_native_big_callbacks.h"
#include <../host/iso_internal.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stddef.h>
#include <string.h>

typedef struct {
    bool in_use;
    bool tx_path;
    bool has_tx_sync;
    esp_ble_iso_chan_t *chan;
    struct bt_conn conn;
    esp_ble_iso_tx_info_t tx_sync;
    c3_native_iso_tx_sdu_t tx_ring[C3_NATIVE_ISO_TX_RING_CAP];
    unsigned tx_head;
    unsigned tx_tail;
} bcast_slot_t;

typedef struct {
    bool used;
    uint8_t handle;
} ext_adv_entry_t;

static portMUX_TYPE bcast_lock = portMUX_INITIALIZER_UNLOCKED;
static ext_adv_entry_t ext_adv_table[C3_NATIVE_ISO_MAX_EXT_ADV];
static struct bt_iso_big tx_big;
static bcast_slot_t tx_slots[C3_NATIVE_ISO_BIG_TX_MAX_BIS];
static bool big_active;
static bool big_in_callback;
static uint8_t active_adv_handle;
static bool big_encrypted;
static uint8_t active_bcode[ESP_BLE_ISO_BROADCAST_CODE_SIZE];
static c3_native_iso_broadcaster_rf_ops_t g_rf_ops;

void c3_native_iso_broadcaster_set_rf_ops(const c3_native_iso_broadcaster_rf_ops_t *ops)
{
    portENTER_CRITICAL(&bcast_lock);
    if (ops) {
        g_rf_ops = *ops;
    } else {
        memset(&g_rf_ops, 0, sizeof(g_rf_ops));
    }
    portEXIT_CRITICAL(&bcast_lock);
}

static bool in_task_ctx(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() != NULL;
}

static void wipe_bytes(void *buf, size_t len)
{
    volatile uint8_t *p = buf;
    while (len--) {
        *p++ = 0u;
    }
}

static int find_adv_index(uint8_t adv_handle)
{
    for (int i = 0; i < (int)C3_NATIVE_ISO_MAX_EXT_ADV; ++i) {
        if (ext_adv_table[i].used && ext_adv_table[i].handle == adv_handle) {
            return i;
        }
    }
    return -1;
}

static bcast_slot_t *find_slot(const esp_ble_iso_chan_t *chan)
{
    if (!chan) {
        return NULL;
    }
    for (unsigned i = 0u; i < C3_NATIVE_ISO_BIG_TX_MAX_BIS; ++i) {
        if (tx_slots[i].in_use && tx_slots[i].chan == chan) {
            return &tx_slots[i];
        }
    }
    return NULL;
}

bool c3_native_iso_broadcaster_owns_big(const esp_ble_iso_big_t *big)
{
    portENTER_CRITICAL(&bcast_lock);
    bool owned = big_active && big == &tx_big;
    portEXIT_CRITICAL(&bcast_lock);
    return owned;
}

bool c3_native_iso_broadcaster_owns_chan(const esp_ble_iso_chan_t *chan)
{
    portENTER_CRITICAL(&bcast_lock);
    bool owned = (find_slot(chan) != NULL);
    portEXIT_CRITICAL(&bcast_lock);
    return owned;
}

esp_err_t esp_ble_iso_big_ext_adv_add(esp_ble_iso_ext_adv_info_t *info)
{
    if (!info) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&bcast_lock);
    esp_err_t rc = ESP_OK;
    if (find_adv_index(info->adv_handle) >= 0) {
        rc = ESP_ERR_INVALID_STATE;
    } else {
        int free_idx = -1;
        for (int i = 0; i < (int)C3_NATIVE_ISO_MAX_EXT_ADV; ++i) {
            if (!ext_adv_table[i].used) {
                free_idx = i;
                break;
            }
        }
        if (free_idx < 0) {
            rc = ESP_ERR_NO_MEM;
        } else {
            ext_adv_table[free_idx].used = true;
            ext_adv_table[free_idx].handle = info->adv_handle;
        }
    }
    portEXIT_CRITICAL(&bcast_lock);
    return rc;
}

esp_err_t esp_ble_iso_big_ext_adv_delete(esp_ble_iso_ext_adv_info_t *info)
{
    if (!info) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&bcast_lock);
    esp_err_t rc = ESP_OK;
    int idx = find_adv_index(info->adv_handle);
    if (idx < 0) {
        rc = ESP_ERR_NOT_FOUND;
    } else if (big_active && active_adv_handle == info->adv_handle) {
        rc = ESP_ERR_INVALID_STATE;
    } else {
        ext_adv_table[idx] = (ext_adv_entry_t){0};
    }
    portEXIT_CRITICAL(&bcast_lock);
    return rc;
}

static esp_err_t validate_create_param(const esp_ble_iso_big_create_param_t *param)
{
    if (!param || !param->bis_channels || param->num_bis == 0u) {
        return ESP_ERR_INVALID_ARG;
    }
    if (param->num_bis > C3_NATIVE_ISO_BIG_TX_MAX_BIS) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (param->interval < ESP_BLE_ISO_SDU_INTERVAL_MIN ||
        param->interval > ESP_BLE_ISO_SDU_INTERVAL_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    if (param->packing != ESP_BLE_ISO_PACKING_SEQUENTIAL &&
        param->packing != ESP_BLE_ISO_PACKING_INTERLEAVED) {
        return ESP_ERR_INVALID_ARG;
    }
    if (param->framing != ESP_BLE_ISO_FRAMING_UNFRAMED &&
        param->framing != ESP_BLE_ISO_FRAMING_FRAMED) {
        return ESP_ERR_INVALID_ARG;
    }

    for (unsigned i = 0u; i < param->num_bis; ++i) {
        const esp_ble_iso_chan_t *ch = param->bis_channels[i];
        if (!ch || !ch->ops || !ch->qos || !ch->qos->tx || ch->qos->rx) {
            return ESP_ERR_INVALID_ARG;
        }
        if (ch->iso || ch->state != BT_ISO_STATE_DISCONNECTED) {
            return ESP_ERR_INVALID_STATE;
        }
        if (ch->qos->tx->sdu > C3_NATIVE_ISO_MAX_TX_SDU) {
            return ESP_ERR_NOT_SUPPORTED;
        }
        for (unsigned j = 0u; j < i; ++j) {
            if (param->bis_channels[j] == ch) {
                return ESP_ERR_INVALID_ARG;
            }
        }
    }
    return ESP_OK;
}

esp_err_t esp_ble_iso_big_create(uint8_t adv_handle,
                                 esp_ble_iso_big_create_param_t *param,
                                 esp_ble_iso_big_t **out_big)
{
    if (!param || !out_big) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t rc = validate_create_param(param);
    if (rc != ESP_OK) {
        return rc;
    }

    esp_ble_iso_chan_t *chans[C3_NATIVE_ISO_BIG_TX_MAX_BIS] = {0};
    void (*conn_cbs[C3_NATIVE_ISO_BIG_TX_MAX_BIS])(esp_ble_iso_chan_t *) = {0};
    uint8_t n = param->num_bis;

    portENTER_CRITICAL(&bcast_lock);
    if (big_active || big_in_callback) {
        portEXIT_CRITICAL(&bcast_lock);
        return ESP_ERR_INVALID_STATE;
    }
    if (find_adv_index(adv_handle) < 0) {
        portEXIT_CRITICAL(&bcast_lock);
        return ESP_ERR_NOT_FOUND;
    }

    memset(&tx_big, 0, sizeof(tx_big));
    memset(tx_slots, 0, sizeof(tx_slots));
    tx_big.handle = 1u;
    tx_big.num_bis = n;
    sys_slist_init(&tx_big.bis_channels);

    uint16_t iso_interval = param->iso_interval ?
                            param->iso_interval : (uint16_t)(param->interval / 1250u);
    if (iso_interval == 0u) {
        iso_interval = 1u;
    }
    uint8_t irc = param->irc ? param->irc : 1u;
    uint32_t latency_us = (uint32_t)param->latency * 1000u;

    for (unsigned i = 0u; i < n; ++i) {
        esp_ble_iso_chan_t *ch = param->bis_channels[i];
        const esp_ble_iso_chan_io_qos_t *tx = ch->qos->tx;
        uint8_t bn = tx->burst_number ? tx->burst_number : 1u;
        uint8_t nse = ch->qos->num_subevents ?
                      ch->qos->num_subevents : (uint8_t)(irc * bn);
        uint16_t max_pdu = tx->max_pdu ? tx->max_pdu : tx->sdu;
        uint8_t phy = tx->phy ? tx->phy : ESP_BLE_ISO_PHY_2M;

        bcast_slot_t *s = &tx_slots[i];
        s->in_use = true;
        s->chan = ch;
        s->conn = (struct bt_conn){
            .handle = (uint16_t)(0x0200u + i),
            .type = BT_CONN_TYPE_ISO,
            .state = BT_CONN_CONNECTED,
            .iso = {
                .chan = ch,
                .info = {
                    .type = BT_ISO_CHAN_TYPE_BROADCASTER,
                    .iso_interval = iso_interval,
                    .max_subevent = nse,
                    .can_send = true,
                    .can_recv = false,
                    .broadcaster = {
                        .big_handle = tx_big.handle,
                        .bis_number = (uint8_t)(i + 1u),
                        .sync_delay = latency_us,
                        .latency = latency_us,
                        .pto = param->pto,
                        .max_pdu = max_pdu,
                        .phy = phy,
                        .bn = bn,
                        .irc = irc,
                    },
                },
            },
        };
        ch->iso = &s->conn;
        ch->state = BT_ISO_STATE_CONNECTED;
        sys_slist_append(&tx_big.bis_channels, &ch->node);
        chans[i] = ch;
        conn_cbs[i] = ch->ops ? ch->ops->connected : NULL;
    }

    big_encrypted = param->encryption;
    if (param->encryption) {
        memcpy(active_bcode, param->bcode, sizeof(active_bcode));
    } else {
        wipe_bytes(active_bcode, sizeof(active_bcode));
    }
    active_adv_handle = adv_handle;
    big_active = true;
    big_in_callback = true;
    c3_native_iso_broadcaster_rf_ops_t ops_copy = g_rf_ops;
    *out_big = &tx_big;
    portEXIT_CRITICAL(&bcast_lock);

    if (ops_copy.on_big_create) {
        esp_err_t rf_rc = ops_copy.on_big_create(adv_handle, param, chans, n);
        if (rf_rc != ESP_OK) {
            portENTER_CRITICAL(&bcast_lock);
            for (unsigned i = 0u; i < n; ++i) {
                if (chans[i]) {
                    chans[i]->iso = NULL;
                    chans[i]->state = BT_ISO_STATE_DISCONNECTED;
                }
                memset(&tx_slots[i], 0, sizeof(tx_slots[i]));
            }
            tx_big = (struct bt_iso_big){0};
            big_active = false;
            big_in_callback = false;
            big_encrypted = false;
            wipe_bytes(active_bcode, sizeof(active_bcode));
            *out_big = NULL;
            portEXIT_CRITICAL(&bcast_lock);
            return rf_rc;
        }
    }

    for (unsigned i = 0u; i < n; ++i) {
        if (conn_cbs[i]) {
            conn_cbs[i](chans[i]);
        }
    }
    c3_native_big_notify_started(&tx_big);

    portENTER_CRITICAL(&bcast_lock);
    big_in_callback = false;
    portEXIT_CRITICAL(&bcast_lock);
    return ESP_OK;
}

esp_err_t c3_native_iso_broadcaster_terminate(esp_ble_iso_big_t *big)
{
    if (!big) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_ble_iso_chan_t *chans[C3_NATIVE_ISO_BIG_TX_MAX_BIS] = {0};
    void (*disc_cbs[C3_NATIVE_ISO_BIG_TX_MAX_BIS])(esp_ble_iso_chan_t *, uint8_t) = {0};
    unsigned count = 0u;

    portENTER_CRITICAL(&bcast_lock);
    if (!big_active || big != &tx_big || big_in_callback) {
        portEXIT_CRITICAL(&bcast_lock);
        return ESP_ERR_INVALID_STATE;
    }
    big_active = false;
    big_in_callback = true;
    big_encrypted = false;
    wipe_bytes(active_bcode, sizeof(active_bcode));

    for (unsigned i = 0u; i < C3_NATIVE_ISO_BIG_TX_MAX_BIS; ++i) {
        if (!tx_slots[i].in_use) {
            continue;
        }
        tx_slots[i].tx_path = false;
        tx_slots[i].tx_head = 0u;
        tx_slots[i].tx_tail = 0u;
        tx_slots[i].conn.state = BT_CONN_DISCONNECT_COMPLETE;
        if (tx_slots[i].chan) {
            tx_slots[i].chan->state = BT_ISO_STATE_DISCONNECTED;
            chans[count] = tx_slots[i].chan;
            disc_cbs[count] = tx_slots[i].chan->ops ?
                              tx_slots[i].chan->ops->disconnected : NULL;
            ++count;
        }
    }
    void (*term_cb)(void) = g_rf_ops.on_big_terminate;
    portEXIT_CRITICAL(&bcast_lock);

    if (term_cb) {
        term_cb();
    }

    for (unsigned i = 0u; i < count; ++i) {
        if (disc_cbs[i]) {
            disc_cbs[i](chans[i], BT_HCI_ERR_LOCALHOST_TERM_CONN);
        }
    }
    tx_big = (struct bt_iso_big){0};
    c3_native_big_notify_stopped(&tx_big, BT_HCI_ERR_LOCALHOST_TERM_CONN);

    portENTER_CRITICAL(&bcast_lock);
    for (unsigned i = 0u; i < C3_NATIVE_ISO_BIG_TX_MAX_BIS; ++i) {
        if (tx_slots[i].in_use && tx_slots[i].chan &&
            tx_slots[i].chan->iso == &tx_slots[i].conn) {
            tx_slots[i].chan->iso = NULL;
        }
        memset(&tx_slots[i], 0, sizeof(tx_slots[i]));
    }
    big_in_callback = false;
    portEXIT_CRITICAL(&bcast_lock);
    return ESP_OK;
}

esp_err_t c3_native_iso_broadcaster_get_info(const esp_ble_iso_chan_t *chan,
                                             esp_ble_iso_info_t *out)
{
    if (!chan || !out) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&bcast_lock);
    bcast_slot_t *s = find_slot(chan);
    if (!s) {
        portEXIT_CRITICAL(&bcast_lock);
        return ESP_ERR_INVALID_STATE;
    }
    *out = s->conn.iso.info;
    portEXIT_CRITICAL(&bcast_lock);
    return ESP_OK;
}

esp_err_t c3_native_iso_broadcaster_setup_data_path(const esp_ble_iso_chan_t *chan,
                                                    uint8_t dir,
                                                    const esp_ble_iso_chan_path_t *path)
{
    if (!chan || !path ||
        (dir != ESP_BLE_ISO_DATA_PATH_DIR_INPUT &&
         dir != ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (dir != ESP_BLE_ISO_DATA_PATH_DIR_INPUT ||
        path->pid != ESP_BLE_ISO_DATA_PATH_HCI ||
        path->format != ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT ||
        path->cid || path->vid || path->delay || path->cc_len) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    portENTER_CRITICAL(&bcast_lock);
    bcast_slot_t *s = find_slot(chan);
    esp_err_t rc = ESP_OK;
    if (!s || chan->state != BT_ISO_STATE_CONNECTED || s->tx_path) {
        rc = ESP_ERR_INVALID_STATE;
    } else {
        s->tx_path = true;
    }
    portEXIT_CRITICAL(&bcast_lock);
    return rc;
}

esp_err_t c3_native_iso_broadcaster_remove_data_path(const esp_ble_iso_chan_t *chan,
                                                     uint8_t dir)
{
    if (!chan ||
        (dir != ESP_BLE_ISO_DATA_PATH_DIR_INPUT &&
         dir != ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (dir != ESP_BLE_ISO_DATA_PATH_DIR_INPUT) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    portENTER_CRITICAL(&bcast_lock);
    bcast_slot_t *s = find_slot(chan);
    esp_err_t rc = ESP_OK;
    if (!s || chan->state != BT_ISO_STATE_CONNECTED || !s->tx_path) {
        rc = ESP_ERR_INVALID_STATE;
    } else {
        s->tx_path = false;
    }
    portEXIT_CRITICAL(&bcast_lock);
    return rc;
}

esp_err_t c3_native_iso_broadcaster_send(esp_ble_iso_chan_t *chan,
                                         const uint8_t *sdu,
                                         uint16_t sdu_len,
                                         uint16_t seq_num,
                                         bool has_ts,
                                         uint32_t ts_us)
{
    if (!chan || (!sdu && sdu_len)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&bcast_lock);
    bcast_slot_t *s = find_slot(chan);
    if (!s || chan->state != BT_ISO_STATE_CONNECTED || !s->tx_path) {
        portEXIT_CRITICAL(&bcast_lock);
        return ESP_ERR_INVALID_STATE;
    }
    uint16_t max_sdu = (chan->qos && chan->qos->tx) ? chan->qos->tx->sdu : 0u;
    if (sdu_len > C3_NATIVE_ISO_MAX_TX_SDU || (max_sdu > 0u && sdu_len > max_sdu)) {
        portEXIT_CRITICAL(&bcast_lock);
        return ESP_ERR_INVALID_SIZE;
    }
    if ((s->tx_head - s->tx_tail) >= C3_NATIVE_ISO_TX_RING_CAP) {
        portEXIT_CRITICAL(&bcast_lock);
        return ESP_ERR_NO_MEM;
    }

    c3_native_iso_tx_sdu_t *slot = &s->tx_ring[s->tx_head % C3_NATIVE_ISO_TX_RING_CAP];
    slot->ts_us = ts_us;
    slot->seq_num = seq_num;
    slot->length = sdu_len;
    slot->has_ts = has_ts;
    if (sdu_len > 0u) {
        memcpy(slot->data, sdu, sdu_len);
    }
    ++s->tx_head;
    uint8_t bis_idx = (uint8_t)(s - tx_slots);
    void (*queued_cb)(uint8_t) = g_rf_ops.on_sdu_queued;
    portEXIT_CRITICAL(&bcast_lock);
    if (queued_cb) {
        queued_cb(bis_idx);
    }
    return ESP_OK;
}

esp_err_t c3_native_iso_broadcaster_get_tx_sync(esp_ble_iso_chan_t *chan,
                                                esp_ble_iso_tx_info_t *info)
{
    if (!chan || !info) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&bcast_lock);
    bcast_slot_t *s = find_slot(chan);
    if (!s || chan->state != BT_ISO_STATE_CONNECTED || !s->has_tx_sync) {
        portEXIT_CRITICAL(&bcast_lock);
        return ESP_ERR_INVALID_STATE;
    }
    *info = s->tx_sync;
    portEXIT_CRITICAL(&bcast_lock);
    return ESP_OK;
}

bool c3_native_iso_broadcaster_tx_pop(esp_ble_iso_chan_t *chan,
                                      c3_native_iso_tx_sdu_t *out)
{
    if (!chan || !out) {
        return false;
    }
    portENTER_CRITICAL(&bcast_lock);
    bcast_slot_t *s = find_slot(chan);
    bool popped = false;
    if (s && s->tx_head != s->tx_tail) {
        *out = s->tx_ring[s->tx_tail % C3_NATIVE_ISO_TX_RING_CAP];
        ++s->tx_tail;
        popped = true;
    }
    portEXIT_CRITICAL(&bcast_lock);
    return popped;
}

esp_err_t c3_native_iso_broadcaster_tx_complete(esp_ble_iso_chan_t *chan,
                                                uint16_t seq_num,
                                                uint32_t anchor_ts_us,
                                                uint32_t offset_us)
{
    if (!chan) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&bcast_lock);
    bcast_slot_t *s = find_slot(chan);
    if (!s || chan->state != BT_ISO_STATE_CONNECTED) {
        portEXIT_CRITICAL(&bcast_lock);
        return ESP_ERR_INVALID_STATE;
    }
    s->tx_sync = (esp_ble_iso_tx_info_t){
        .ts = anchor_ts_us,
        .offset = offset_us,
        .seq_num = seq_num,
    };
    s->has_tx_sync = true;
    void (*sent_cb)(esp_ble_iso_chan_t *, void *) = chan->ops ? chan->ops->sent : NULL;
    portEXIT_CRITICAL(&bcast_lock);

    if (sent_cb) {
        sent_cb(chan, NULL);
    }
    return ESP_OK;
}

bool c3_native_iso_broadcaster_get_security(bool *encrypted,
                                            uint8_t bcode[ESP_BLE_ISO_BROADCAST_CODE_SIZE])
{
    portENTER_CRITICAL(&bcast_lock);
    bool active = big_active;
    if (active) {
        if (encrypted) {
            *encrypted = big_encrypted;
        }
        if (bcode) {
            memcpy(bcode, active_bcode, ESP_BLE_ISO_BROADCAST_CODE_SIZE);
        }
    }
    portEXIT_CRITICAL(&bcast_lock);
    return active;
}

void c3_native_iso_broadcaster_reset_all(void)
{
    portENTER_CRITICAL(&bcast_lock);
    for (unsigned i = 0u; i < C3_NATIVE_ISO_BIG_TX_MAX_BIS; ++i) {
        if (tx_slots[i].in_use && tx_slots[i].chan) {
            tx_slots[i].chan->iso = NULL;
            tx_slots[i].chan->state = BT_ISO_STATE_DISCONNECTED;
        }
        memset(&tx_slots[i], 0, sizeof(tx_slots[i]));
    }
    memset(ext_adv_table, 0, sizeof(ext_adv_table));
    tx_big = (struct bt_iso_big){0};
    big_active = false;
    big_in_callback = false;
    active_adv_handle = 0u;
    big_encrypted = false;
    wipe_bytes(active_bcode, sizeof(active_bcode));
    memset(&g_rf_ops, 0, sizeof(g_rf_ops));
    portEXIT_CRITICAL(&bcast_lock);
}
