#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "freertos/task.h"
#include "c3_native_iso_cis.h"

static int owner = 1;
static int isr_flag = 0;
TaskHandle_t xTaskGetCurrentTaskHandle(void) { return &owner; }
int xPortInIsrContext(void) { return isr_flag; }
void vTaskDelay(TickType_t ticks) { (void)ticks; }
int64_t esp_timer_get_time(void) { return 1000; }

static esp_ble_iso_chan_t chan;
static esp_ble_iso_chan_t non_cis_chan;
static unsigned accept_calls, conn_calls, disc_calls, recv_calls, sent_calls;
static uint8_t last_disc_reason;
static uint16_t last_rx_seq;
static uint8_t last_rx_payload[8];

static int on_accept(const esp_ble_iso_accept_info_t *info, esp_ble_iso_chan_t **out)
{
    assert(info && info->acl && info->cig_id == 1u && info->cis_id == 2u);
    ++accept_calls;
    *out = &chan;
    return 0;
}

static void on_connected(esp_ble_iso_chan_t *c)
{
    assert(c == &chan);
    ++conn_calls;
}

static void on_disconnected(esp_ble_iso_chan_t *c, uint8_t reason)
{
    assert(c == &chan);
    last_disc_reason = reason;
    ++disc_calls;
    /* Channel info remains queryable inside disconnected callback */
    esp_ble_iso_info_t info;
    assert(esp_ble_iso_chan_get_info(c, &info) == ESP_OK);
    assert(info.type == BT_ISO_CHAN_TYPE_PERIPHERAL);
}

static void on_recv(esp_ble_iso_chan_t *c,
                    const esp_ble_iso_recv_info_t *info,
                    const uint8_t *data,
                    uint16_t len)
{
    assert(c == &chan && info && data && len <= sizeof(last_rx_payload));
    last_rx_seq = info->seq_num;
    memcpy(last_rx_payload, data, len);
    ++recv_calls;
}

static void on_sent(esp_ble_iso_chan_t *c, void *user_data)
{
    (void)user_data;
    assert(c == &chan);
    ++sent_calls;
}

int main(void)
{
    c3_native_iso_cis_reset_all();

    esp_ble_iso_server_t srv = {.accept = on_accept};
    assert(esp_ble_iso_server_register(NULL) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_iso_server_register(&srv) == ESP_OK);
    assert(esp_ble_iso_server_register(&srv) == ESP_ERR_INVALID_STATE);

    esp_ble_iso_chan_io_qos_t rx_qos = {.sdu = 120u, .phy = ESP_BLE_ISO_PHY_2M};
    esp_ble_iso_chan_io_qos_t tx_qos = {.sdu = 100u, .phy = ESP_BLE_ISO_PHY_2M};
    esp_ble_iso_chan_qos_t qos = {.rx = &rx_qos, .tx = &tx_qos, .num_subevents = 3u};
    esp_ble_iso_chan_ops_t ops = {
        .connected = on_connected,
        .disconnected = on_disconnected,
        .recv = on_recv,
        .sent = on_sent,
    };
    chan = (esp_ble_iso_chan_t){.qos = &qos, .ops = &ops};

    /* Non-CIS channel must return ESP_ERR_NOT_SUPPORTED for CIS/TX calls */
    esp_ble_iso_tx_info_t tx_info;
    assert(esp_ble_iso_chan_disconnect(NULL) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_iso_chan_disconnect(&non_cis_chan) == ESP_ERR_NOT_SUPPORTED);
    assert(esp_ble_iso_chan_send(&non_cis_chan, NULL, 1u, 0u) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_iso_chan_send(&non_cis_chan, NULL, 0u, 0u) == ESP_ERR_NOT_SUPPORTED);
    assert(esp_ble_iso_chan_send_ts(&non_cis_chan, NULL, 0u, 0u, 0u) == ESP_ERR_NOT_SUPPORTED);
    assert(esp_ble_iso_chan_get_tx_sync(&non_cis_chan, &tx_info) == ESP_ERR_NOT_SUPPORTED);

    c3_native_iso_cis_params_t params = {
        .cig_id = 1u,
        .cis_id = 2u,
        .max_subevent = 3u,
        .iso_interval = 8u,
        .cig_sync_delay_us = 3200u,
        .cis_sync_delay_us = 3200u,
        .subinterval_us = 2000u,
        .c_to_p = {.latency_us = 10000u, .flush_timeout = 1u, .sdu_interval_us = 10000u,
                   .max_pdu = 120u, .max_sdu = 120u, .phy = ESP_BLE_ISO_PHY_2M, .bn = 1u},
        .p_to_c = {.latency_us = 10000u, .flush_timeout = 1u, .sdu_interval_us = 10000u,
                   .max_pdu = 100u, .max_sdu = 100u, .phy = ESP_BLE_ISO_PHY_2M, .bn = 1u},
    };
    esp_ble_iso_chan_t *accepted = NULL;
    assert(c3_native_iso_cis_incoming_req(0x0012u, &params, &accepted) == ESP_OK);
    assert(accepted == &chan && accept_calls == 1u);
    assert(chan.state == BT_ISO_STATE_CONNECTING);

    /* Unregister while active fails; peripheral disconnect while CONNECTING fails */
    assert(esp_ble_iso_server_unregister(&srv) == ESP_ERR_INVALID_STATE);
    assert(esp_ble_iso_chan_disconnect(&chan) == ESP_ERR_INVALID_STATE);

    assert(c3_native_iso_cis_established(&chan) == ESP_OK);
    assert(conn_calls == 1u && chan.state == BT_ISO_STATE_CONNECTED);

    esp_ble_iso_info_t info;
    assert(esp_ble_iso_chan_get_info(&chan, &info) == ESP_OK);
    assert(info.type == BT_ISO_CHAN_TYPE_PERIPHERAL && info.can_send && info.can_recv);
    assert(info.unicast.cig_id == 1u && info.unicast.cis_id == 2u);

    const esp_ble_iso_chan_path_t path = {
        .pid = ESP_BLE_ISO_DATA_PATH_HCI,
        .format = ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT,
    };
    /* Cannot send before DIR_INPUT data path is set up */
    const uint8_t tx_buf[4] = {0xAA, 0xBB, 0xCC, 0xDD};
    assert(esp_ble_iso_chan_send(&chan, tx_buf, 4u, 7u) == ESP_ERR_INVALID_STATE);

    assert(esp_ble_iso_setup_data_path(&chan, ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT, &path) == ESP_OK);
    assert(esp_ble_iso_setup_data_path(&chan, ESP_BLE_ISO_DATA_PATH_DIR_INPUT, &path) == ESP_OK);

    /* RX delivery */
    const uint8_t rx_buf[4] = {1u, 2u, 3u, 4u};
    assert(c3_native_iso_cis_deliver_rx(&chan, 5u, 44000u, true, true, rx_buf, 4u) == ESP_OK);
    assert(recv_calls == 1u && last_rx_seq == 5u && last_rx_payload[3] == 4u);

    /* TX queue, overflow -> ESP_ERR_NO_MEM, pop, tx_complete -> sent() + get_tx_sync() */
    assert(esp_ble_iso_chan_send(&chan, tx_buf, 101u, 1u) == ESP_ERR_INVALID_SIZE);
    for (uint16_t i = 0u; i < C3_NATIVE_ISO_TX_RING_CAP; ++i) {
        if (i == 0u) {
            assert(esp_ble_iso_chan_send_ts(&chan, tx_buf, 4u, i, 99000u) == ESP_OK);
        } else {
            assert(esp_ble_iso_chan_send(&chan, tx_buf, 4u, i) == ESP_OK);
        }
    }
    assert(esp_ble_iso_chan_send(&chan, tx_buf, 4u, 99u) == ESP_ERR_NO_MEM);

    c3_native_iso_tx_sdu_t popped;
    assert(c3_native_iso_cis_tx_pop(&chan, &popped));
    assert(popped.has_ts && popped.ts_us == 99000u && popped.seq_num == 0u && popped.length == 4u);
    assert(c3_native_iso_cis_tx_complete(&chan, 0u, 100500u, 500u) == ESP_OK);
    assert(sent_calls == 1u);
    assert(esp_ble_iso_chan_get_tx_sync(&chan, &tx_info) == ESP_OK);
    assert(tx_info.ts == 100500u && tx_info.offset == 500u && tx_info.seq_num == 0u);

    /* Data path removal */
    assert(esp_ble_iso_remove_data_path(&chan, ESP_BLE_ISO_DATA_PATH_DIR_INPUT) == ESP_OK);
    assert(esp_ble_iso_chan_send(&chan, tx_buf, 4u, 10u) == ESP_ERR_INVALID_STATE);

    /* Local disconnect + unregister */
    assert(esp_ble_iso_chan_disconnect(&chan) == ESP_OK);
    assert(disc_calls == 1u && last_disc_reason == BT_HCI_ERR_LOCALHOST_TERM_CONN);
    assert(chan.state == BT_ISO_STATE_DISCONNECTED && chan.iso == NULL);
    assert(esp_ble_iso_server_unregister(&srv) == ESP_OK);

    /* ISR rejection guard */
    isr_flag = 1;
    assert(esp_ble_iso_server_register(&srv) == ESP_ERR_INVALID_STATE);
    isr_flag = 0;

    puts("Native ISO CIS server/TX: PASS");
    return 0;
}
