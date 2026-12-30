#include "c3_native_iso_cig.h"
#include <../host/iso_internal.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stddef.h>
#include <string.h>

typedef struct {
    bool in_use;
    bool rx_path;
    bool tx_path;
    bool has_tx_sync;
    uint8_t cis_id;
    uint16_t acl_handle;
    esp_ble_iso_chan_t *chan;
    struct bt_conn conn;
    esp_ble_iso_tx_info_t tx_sync;
    c3_native_iso_tx_sdu_t tx_ring[C3_NATIVE_ISO_TX_RING_CAP];
    unsigned tx_head;
    unsigned tx_tail;
} cig_slot_t;

static portMUX_TYPE cig_lock = portMUX_INITIALIZER_UNLOCKED;
static struct bt_iso_cig active_cig;
static cig_slot_t slots[C3_NATIVE_ISO_CIG_MAX_CIS];
static c3_native_iso_cig_rf_ops_t cig_rf_ops;

void c3_native_iso_cig_set_rf_ops(const c3_native_iso_cig_rf_ops_t *ops)
{
    portENTER_CRITICAL(&cig_lock);
    if (ops) {
        cig_rf_ops = *ops;
    } else {
        memset(&cig_rf_ops, 0, sizeof(cig_rf_ops));
    }
    portEXIT_CRITICAL(&cig_lock);
}

static bool in_task_ctx(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() != NULL;
}

static cig_slot_t *find_slot(const esp_ble_iso_chan_t *chan)
{
    if (!chan) {
        return NULL;
    }
    for (unsigned i = 0u; i < C3_NATIVE_ISO_CIG_MAX_CIS; ++i) {
        if (slots[i].in_use && slots[i].chan == chan) {
            return &slots[i];
        }
    }
    return NULL;
}

static void fill_unicast_dir(struct bt_iso_unicast_tx_info *dst,
                             const esp_ble_iso_chan_io_qos_t *qos,
                             uint32_t sdu_interval,
                             uint16_t latency_ms,
                             uint8_t ft)
{
    if (!qos) {
        memset(dst, 0, sizeof(*dst));
        return;
    }
    *dst = (struct bt_iso_unicast_tx_info){
        .latency = (uint32_t)latency_ms * 1000u,
        .flush_timeout = ft ? ft : 1u,
        .max_pdu = qos->max_pdu ? qos->max_pdu : qos->sdu,
        .phy = qos->phy ? qos->phy : ESP_BLE_ISO_PHY_2M,
        .bn = qos->burst_number ? qos->burst_number : 1u,
        .max_sdu = qos->sdu,
        .sdu_interval = sdu_interval,
    };
}

static void populate_slot(cig_slot_t *s,
                          unsigned idx,
                          esp_ble_iso_chan_t *ch,
                          const esp_ble_iso_cig_param_t *param,
                          uint8_t cig_id)
{
    uint32_t primary_interval = ch->qos->tx ? param->c_to_p_interval : param->p_to_c_interval;
    uint16_t iso_interval = param->iso_interval ?
                            param->iso_interval : (uint16_t)(primary_interval / 1250u);
    if (iso_interval == 0u) {
        iso_interval = 1u;
    }
    uint8_t c_bn = (ch->qos->tx && ch->qos->tx->burst_number) ? ch->qos->tx->burst_number : 1u;
    uint8_t p_bn = (ch->qos->rx && ch->qos->rx->burst_number) ? ch->qos->rx->burst_number : 1u;
    uint8_t default_nse = c_bn > p_bn ? c_bn : p_bn;
    uint8_t nse = ch->qos->num_subevents ? ch->qos->num_subevents : default_nse;
    bool can_send = (ch->qos->tx != NULL);
    bool can_recv = (ch->qos->rx != NULL);

    bool keep_rx = s->in_use && s->chan == ch && s->rx_path && can_recv;
    bool keep_tx = s->in_use && s->chan == ch && s->tx_path && can_send;
    uint16_t old_acl = (s->in_use && s->chan == ch) ? s->acl_handle : 0u;

    memset(s, 0, sizeof(*s));
    s->in_use = true;
    s->rx_path = keep_rx;
    s->tx_path = keep_tx;
    s->cis_id = (uint8_t)idx;
    s->acl_handle = old_acl;
    s->chan = ch;
    s->conn = (struct bt_conn){
        .handle = (uint16_t)(0x0300u + idx),
        .type = BT_CONN_TYPE_ISO,
        .state = BT_CONN_DISCONNECTED,
        .iso = {
            .chan = ch,
            .info = {
                .type = BT_ISO_CHAN_TYPE_CENTRAL,
                .iso_interval = iso_interval,
                .max_subevent = nse,
                .can_send = can_send,
                .can_recv = can_recv,
                .unicast = {
                    .cig_id = cig_id,
                    .cis_id = s->cis_id,
                    .cig_sync_delay = (uint32_t)(param->c_to_p_latency > param->p_to_c_latency ?
                                                 param->c_to_p_latency : param->p_to_c_latency) * 1000u,
                    .cis_sync_delay = (uint32_t)(param->c_to_p_latency > param->p_to_c_latency ?
                                                 param->c_to_p_latency : param->p_to_c_latency) * 1000u,
                    .subinterval = (nse > 1u) ? ESP_BLE_ISO_SUBINTERVAL_UNKNOWN : ESP_BLE_ISO_SUBINTERVAL_NONE,
                },
            },
        },
    };
    fill_unicast_dir(&s->conn.iso.info.unicast.central,
                     ch->qos->tx, param->c_to_p_interval, param->c_to_p_latency, param->c_to_p_ft);
    fill_unicast_dir(&s->conn.iso.info.unicast.peripheral,
                     ch->qos->rx, param->p_to_c_interval, param->p_to_c_latency, param->p_to_c_ft);
    ch->iso = &s->conn;
}

static esp_err_t validate_cig_param(const esp_ble_iso_cig_param_t *param)
{
    if (!param || !param->cis_channels || param->num_cis == 0u) {
        return ESP_ERR_INVALID_ARG;
    }
    if (param->num_cis > C3_NATIVE_ISO_CIG_MAX_CIS) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (param->packing != ESP_BLE_ISO_PACKING_SEQUENTIAL &&
        param->packing != ESP_BLE_ISO_PACKING_INTERLEAVED) {
        return ESP_ERR_INVALID_ARG;
    }
    if (param->framing != ESP_BLE_ISO_FRAMING_UNFRAMED &&
        param->framing != ESP_BLE_ISO_FRAMING_FRAMED) {
        return ESP_ERR_INVALID_ARG;
    }

    for (unsigned i = 0u; i < param->num_cis; ++i) {
        const esp_ble_iso_chan_t *ch = param->cis_channels[i];
        if (!ch || !ch->ops || !ch->qos || (!ch->qos->tx && !ch->qos->rx)) {
            return ESP_ERR_INVALID_ARG;
        }
        if (ch->qos->tx) {
            if (param->c_to_p_interval < ESP_BLE_ISO_SDU_INTERVAL_MIN ||
                param->c_to_p_interval > ESP_BLE_ISO_SDU_INTERVAL_MAX) {
                return ESP_ERR_INVALID_ARG;
            }
            if (ch->qos->tx->sdu > C3_NATIVE_ISO_MAX_TX_SDU) {
                return ESP_ERR_NOT_SUPPORTED;
            }
        }
        if (ch->qos->rx) {
            if (param->p_to_c_interval < ESP_BLE_ISO_SDU_INTERVAL_MIN ||
                param->p_to_c_interval > ESP_BLE_ISO_SDU_INTERVAL_MAX) {
                return ESP_ERR_INVALID_ARG;
            }
        }
        for (unsigned j = 0u; j < i; ++j) {
            if (param->cis_channels[j] == ch) {
                return ESP_ERR_INVALID_ARG;
            }
        }
    }
    return ESP_OK;
}

bool c3_native_iso_cig_owns(const esp_ble_iso_chan_t *chan)
{
    portENTER_CRITICAL(&cig_lock);
    bool owned = (find_slot(chan) != NULL);
    portEXIT_CRITICAL(&cig_lock);
    return owned;
}

esp_err_t esp_ble_iso_cig_create(esp_ble_iso_cig_param_t *param,
                                 esp_ble_iso_cig_t **out_cig)
{
    if (!param || !out_cig) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t rc = validate_cig_param(param);
    if (rc != ESP_OK) {
        return rc;
    }

    portENTER_CRITICAL(&cig_lock);
    if (active_cig.state != BT_ISO_CIG_STATE_IDLE) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_STATE;
    }
    for (unsigned i = 0u; i < param->num_cis; ++i) {
        const esp_ble_iso_chan_t *ch = param->cis_channels[i];
        if (ch->iso || ch->state != BT_ISO_STATE_DISCONNECTED) {
            portEXIT_CRITICAL(&cig_lock);
            return ESP_ERR_INVALID_STATE;
        }
    }

    memset(&active_cig, 0, sizeof(active_cig));
    memset(slots, 0, sizeof(slots));
    active_cig.id = 0u;
    active_cig.num_cis = param->num_cis;
    active_cig.state = BT_ISO_CIG_STATE_CONFIGURED;
    sys_slist_init(&active_cig.cis_channels);

    for (unsigned i = 0u; i < param->num_cis; ++i) {
        populate_slot(&slots[i], i, param->cis_channels[i], param, active_cig.id);
        sys_slist_append(&active_cig.cis_channels, &param->cis_channels[i]->node);
    }
    *out_cig = &active_cig;
    portEXIT_CRITICAL(&cig_lock);
    return ESP_OK;
}

esp_err_t esp_ble_iso_cig_reconfigure(esp_ble_iso_cig_t *cig,
                                      esp_ble_iso_cig_param_t *param)
{
    if (!cig || !param) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t rc = validate_cig_param(param);
    if (rc != ESP_OK) {
        return rc;
    }

    portENTER_CRITICAL(&cig_lock);
    if (cig != &active_cig || active_cig.state != BT_ISO_CIG_STATE_CONFIGURED) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_STATE;
    }

    /* Existing CIS cannot be removed once added to the CIG, and must remain disconnected. */
    for (unsigned i = 0u; i < C3_NATIVE_ISO_CIG_MAX_CIS; ++i) {
        if (!slots[i].in_use) {
            continue;
        }
        if (!slots[i].chan || slots[i].chan->state != BT_ISO_STATE_DISCONNECTED) {
            portEXIT_CRITICAL(&cig_lock);
            return ESP_ERR_INVALID_STATE;
        }
        bool still_present = false;
        for (unsigned j = 0u; j < param->num_cis; ++j) {
            if (param->cis_channels[j] == slots[i].chan) {
                still_present = true;
                break;
            }
        }
        if (!still_present) {
            portEXIT_CRITICAL(&cig_lock);
            return ESP_ERR_INVALID_ARG;
        }
    }

    /* Newly added CIS channels must not belong to another stack/object. */
    for (unsigned j = 0u; j < param->num_cis; ++j) {
        const esp_ble_iso_chan_t *ch = param->cis_channels[j];
        if (!find_slot(ch) && (ch->iso || ch->state != BT_ISO_STATE_DISCONNECTED)) {
            portEXIT_CRITICAL(&cig_lock);
            return ESP_ERR_INVALID_STATE;
        }
    }

    sys_slist_init(&active_cig.cis_channels);
    active_cig.num_cis = param->num_cis;
    for (unsigned j = 0u; j < param->num_cis; ++j) {
        populate_slot(&slots[j], j, param->cis_channels[j], param, active_cig.id);
        sys_slist_append(&active_cig.cis_channels, &param->cis_channels[j]->node);
    }
    for (unsigned j = param->num_cis; j < C3_NATIVE_ISO_CIG_MAX_CIS; ++j) {
        memset(&slots[j], 0, sizeof(slots[j]));
    }
    portEXIT_CRITICAL(&cig_lock);
    return ESP_OK;
}

esp_err_t esp_ble_iso_cig_terminate(esp_ble_iso_cig_t *cig)
{
    if (!cig) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&cig_lock);
    if (cig != &active_cig || active_cig.state == BT_ISO_CIG_STATE_IDLE) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_STATE;
    }
    for (unsigned i = 0u; i < C3_NATIVE_ISO_CIG_MAX_CIS; ++i) {
        if (slots[i].in_use && slots[i].chan &&
            slots[i].chan->state != BT_ISO_STATE_DISCONNECTED) {
            portEXIT_CRITICAL(&cig_lock);
            return ESP_ERR_INVALID_STATE;
        }
    }
    for (unsigned i = 0u; i < C3_NATIVE_ISO_CIG_MAX_CIS; ++i) {
        if (slots[i].in_use && slots[i].chan &&
            slots[i].chan->iso == &slots[i].conn) {
            slots[i].chan->iso = NULL;
        }
        memset(&slots[i], 0, sizeof(slots[i]));
    }
    memset(&active_cig, 0, sizeof(active_cig));
    active_cig.state = BT_ISO_CIG_STATE_IDLE;
    portEXIT_CRITICAL(&cig_lock);
    return ESP_OK;
}

esp_err_t esp_ble_iso_chan_connect(esp_ble_iso_connect_param_t *param,
                                   uint16_t conn_handle,
                                   size_t count)
{
    if (!param || !count) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (count > C3_NATIVE_ISO_CIG_MAX_CIS) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    portENTER_CRITICAL(&cig_lock);
    if (active_cig.state == BT_ISO_CIG_STATE_IDLE) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_STATE;
    }

    cig_slot_t *targets[C3_NATIVE_ISO_CIG_MAX_CIS] = {0};
    for (size_t i = 0u; i < count; ++i) {
        esp_ble_iso_chan_t *ch = param[i].iso_chan;
        if (!ch) {
            portEXIT_CRITICAL(&cig_lock);
            return ESP_ERR_INVALID_ARG;
        }
        cig_slot_t *s = find_slot(ch);
        if (!s || ch->state != BT_ISO_STATE_DISCONNECTED) {
            portEXIT_CRITICAL(&cig_lock);
            return ESP_ERR_INVALID_STATE;
        }
        for (size_t j = 0u; j < i; ++j) {
            if (targets[j] == s) {
                portEXIT_CRITICAL(&cig_lock);
                return ESP_ERR_INVALID_ARG;
            }
        }
        targets[i] = s;
    }

    esp_ble_iso_chan_t *conn_chans[C3_NATIVE_ISO_CIG_MAX_CIS] = {0};
    uint16_t conn_acls[C3_NATIVE_ISO_CIG_MAX_CIS] = {0};
    for (size_t i = 0u; i < count; ++i) {
        targets[i]->acl_handle = param[i].acl ? param[i].acl->handle : conn_handle;
        targets[i]->conn.state = BT_CONN_INITIATING;
        targets[i]->chan->state = BT_ISO_STATE_CONNECTING;
        conn_chans[i] = targets[i]->chan;
        conn_acls[i] = targets[i]->acl_handle;
    }
    active_cig.state = BT_ISO_CIG_STATE_ACTIVE;
    esp_err_t (*connect_cb)(esp_ble_iso_chan_t *const *, const uint16_t *, size_t) =
        cig_rf_ops.on_cis_connect;
    portEXIT_CRITICAL(&cig_lock);

    if (connect_cb) {
        esp_err_t rf_rc = connect_cb(conn_chans, conn_acls, count);
        if (rf_rc != ESP_OK) {
            portENTER_CRITICAL(&cig_lock);
            for (size_t i = 0u; i < count; ++i) {
                cig_slot_t *s = find_slot(conn_chans[i]);
                if (s && s->chan->state == BT_ISO_STATE_CONNECTING) {
                    s->conn.state = BT_CONN_DISCONNECTED;
                    s->chan->state = BT_ISO_STATE_DISCONNECTED;
                }
            }
            bool any_live = false;
            for (unsigned i = 0u; i < C3_NATIVE_ISO_CIG_MAX_CIS; ++i) {
                if (slots[i].in_use && slots[i].chan &&
                    slots[i].chan->state != BT_ISO_STATE_DISCONNECTED) {
                    any_live = true;
                }
            }
            if (!any_live && active_cig.state == BT_ISO_CIG_STATE_ACTIVE) {
                active_cig.state = BT_ISO_CIG_STATE_CONFIGURED;
            }
            portEXIT_CRITICAL(&cig_lock);
            return rf_rc;
        }
    }
    return ESP_OK;
}

esp_err_t c3_native_iso_cig_get_info(const esp_ble_iso_chan_t *chan,
                                     esp_ble_iso_info_t *out)
{
    if (!chan || !out) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&cig_lock);
    cig_slot_t *s = find_slot(chan);
    if (!s) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_STATE;
    }
    *out = s->conn.iso.info;
    portEXIT_CRITICAL(&cig_lock);
    return ESP_OK;
}

esp_err_t c3_native_iso_cig_setup_data_path(const esp_ble_iso_chan_t *chan,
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
    if (path->pid != ESP_BLE_ISO_DATA_PATH_HCI ||
        path->format != ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT ||
        path->cid || path->vid || path->delay || path->cc_len) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    portENTER_CRITICAL(&cig_lock);
    cig_slot_t *s = find_slot(chan);
    esp_err_t rc = ESP_OK;
    if (!s || chan->state != BT_ISO_STATE_CONNECTED) {
        rc = ESP_ERR_INVALID_STATE;
    } else if (dir == ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT) {
        if (!s->conn.iso.info.can_recv || s->rx_path) {
            rc = ESP_ERR_INVALID_STATE;
        } else {
            s->rx_path = true;
        }
    } else {
        if (!s->conn.iso.info.can_send || s->tx_path) {
            rc = ESP_ERR_INVALID_STATE;
        } else {
            s->tx_path = true;
        }
    }
    portEXIT_CRITICAL(&cig_lock);
    return rc;
}

esp_err_t c3_native_iso_cig_remove_data_path(const esp_ble_iso_chan_t *chan,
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

    /* Core Spec 6.0 Vol 4 Part E 7.7.5: Central data paths persist until removed
     * or the CIG is terminated. */
    portENTER_CRITICAL(&cig_lock);
    cig_slot_t *s = find_slot(chan);
    esp_err_t rc = ESP_OK;
    if (!s || (chan->state != BT_ISO_STATE_CONNECTED &&
               chan->state != BT_ISO_STATE_DISCONNECTED)) {
        rc = ESP_ERR_INVALID_STATE;
    } else if (dir == ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT) {
        if (!s->rx_path) {
            rc = ESP_ERR_INVALID_STATE;
        } else {
            s->rx_path = false;
        }
    } else {
        if (!s->tx_path) {
            rc = ESP_ERR_INVALID_STATE;
        } else {
            s->tx_path = false;
        }
    }
    portEXIT_CRITICAL(&cig_lock);
    return rc;
}

static esp_err_t finish_cig_disconnect(esp_ble_iso_chan_t *chan, uint8_t reason)
{
    portENTER_CRITICAL(&cig_lock);
    cig_slot_t *s = find_slot(chan);
    if (!s || (chan->state != BT_ISO_STATE_CONNECTED &&
               chan->state != BT_ISO_STATE_CONNECTING)) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_STATE;
    }
    s->tx_head = 0u;
    s->tx_tail = 0u;
    s->has_tx_sync = false;
    s->conn.state = BT_CONN_DISCONNECT_COMPLETE;
    chan->state = BT_ISO_STATE_DISCONNECTED;
    void (*disc_cb)(esp_ble_iso_chan_t *, uint8_t) = chan->ops ? chan->ops->disconnected : NULL;
    portEXIT_CRITICAL(&cig_lock);

    if (disc_cb) {
        disc_cb(chan, reason);
    }
    return ESP_OK;
}

esp_err_t c3_native_iso_cig_disconnect(esp_ble_iso_chan_t *chan)
{
    if (!chan) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    void (*disc_rf)(esp_ble_iso_chan_t *) = NULL;
    portENTER_CRITICAL(&cig_lock);
    disc_rf = cig_rf_ops.on_cis_disconnect;
    portEXIT_CRITICAL(&cig_lock);
    if (disc_rf) {
        disc_rf(chan);
    }
    return finish_cig_disconnect(chan, BT_HCI_ERR_LOCALHOST_TERM_CONN);
}

void c3_native_iso_cig_remote_disconnect(esp_ble_iso_chan_t *chan, uint8_t reason)
{
    if (!chan || !in_task_ctx()) {
        return;
    }
    (void)finish_cig_disconnect(chan, reason);
}

esp_err_t c3_native_iso_cig_established(esp_ble_iso_chan_t *chan)
{
    if (!chan) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&cig_lock);
    cig_slot_t *s = find_slot(chan);
    if (!s || chan->state != BT_ISO_STATE_CONNECTING) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_STATE;
    }
    s->conn.state = BT_CONN_CONNECTED;
    chan->state = BT_ISO_STATE_CONNECTED;
    void (*conn_cb)(esp_ble_iso_chan_t *) = chan->ops ? chan->ops->connected : NULL;
    portEXIT_CRITICAL(&cig_lock);

    if (conn_cb) {
        conn_cb(chan);
    }
    return ESP_OK;
}

esp_err_t c3_native_iso_cig_send(esp_ble_iso_chan_t *chan,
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

    portENTER_CRITICAL(&cig_lock);
    cig_slot_t *s = find_slot(chan);
    if (!s || chan->state != BT_ISO_STATE_CONNECTED ||
        !s->conn.iso.info.can_send || !s->tx_path) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_STATE;
    }
    uint16_t max_sdu = (chan->qos && chan->qos->tx) ? chan->qos->tx->sdu : 0u;
    if (sdu_len > C3_NATIVE_ISO_MAX_TX_SDU || (max_sdu > 0u && sdu_len > max_sdu)) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_SIZE;
    }
    if ((s->tx_head - s->tx_tail) >= C3_NATIVE_ISO_TX_RING_CAP) {
        portEXIT_CRITICAL(&cig_lock);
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
    void (*queued_cb)(esp_ble_iso_chan_t *) = cig_rf_ops.on_sdu_queued;
    portEXIT_CRITICAL(&cig_lock);
    if (queued_cb) {
        queued_cb(chan);
    }
    return ESP_OK;
}

esp_err_t c3_native_iso_cig_get_tx_sync(esp_ble_iso_chan_t *chan,
                                        esp_ble_iso_tx_info_t *info)
{
    if (!chan || !info) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&cig_lock);
    cig_slot_t *s = find_slot(chan);
    if (!s || chan->state != BT_ISO_STATE_CONNECTED || !s->has_tx_sync) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_STATE;
    }
    *info = s->tx_sync;
    portEXIT_CRITICAL(&cig_lock);
    return ESP_OK;
}

bool c3_native_iso_cig_tx_pop(esp_ble_iso_chan_t *chan,
                              c3_native_iso_tx_sdu_t *out)
{
    if (!chan || !out) {
        return false;
    }
    portENTER_CRITICAL(&cig_lock);
    cig_slot_t *s = find_slot(chan);
    bool popped = false;
    if (s && s->tx_head != s->tx_tail) {
        *out = s->tx_ring[s->tx_tail % C3_NATIVE_ISO_TX_RING_CAP];
        ++s->tx_tail;
        popped = true;
    }
    portEXIT_CRITICAL(&cig_lock);
    return popped;
}

esp_err_t c3_native_iso_cig_tx_complete(esp_ble_iso_chan_t *chan,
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
    portENTER_CRITICAL(&cig_lock);
    cig_slot_t *s = find_slot(chan);
    if (!s || chan->state != BT_ISO_STATE_CONNECTED) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_STATE;
    }
    s->tx_sync = (esp_ble_iso_tx_info_t){
        .ts = anchor_ts_us,
        .offset = offset_us,
        .seq_num = seq_num,
    };
    s->has_tx_sync = true;
    void (*sent_cb)(esp_ble_iso_chan_t *, void *) = chan->ops ? chan->ops->sent : NULL;
    portEXIT_CRITICAL(&cig_lock);

    if (sent_cb) {
        sent_cb(chan, NULL);
    }
    return ESP_OK;
}

esp_err_t c3_native_iso_cig_deliver_rx(esp_ble_iso_chan_t *chan,
                                       uint16_t seq_num,
                                       uint32_t ts_us,
                                       bool valid,
                                       bool ts_valid,
                                       const uint8_t *data,
                                       uint16_t len)
{
    if (!chan || (valid && !data && len)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&cig_lock);
    cig_slot_t *s = find_slot(chan);
    if (!s || chan->state != BT_ISO_STATE_CONNECTED) {
        portEXIT_CRITICAL(&cig_lock);
        return ESP_ERR_INVALID_STATE;
    }
    bool deliver = s->rx_path && chan->ops && chan->ops->recv;
    void (*recv_cb)(esp_ble_iso_chan_t *, const esp_ble_iso_recv_info_t *, const uint8_t *, uint16_t) =
        deliver ? chan->ops->recv : NULL;
    portEXIT_CRITICAL(&cig_lock);

    if (recv_cb) {
        const esp_ble_iso_recv_info_t info = {
            .ts = ts_valid ? ts_us : 0u,
            .seq_num = seq_num,
            .flags = (valid ? BT_ISO_FLAGS_VALID : BT_ISO_FLAGS_LOST) |
                     (ts_valid ? ESP_BLE_ISO_FLAGS_TS : 0u),
        };
        recv_cb(chan, &info, valid ? data : NULL, valid ? len : 0u);
    }
    return ESP_OK;
}

void c3_native_iso_cig_reset_all(void)
{
    portENTER_CRITICAL(&cig_lock);
    for (unsigned i = 0u; i < C3_NATIVE_ISO_CIG_MAX_CIS; ++i) {
        if (slots[i].in_use && slots[i].chan) {
            slots[i].chan->iso = NULL;
            slots[i].chan->state = BT_ISO_STATE_DISCONNECTED;
        }
        memset(&slots[i], 0, sizeof(slots[i]));
    }
    memset(&active_cig, 0, sizeof(active_cig));
    active_cig.state = BT_ISO_CIG_STATE_IDLE;
    memset(&cig_rf_ops, 0, sizeof(cig_rf_ops));
    portEXIT_CRITICAL(&cig_lock);
}
