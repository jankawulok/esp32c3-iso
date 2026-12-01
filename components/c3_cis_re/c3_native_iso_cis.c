#include "c3_native_iso_cis.h"
#include "c3_native_iso_cig.h"
#include "c3_native_iso_broadcaster.h"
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
    uint16_t acl_handle;
    esp_ble_iso_chan_t *chan;
    struct bt_conn conn;
    c3_native_iso_cis_params_t params;
    esp_ble_iso_tx_info_t tx_sync;
    c3_native_iso_tx_sdu_t tx_ring[C3_NATIVE_ISO_TX_RING_CAP];
    unsigned tx_head;
    unsigned tx_tail;
} cis_slot_t;

static portMUX_TYPE cis_lock = portMUX_INITIALIZER_UNLOCKED;
static esp_ble_iso_server_t *active_server;
static cis_slot_t slots[C3_NATIVE_ISO_CIS_MAX_CHANS];
static c3_native_iso_cis_disc_cb_t disc_hook;
static void *disc_hook_ctx;

static bool in_task_ctx(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() != NULL;
}

static cis_slot_t *find_slot(const esp_ble_iso_chan_t *chan)
{
    if (!chan) {
        return NULL;
    }
    for (unsigned i = 0u; i < C3_NATIVE_ISO_CIS_MAX_CHANS; ++i) {
        if (slots[i].in_use && slots[i].chan == chan) {
            return &slots[i];
        }
    }
    return NULL;
}

static cis_slot_t *alloc_slot(void)
{
    for (unsigned i = 0u; i < C3_NATIVE_ISO_CIS_MAX_CHANS; ++i) {
        if (!slots[i].in_use) {
            memset(&slots[i], 0, sizeof(slots[i]));
            slots[i].in_use = true;
            return &slots[i];
        }
    }
    return NULL;
}

bool c3_native_iso_cis_owns(const esp_ble_iso_chan_t *chan)
{
    portENTER_CRITICAL(&cis_lock);
    bool owned = (find_slot(chan) != NULL);
    portEXIT_CRITICAL(&cis_lock);
    return owned;
}

void c3_native_iso_cis_set_disconnect_hook(c3_native_iso_cis_disc_cb_t cb, void *ctx)
{
    portENTER_CRITICAL(&cis_lock);
    disc_hook = cb;
    disc_hook_ctx = ctx;
    portEXIT_CRITICAL(&cis_lock);
}

void c3_native_iso_cis_reset_all(void)
{
    portENTER_CRITICAL(&cis_lock);
    for (unsigned i = 0u; i < C3_NATIVE_ISO_CIS_MAX_CHANS; ++i) {
        if (slots[i].in_use && slots[i].chan) {
            slots[i].chan->iso = NULL;
            slots[i].chan->state = BT_ISO_STATE_DISCONNECTED;
        }
        memset(&slots[i], 0, sizeof(slots[i]));
    }
    active_server = NULL;
    disc_hook = NULL;
    disc_hook_ctx = NULL;
    portEXIT_CRITICAL(&cis_lock);
}

esp_err_t esp_ble_iso_server_register(esp_ble_iso_server_t *server)
{
    if (!server || !server->accept) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&cis_lock);
    esp_err_t rc = active_server ? ESP_ERR_INVALID_STATE : ESP_OK;
    if (rc == ESP_OK) {
        active_server = server;
    }
    portEXIT_CRITICAL(&cis_lock);
    return rc;
}

esp_err_t esp_ble_iso_server_unregister(esp_ble_iso_server_t *server)
{
    if (!server) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&cis_lock);
    esp_err_t rc = ESP_OK;
    if (active_server != server) {
        rc = ESP_ERR_NOT_FOUND;
    } else {
        for (unsigned i = 0u; i < C3_NATIVE_ISO_CIS_MAX_CHANS; ++i) {
            if (slots[i].in_use) {
                rc = ESP_ERR_INVALID_STATE;
                break;
            }
        }
        if (rc == ESP_OK) {
            active_server = NULL;
        }
    }
    portEXIT_CRITICAL(&cis_lock);
    return rc;
}

esp_err_t c3_native_iso_cis_incoming_req(uint16_t acl_handle,
                                         const c3_native_iso_cis_params_t *params,
                                         esp_ble_iso_chan_t **out_chan)
{
    if (!params) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&cis_lock);
    esp_ble_iso_server_t *srv = active_server;
    portEXIT_CRITICAL(&cis_lock);
    if (!srv || !srv->accept) {
        return ESP_ERR_NOT_FOUND;
    }

    struct bt_conn acl_conn = {
        .handle = acl_handle,
        .type = BT_CONN_TYPE_LE,
        .state = BT_CONN_CONNECTED,
    };
    const esp_ble_iso_accept_info_t accept_info = {
        .acl = &acl_conn,
        .cig_id = params->cig_id,
        .cis_id = params->cis_id,
    };
    esp_ble_iso_chan_t *chan = NULL;
    int accept_rc = srv->accept(&accept_info, &chan);
    if (accept_rc != 0 || !chan) {
        return ESP_FAIL;
    }
    if (!chan->ops || !chan->qos || chan->iso || chan->state != BT_ISO_STATE_DISCONNECTED) {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&cis_lock);
    if (find_slot(chan) != NULL) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_INVALID_STATE;
    }
    cis_slot_t *s = alloc_slot();
    if (!s) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_NO_MEM;
    }

    s->acl_handle = acl_handle;
    s->chan = chan;
    s->params = *params;
    bool can_recv = (params->c_to_p.max_pdu > 0u) && (chan->qos->rx != NULL);
    bool can_send = (params->p_to_c.max_pdu > 0u) && (chan->qos->tx != NULL);

    s->conn = (struct bt_conn){
        .handle = (uint16_t)(0x0100u + (unsigned)(s - slots)),
        .type = BT_CONN_TYPE_ISO,
        .state = BT_CONN_CONNECTED,
        .iso = {
            .chan = chan,
            .info = {
                .type = BT_ISO_CHAN_TYPE_PERIPHERAL,
                .iso_interval = params->iso_interval,
                .max_subevent = params->max_subevent,
                .can_send = can_send,
                .can_recv = can_recv,
                .unicast = {
                    .cig_id = params->cig_id,
                    .cis_id = params->cis_id,
                    .cig_sync_delay = params->cig_sync_delay_us,
                    .cis_sync_delay = params->cis_sync_delay_us,
                    .subinterval = params->subinterval_us,
                    .central = {
                        .latency = params->c_to_p.latency_us,
                        .flush_timeout = params->c_to_p.flush_timeout,
                        .max_pdu = params->c_to_p.max_pdu,
                        .phy = params->c_to_p.phy,
                        .bn = params->c_to_p.bn,
                        .max_sdu = params->c_to_p.max_sdu,
                        .sdu_interval = params->c_to_p.sdu_interval_us,
                    },
                    .peripheral = {
                        .latency = params->p_to_c.latency_us,
                        .flush_timeout = params->p_to_c.flush_timeout,
                        .max_pdu = params->p_to_c.max_pdu,
                        .phy = params->p_to_c.phy,
                        .bn = params->p_to_c.bn,
                        .max_sdu = params->p_to_c.max_sdu,
                        .sdu_interval = params->p_to_c.sdu_interval_us,
                    },
                },
            },
        },
    };
    chan->iso = &s->conn;
    chan->state = BT_ISO_STATE_CONNECTING;
    portEXIT_CRITICAL(&cis_lock);

    if (out_chan) {
        *out_chan = chan;
    }
    return ESP_OK;
}

esp_err_t c3_native_iso_cis_established(esp_ble_iso_chan_t *chan)
{
    if (!chan) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&cis_lock);
    cis_slot_t *s = find_slot(chan);
    if (!s || chan->state != BT_ISO_STATE_CONNECTING) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_INVALID_STATE;
    }
    chan->state = BT_ISO_STATE_CONNECTED;
    void (*connected_cb)(esp_ble_iso_chan_t *) = chan->ops ? chan->ops->connected : NULL;
    portEXIT_CRITICAL(&cis_lock);

    if (connected_cb) {
        connected_cb(chan);
    }
    return ESP_OK;
}

esp_err_t c3_native_iso_cis_get_info(const esp_ble_iso_chan_t *chan,
                                     esp_ble_iso_info_t *out)
{
    if (!chan || !out) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&cis_lock);
    cis_slot_t *s = find_slot(chan);
    if (!s) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_INVALID_STATE;
    }
    *out = s->conn.iso.info;
    portEXIT_CRITICAL(&cis_lock);
    return ESP_OK;
}

esp_err_t c3_native_iso_cis_setup_data_path(const esp_ble_iso_chan_t *chan,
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

    portENTER_CRITICAL(&cis_lock);
    cis_slot_t *s = find_slot(chan);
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
    portEXIT_CRITICAL(&cis_lock);
    return rc;
}

esp_err_t c3_native_iso_cis_remove_data_path(const esp_ble_iso_chan_t *chan,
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

    portENTER_CRITICAL(&cis_lock);
    cis_slot_t *s = find_slot(chan);
    esp_err_t rc = ESP_OK;
    if (!s || chan->state != BT_ISO_STATE_CONNECTED) {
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
    portEXIT_CRITICAL(&cis_lock);
    return rc;
}

static void finish_disconnect(esp_ble_iso_chan_t *chan, uint8_t reason, bool invoke_hook)
{
    portENTER_CRITICAL(&cis_lock);
    cis_slot_t *s = find_slot(chan);
    if (!s) {
        portEXIT_CRITICAL(&cis_lock);
        return;
    }
    s->rx_path = false;
    s->tx_path = false;
    s->tx_head = 0u;
    s->tx_tail = 0u;
    s->conn.state = BT_CONN_DISCONNECT_COMPLETE;
    chan->state = BT_ISO_STATE_DISCONNECTED;
    uint16_t acl_handle = s->acl_handle;
    c3_native_iso_cis_disc_cb_t hook = invoke_hook ? disc_hook : NULL;
    void *hook_ctx = disc_hook_ctx;
    void (*disc_cb)(esp_ble_iso_chan_t *, uint8_t) = chan->ops ? chan->ops->disconnected : NULL;
    portEXIT_CRITICAL(&cis_lock);

    if (hook) {
        hook(chan, acl_handle, reason, hook_ctx);
    }
    if (disc_cb) {
        disc_cb(chan, reason);
    }

    portENTER_CRITICAL(&cis_lock);
    s = find_slot(chan);
    if (s) {
        if (chan->iso == &s->conn) {
            chan->iso = NULL;
        }
        memset(s, 0, sizeof(*s));
    }
    portEXIT_CRITICAL(&cis_lock);
}

esp_err_t esp_ble_iso_chan_disconnect(esp_ble_iso_chan_t *chan)
{
    if (!chan) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (c3_native_iso_cig_owns(chan)) {
        return c3_native_iso_cig_disconnect(chan);
    }
    portENTER_CRITICAL(&cis_lock);
    cis_slot_t *s = find_slot(chan);
    if (!s) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (chan->state != BT_ISO_STATE_CONNECTED) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_INVALID_STATE;
    }
    portEXIT_CRITICAL(&cis_lock);

    finish_disconnect(chan, BT_HCI_ERR_LOCALHOST_TERM_CONN, true);
    return ESP_OK;
}

void c3_native_iso_cis_remote_disconnect(esp_ble_iso_chan_t *chan, uint8_t reason)
{
    if (!chan || !in_task_ctx()) {
        return;
    }
    finish_disconnect(chan, reason, false);
}

static esp_err_t queue_tx_sdu(esp_ble_iso_chan_t *chan,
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

    portENTER_CRITICAL(&cis_lock);
    cis_slot_t *s = find_slot(chan);
    if (!s) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (chan->state != BT_ISO_STATE_CONNECTED || !s->conn.iso.info.can_send || !s->tx_path) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_INVALID_STATE;
    }
    uint16_t max_sdu = s->params.p_to_c.max_sdu;
    if (sdu_len > C3_NATIVE_ISO_MAX_TX_SDU || (max_sdu > 0u && sdu_len > max_sdu)) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_INVALID_SIZE;
    }
    if ((s->tx_head - s->tx_tail) >= C3_NATIVE_ISO_TX_RING_CAP) {
        portEXIT_CRITICAL(&cis_lock);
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
    portEXIT_CRITICAL(&cis_lock);
    return ESP_OK;
}

esp_err_t esp_ble_iso_chan_send(esp_ble_iso_chan_t *chan,
                                const uint8_t *sdu,
                                uint16_t sdu_len,
                                uint16_t seq_num)
{
    if (c3_native_iso_cig_owns(chan)) {
        return c3_native_iso_cig_send(chan, sdu, sdu_len, seq_num, false, 0u);
    }
    if (c3_native_iso_broadcaster_owns_chan(chan)) {
        return c3_native_iso_broadcaster_send(chan, sdu, sdu_len, seq_num, false, 0u);
    }
    return queue_tx_sdu(chan, sdu, sdu_len, seq_num, false, 0u);
}

esp_err_t esp_ble_iso_chan_send_ts(esp_ble_iso_chan_t *chan,
                                   const uint8_t *sdu,
                                   uint16_t sdu_len,
                                   uint16_t seq_num,
                                   uint32_t ts)
{
    if (c3_native_iso_cig_owns(chan)) {
        return c3_native_iso_cig_send(chan, sdu, sdu_len, seq_num, true, ts);
    }
    if (c3_native_iso_broadcaster_owns_chan(chan)) {
        return c3_native_iso_broadcaster_send(chan, sdu, sdu_len, seq_num, true, ts);
    }
    return queue_tx_sdu(chan, sdu, sdu_len, seq_num, true, ts);
}

esp_err_t esp_ble_iso_chan_get_tx_sync(esp_ble_iso_chan_t *chan,
                                       esp_ble_iso_tx_info_t *info)
{
    if (!chan || !info) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (c3_native_iso_cig_owns(chan)) {
        return c3_native_iso_cig_get_tx_sync(chan, info);
    }
    if (c3_native_iso_broadcaster_owns_chan(chan)) {
        return c3_native_iso_broadcaster_get_tx_sync(chan, info);
    }
    portENTER_CRITICAL(&cis_lock);
    cis_slot_t *s = find_slot(chan);
    if (!s) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (chan->state != BT_ISO_STATE_CONNECTED || !s->has_tx_sync) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_INVALID_STATE;
    }
    *info = s->tx_sync;
    portEXIT_CRITICAL(&cis_lock);
    return ESP_OK;
}

bool c3_native_iso_cis_tx_pop(esp_ble_iso_chan_t *chan, c3_native_iso_tx_sdu_t *out)
{
    if (!chan || !out) {
        return false;
    }
    portENTER_CRITICAL(&cis_lock);
    cis_slot_t *s = find_slot(chan);
    bool popped = false;
    if (s && s->tx_head != s->tx_tail) {
        *out = s->tx_ring[s->tx_tail % C3_NATIVE_ISO_TX_RING_CAP];
        ++s->tx_tail;
        popped = true;
    }
    portEXIT_CRITICAL(&cis_lock);
    return popped;
}

esp_err_t c3_native_iso_cis_tx_complete(esp_ble_iso_chan_t *chan,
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
    portENTER_CRITICAL(&cis_lock);
    cis_slot_t *s = find_slot(chan);
    if (!s || chan->state != BT_ISO_STATE_CONNECTED) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_INVALID_STATE;
    }
    s->tx_sync = (esp_ble_iso_tx_info_t){
        .ts = anchor_ts_us,
        .offset = offset_us,
        .seq_num = seq_num,
    };
    s->has_tx_sync = true;
    void (*sent_cb)(esp_ble_iso_chan_t *, void *) = chan->ops ? chan->ops->sent : NULL;
    portEXIT_CRITICAL(&cis_lock);

    if (sent_cb) {
        sent_cb(chan, NULL);
    }
    return ESP_OK;
}

esp_err_t c3_native_iso_cis_deliver_rx(esp_ble_iso_chan_t *chan,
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
    portENTER_CRITICAL(&cis_lock);
    cis_slot_t *s = find_slot(chan);
    if (!s || chan->state != BT_ISO_STATE_CONNECTED) {
        portEXIT_CRITICAL(&cis_lock);
        return ESP_ERR_INVALID_STATE;
    }
    bool deliver = s->rx_path && chan->ops && chan->ops->recv;
    void (*recv_cb)(esp_ble_iso_chan_t *, const esp_ble_iso_recv_info_t *, const uint8_t *, uint16_t) =
        deliver ? chan->ops->recv : NULL;
    portEXIT_CRITICAL(&cis_lock);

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
