#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "freertos/task.h"
#include "c3_native_iso_broadcaster.h"

static int owner = 1;
TaskHandle_t xTaskGetCurrentTaskHandle(void) { return &owner; }
int xPortInIsrContext(void) { return 0; }
void vTaskDelay(TickType_t ticks) { (void)ticks; }
int64_t esp_timer_get_time(void) { return 1000; }

static esp_ble_iso_chan_t chans[3];
static esp_ble_iso_big_t *active_big;
static unsigned conn_cnt, disc_cnt, sent_cnt, big_start_cnt, big_stop_cnt;
static uint8_t last_disc_reason;

static void on_connected(esp_ble_iso_chan_t *ch)
{
    (void)ch;
    ++conn_cnt;
}

static void on_disconnected(esp_ble_iso_chan_t *ch, uint8_t reason)
{
    esp_ble_iso_info_t info;
    assert(esp_ble_iso_chan_get_info(ch, &info) == ESP_OK);
    assert(info.type == BT_ISO_CHAN_TYPE_BROADCASTER);
    last_disc_reason = reason;
    ++disc_cnt;
}

static void on_sent(esp_ble_iso_chan_t *ch, void *user_data)
{
    (void)ch;
    (void)user_data;
    ++sent_cnt;
}

static void on_big_started(esp_ble_iso_big_t *big)
{
    assert(big == active_big);
    ++big_start_cnt;
}

static void on_big_stopped(esp_ble_iso_big_t *big, uint8_t reason)
{
    (void)big;
    assert(reason == BT_HCI_ERR_LOCALHOST_TERM_CONN);
    ++big_stop_cnt;
}

int main(void)
{
    c3_native_iso_broadcaster_reset_all();

    static esp_ble_iso_big_cb_t big_cb = {
        .started = on_big_started,
        .stopped = on_big_stopped,
    };
    assert(esp_ble_iso_big_register_cb(&big_cb) == ESP_OK);

    /* Extended advertising handle add/duplicate/table-full/delete checks */
    assert(esp_ble_iso_big_ext_adv_add(NULL) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_iso_big_ext_adv_delete(NULL) == ESP_ERR_INVALID_ARG);

    for (uint8_t h = 0u; h < C3_NATIVE_ISO_MAX_EXT_ADV; ++h) {
        esp_ble_iso_ext_adv_info_t adv = {.adv_handle = h};
        assert(esp_ble_iso_big_ext_adv_add(&adv) == ESP_OK);
    }
    esp_ble_iso_ext_adv_info_t dup = {.adv_handle = 0u};
    esp_ble_iso_ext_adv_info_t extra = {.adv_handle = 9u};
    assert(esp_ble_iso_big_ext_adv_add(&dup) == ESP_ERR_INVALID_STATE);
    assert(esp_ble_iso_big_ext_adv_add(&extra) == ESP_ERR_NO_MEM);
    assert(esp_ble_iso_big_ext_adv_delete(&extra) == ESP_ERR_NOT_FOUND);
    esp_ble_iso_ext_adv_info_t del3 = {.adv_handle = 3u};
    assert(esp_ble_iso_big_ext_adv_delete(&del3) == ESP_OK);

    /* Setup broadcaster QoS (TX only) and ops */
    esp_ble_iso_chan_io_qos_t tx_qos = {
        .sdu = 120u,
        .phy = ESP_BLE_ISO_PHY_2M,
        .rtn = 2u,
        .max_pdu = 120u,
        .burst_number = 1u,
    };
    esp_ble_iso_chan_io_qos_t rx_qos = {.sdu = 120u, .phy = ESP_BLE_ISO_PHY_2M};
    esp_ble_iso_chan_qos_t bad_qos = {.rx = &rx_qos, .tx = &tx_qos};
    esp_ble_iso_chan_qos_t good_qos = {.tx = &tx_qos, .num_subevents = 3u};
    esp_ble_iso_chan_ops_t ops = {
        .connected = on_connected,
        .disconnected = on_disconnected,
        .sent = on_sent,
    };
    chans[0] = (esp_ble_iso_chan_t){.qos = &good_qos, .ops = &ops};
    chans[1] = (esp_ble_iso_chan_t){.qos = &good_qos, .ops = &ops};
    chans[2] = (esp_ble_iso_chan_t){.qos = &good_qos, .ops = &ops};

    esp_ble_iso_chan_t *list2[] = {&chans[0], &chans[1]};
    esp_ble_iso_chan_t *list3[] = {&chans[0], &chans[1], &chans[2]};
    esp_ble_iso_big_create_param_t param = {
        .bis_channels = list2,
        .num_bis = 2u,
        .interval = 10000u,
        .latency = 10u,
        .packing = ESP_BLE_ISO_PACKING_SEQUENTIAL,
        .framing = ESP_BLE_ISO_FRAMING_UNFRAMED,
        .encryption = true,
        .bcode = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16},
        .irc = 3u,
        .pto = 0u,
        .iso_interval = 8u,
    };

    /* Validation checks before create succeeds */
    assert(esp_ble_iso_big_create(0u, NULL, &active_big) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_iso_big_create(0u, &param, NULL) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_iso_big_create(9u, &param, &active_big) == ESP_ERR_NOT_FOUND);

    param.bis_channels = list3;
    param.num_bis = 3u;
    assert(esp_ble_iso_big_create(0u, &param, &active_big) == ESP_ERR_NOT_SUPPORTED);

    param.bis_channels = list2;
    param.num_bis = 2u;
    chans[1].qos = &bad_qos;
    assert(esp_ble_iso_big_create(0u, &param, &active_big) == ESP_ERR_INVALID_ARG);
    chans[1].qos = &good_qos;

    /* Create 2-BIS encrypted BIG on adv_handle 0 */
    assert(esp_ble_iso_big_create(0u, &param, &active_big) == ESP_OK && active_big != NULL);
    assert(conn_cnt == 2u && big_start_cnt == 1u);
    assert(chans[0].state == BT_ISO_STATE_CONNECTED && chans[1].state == BT_ISO_STATE_CONNECTED);

    /* Cannot delete adv_handle while BIG is active; cannot create second simultaneous BIG */
    assert(esp_ble_iso_big_ext_adv_delete(&dup) == ESP_ERR_INVALID_STATE);
    esp_ble_iso_big_t *other_big = NULL;
    assert(esp_ble_iso_big_create(1u, &param, &other_big) == ESP_ERR_INVALID_STATE);

    bool is_enc = false;
    uint8_t got_bcode[ESP_BLE_ISO_BROADCAST_CODE_SIZE] = {0};
    assert(c3_native_iso_broadcaster_get_security(&is_enc, got_bcode) && is_enc);
    assert(memcmp(got_bcode, param.bcode, sizeof(got_bcode)) == 0);

    for (unsigned i = 0u; i < 2u; ++i) {
        esp_ble_iso_info_t info;
        assert(esp_ble_iso_chan_get_info(&chans[i], &info) == ESP_OK);
        assert(info.type == BT_ISO_CHAN_TYPE_BROADCASTER);
        assert(info.can_send && !info.can_recv);
        assert(info.iso_interval == 8u && info.max_subevent == 3u);
        assert(info.broadcaster.bis_number == (uint8_t)(i + 1u));
        assert(info.broadcaster.irc == 3u && info.broadcaster.bn == 1u);
        assert(info.broadcaster.max_pdu == 120u);
    }

    /* Broadcaster only admits DIR_INPUT HCI transparent data paths */
    const esp_ble_iso_chan_path_t path = {
        .pid = ESP_BLE_ISO_DATA_PATH_HCI,
        .format = ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT,
    };
    assert(esp_ble_iso_setup_data_path(&chans[0], ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT, &path) ==
           ESP_ERR_NOT_SUPPORTED);
    assert(esp_ble_iso_setup_data_path(&chans[0], ESP_BLE_ISO_DATA_PATH_DIR_INPUT, &path) ==
           ESP_OK);
    assert(esp_ble_iso_setup_data_path(&chans[1], ESP_BLE_ISO_DATA_PATH_DIR_INPUT, &path) ==
           ESP_OK);

    /* TX queue + overflow + pop + tx_complete + tx_sync */
    const uint8_t sdu[6] = {10u, 20u, 30u, 40u, 50u, 60u};
    assert(esp_ble_iso_chan_send(&chans[0], sdu, 121u, 1u) == ESP_ERR_INVALID_SIZE);
    for (uint16_t k = 0u; k < C3_NATIVE_ISO_TX_RING_CAP; ++k) {
        if (k == 0u) {
            assert(esp_ble_iso_chan_send_ts(&chans[0], sdu, sizeof(sdu), k, 55000u) == ESP_OK);
        } else {
            assert(esp_ble_iso_chan_send(&chans[0], sdu, sizeof(sdu), k) == ESP_OK);
        }
    }
    assert(esp_ble_iso_chan_send(&chans[0], sdu, sizeof(sdu), 99u) == ESP_ERR_NO_MEM);

    c3_native_iso_tx_sdu_t popped;
    assert(c3_native_iso_broadcaster_tx_pop(&chans[0], &popped));
    assert(popped.has_ts && popped.ts_us == 55000u && popped.seq_num == 0u);
    assert(popped.length == sizeof(sdu) && memcmp(popped.data, sdu, sizeof(sdu)) == 0);

    esp_ble_iso_tx_info_t sync_info;
    assert(esp_ble_iso_chan_get_tx_sync(&chans[0], &sync_info) == ESP_ERR_INVALID_STATE);
    assert(c3_native_iso_broadcaster_tx_complete(&chans[0], 0u, 60000u, 250u) == ESP_OK);
    assert(sent_cnt == 1u);
    assert(esp_ble_iso_chan_get_tx_sync(&chans[0], &sync_info) == ESP_OK);
    assert(sync_info.ts == 60000u && sync_info.offset == 250u && sync_info.seq_num == 0u);

    /* Remove path blocks TX until re-enabled */
    assert(esp_ble_iso_remove_data_path(&chans[0], ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT) ==
           ESP_ERR_NOT_SUPPORTED);
    assert(esp_ble_iso_remove_data_path(&chans[0], ESP_BLE_ISO_DATA_PATH_DIR_INPUT) == ESP_OK);
    assert(esp_ble_iso_chan_send(&chans[0], sdu, sizeof(sdu), 10u) == ESP_ERR_INVALID_STATE);

    /* Terminate BIG: callbacks invoked, keys/state cleared, adv handle can be deleted or reused */
    assert(esp_ble_iso_big_terminate(active_big) == ESP_OK);
    assert(disc_cnt == 2u && big_stop_cnt == 1u &&
           last_disc_reason == BT_HCI_ERR_LOCALHOST_TERM_CONN);
    assert(chans[0].state == BT_ISO_STATE_DISCONNECTED && chans[0].iso == NULL);
    assert(chans[1].state == BT_ISO_STATE_DISCONNECTED && chans[1].iso == NULL);
    assert(!c3_native_iso_broadcaster_get_security(NULL, NULL));
    assert(esp_ble_iso_big_terminate(active_big) == ESP_ERR_INVALID_STATE);

    assert(esp_ble_iso_big_ext_adv_delete(&dup) == ESP_OK);

    /* Clean reuse on adv handle 1 */
    param.encryption = false;
    memset(param.bcode, 0, sizeof(param.bcode));
    param.num_bis = 1u;
    assert(esp_ble_iso_big_create(1u, &param, &active_big) == ESP_OK);
    assert(conn_cnt == 3u && big_start_cnt == 2u);
    assert(esp_ble_iso_big_terminate(active_big) == ESP_OK);
    assert(disc_cnt == 3u && big_stop_cnt == 2u);

    c3_native_iso_broadcaster_reset_all();
    puts("Native ISO BIG broadcaster: PASS");
    return 0;
}
