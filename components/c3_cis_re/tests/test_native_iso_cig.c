#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "freertos/task.h"
#include "c3_native_iso_cig.h"

static int owner = 1;
TaskHandle_t xTaskGetCurrentTaskHandle(void) { return &owner; }
int xPortInIsrContext(void) { return 0; }
void vTaskDelay(TickType_t ticks) { (void)ticks; }
int64_t esp_timer_get_time(void) { return 1000; }

static esp_ble_iso_chan_t cis_chans[3];
static unsigned conn_cnt, disc_cnt, recv_cnt, sent_cnt;
static uint8_t last_disc_reason;
static uint16_t last_rx_seq;
static uint8_t last_rx_data[8];

static void on_connected(esp_ble_iso_chan_t *c)
{
    (void)c;
    ++conn_cnt;
}

static void on_disconnected(esp_ble_iso_chan_t *c, uint8_t reason)
{
    esp_ble_iso_info_t info;
    assert(esp_ble_iso_chan_get_info(c, &info) == ESP_OK);
    assert(info.type == BT_ISO_CHAN_TYPE_CENTRAL);
    last_disc_reason = reason;
    ++disc_cnt;
}

static void on_recv(esp_ble_iso_chan_t *c,
                    const esp_ble_iso_recv_info_t *info,
                    const uint8_t *data,
                    uint16_t len)
{
    (void)c;
    assert(info && data && len <= sizeof(last_rx_data));
    last_rx_seq = info->seq_num;
    memcpy(last_rx_data, data, len);
    ++recv_cnt;
}

static void on_sent(esp_ble_iso_chan_t *c, void *user_data)
{
    (void)c;
    (void)user_data;
    ++sent_cnt;
}

int main(void)
{
    c3_native_iso_cig_reset_all();

    esp_ble_iso_chan_io_qos_t tx_qos = {.sdu = 100u, .phy = ESP_BLE_ISO_PHY_2M, .burst_number = 1u};
    esp_ble_iso_chan_io_qos_t rx_qos = {.sdu = 120u, .phy = ESP_BLE_ISO_PHY_2M, .burst_number = 1u};
    esp_ble_iso_chan_qos_t qos = {.tx = &tx_qos, .rx = &rx_qos, .num_subevents = 3u};
    esp_ble_iso_chan_ops_t ops = {
        .connected = on_connected,
        .disconnected = on_disconnected,
        .recv = on_recv,
        .sent = on_sent,
    };
    for (unsigned i = 0u; i < 3u; ++i) {
        cis_chans[i] = (esp_ble_iso_chan_t){.qos = &qos, .ops = &ops};
    }

    esp_ble_iso_chan_t *list1[] = {&cis_chans[0]};
    esp_ble_iso_chan_t *list2[] = {&cis_chans[0], &cis_chans[1]};
    esp_ble_iso_chan_t *list_other[] = {&cis_chans[1]};
    esp_ble_iso_chan_t *list3[] = {&cis_chans[0], &cis_chans[1], &cis_chans[2]};

    esp_ble_iso_cig_param_t param = {
        .cis_channels = list3,
        .num_cis = 3u,
        .c_to_p_interval = 10000u,
        .p_to_c_interval = 10000u,
        .c_to_p_latency = 10u,
        .p_to_c_latency = 10u,
        .sca = ESP_BLE_ISO_SCA_31_50,
        .packing = ESP_BLE_ISO_PACKING_SEQUENTIAL,
        .framing = ESP_BLE_ISO_FRAMING_UNFRAMED,
        .c_to_p_ft = 1u,
        .p_to_c_ft = 1u,
        .iso_interval = 8u,
    };
    esp_ble_iso_cig_t *cig = NULL;
    assert(esp_ble_iso_cig_create(NULL, &cig) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_iso_cig_create(&param, NULL) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_iso_cig_create(&param, &cig) == ESP_ERR_NOT_SUPPORTED);

    param.cis_channels = list1;
    param.num_cis = 1u;
    assert(esp_ble_iso_cig_create(&param, &cig) == ESP_OK && cig != NULL);
    assert(esp_ble_iso_cig_create(&param, &cig) == ESP_ERR_INVALID_STATE);

    /* Reconfigure: removing cis[0] must fail; adding cis[1] must succeed */
    param.cis_channels = list_other;
    param.num_cis = 1u;
    assert(esp_ble_iso_cig_reconfigure(cig, &param) == ESP_ERR_INVALID_ARG);

    param.cis_channels = list2;
    param.num_cis = 2u;
    assert(esp_ble_iso_cig_reconfigure(cig, &param) == ESP_OK);

    struct bt_conn acl = {.handle = 0x0022u, .type = BT_CONN_TYPE_LE, .state = BT_CONN_CONNECTED};
    esp_ble_iso_connect_param_t conn_params[2] = {
        {.iso_chan = &cis_chans[0], .acl = &acl},
        {.iso_chan = &cis_chans[1], .acl = &acl},
    };
    assert(esp_ble_iso_chan_connect(NULL, 0x0022u, 1u) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_iso_chan_connect(conn_params, 0x0022u, 0u) == ESP_ERR_INVALID_ARG);

    /* Connect first CIS, cancel pending CONNECTING via chan_disconnect, then reconnect both */
    assert(esp_ble_iso_chan_connect(conn_params, 0x0022u, 1u) == ESP_OK);
    assert(cis_chans[0].state == BT_ISO_STATE_CONNECTING);
    assert(esp_ble_iso_cig_reconfigure(cig, &param) == ESP_ERR_INVALID_STATE);
    assert(esp_ble_iso_chan_disconnect(&cis_chans[0]) == ESP_OK);
    assert(disc_cnt == 1u && cis_chans[0].state == BT_ISO_STATE_DISCONNECTED);

    assert(esp_ble_iso_chan_connect(conn_params, 0x0022u, 2u) == ESP_OK);
    assert(cis_chans[0].state == BT_ISO_STATE_CONNECTING &&
           cis_chans[1].state == BT_ISO_STATE_CONNECTING);
    assert(c3_native_iso_cig_established(&cis_chans[0]) == ESP_OK);
    assert(c3_native_iso_cig_established(&cis_chans[1]) == ESP_OK);
    assert(conn_cnt == 2u);
    assert(cis_chans[0].state == BT_ISO_STATE_CONNECTED &&
           cis_chans[1].state == BT_ISO_STATE_CONNECTED);

    /* Cannot terminate CIG while CIS is connected */
    assert(esp_ble_iso_cig_terminate(cig) == ESP_ERR_INVALID_STATE);

    esp_ble_iso_info_t info;
    assert(esp_ble_iso_chan_get_info(&cis_chans[1], &info) == ESP_OK);
    assert(info.type == BT_ISO_CHAN_TYPE_CENTRAL && info.can_send && info.can_recv);
    assert(info.unicast.cis_id == 1u);

    /* Bidirectional data paths + RX + TX */
    const esp_ble_iso_chan_path_t path = {
        .pid = ESP_BLE_ISO_DATA_PATH_HCI,
        .format = ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT,
    };
    assert(esp_ble_iso_setup_data_path(&cis_chans[0], ESP_BLE_ISO_DATA_PATH_DIR_INPUT, &path) == ESP_OK);
    assert(esp_ble_iso_setup_data_path(&cis_chans[0], ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT, &path) == ESP_OK);

    const uint8_t rx_buf[4] = {0x11, 0x22, 0x33, 0x44};
    assert(c3_native_iso_cig_deliver_rx(&cis_chans[0], 12u, 80000u, true, true, rx_buf, 4u) == ESP_OK);
    assert(recv_cnt == 1u && last_rx_seq == 12u && last_rx_data[2] == 0x33);

    const uint8_t tx_buf[4] = {0xAA, 0xBB, 0xCC, 0xDD};
    assert(esp_ble_iso_chan_send(&cis_chans[0], tx_buf, 101u, 1u) == ESP_ERR_INVALID_SIZE);
    for (uint16_t k = 0u; k < C3_NATIVE_ISO_TX_RING_CAP; ++k) {
        if (k == 0u) {
            assert(esp_ble_iso_chan_send_ts(&cis_chans[0], tx_buf, 4u, k, 41000u) == ESP_OK);
        } else {
            assert(esp_ble_iso_chan_send(&cis_chans[0], tx_buf, 4u, k) == ESP_OK);
        }
    }
    assert(esp_ble_iso_chan_send(&cis_chans[0], tx_buf, 4u, 99u) == ESP_ERR_NO_MEM);

    c3_native_iso_tx_sdu_t popped;
    assert(c3_native_iso_cig_tx_pop(&cis_chans[0], &popped));
    assert(popped.has_ts && popped.ts_us == 41000u && popped.seq_num == 0u);
    assert(c3_native_iso_cig_tx_complete(&cis_chans[0], 0u, 51000u, 300u) == ESP_OK);
    assert(sent_cnt == 1u);

    esp_ble_iso_tx_info_t tx_sync;
    assert(esp_ble_iso_chan_get_tx_sync(&cis_chans[0], &tx_sync) == ESP_OK);
    assert(tx_sync.ts == 51000u && tx_sync.offset == 300u && tx_sync.seq_num == 0u);

    /* Disconnect both CIS channels */
    assert(esp_ble_iso_chan_disconnect(&cis_chans[0]) == ESP_OK);
    c3_native_iso_cig_remote_disconnect(&cis_chans[1], 0x13u);
    assert(disc_cnt == 3u && last_disc_reason == 0x13u);

    /* Core Spec 7.7.5: Central data path persists after disconnect until removed or cig_terminate */
    assert(esp_ble_iso_remove_data_path(&cis_chans[0], ESP_BLE_ISO_DATA_PATH_DIR_INPUT) == ESP_OK);
    assert(esp_ble_iso_remove_data_path(&cis_chans[0], ESP_BLE_ISO_DATA_PATH_DIR_INPUT) ==
           ESP_ERR_INVALID_STATE);

    /* Terminate CIG clears remaining paths and allows reuse */
    assert(esp_ble_iso_cig_terminate(cig) == ESP_OK);
    assert(cis_chans[0].iso == NULL && cis_chans[1].iso == NULL);
    assert(esp_ble_iso_cig_terminate(cig) == ESP_ERR_INVALID_STATE);

    assert(esp_ble_iso_cig_create(&param, &cig) == ESP_OK);
    assert(esp_ble_iso_cig_terminate(cig) == ESP_OK);

    c3_native_iso_cig_reset_all();
    puts("Native ISO CIG central: PASS");
    return 0;
}
