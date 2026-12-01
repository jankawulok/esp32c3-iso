#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "freertos/task.h"
#include "esp_ble_audio_bap_api.h"
#include "c3_native_iso_broadcaster.h"

static int owner = 1;
TaskHandle_t xTaskGetCurrentTaskHandle(void) { return &owner; }
int xPortInIsrContext(void) { return 0; }
void vTaskDelay(TickType_t ticks) { (void)ticks; }
int64_t esp_timer_get_time(void) { return 1000; }

static unsigned sent_cnt;

static void on_sent(esp_ble_iso_chan_t *ch, void *user_data)
{
    (void)ch;
    (void)user_data;
    ++sent_cnt;
}

int main(void)
{
    c3_native_iso_broadcaster_reset_all();

    esp_ble_audio_bap_stream_t stream = {0};
    esp_ble_audio_bap_stream_ops_t ops = {0};
    esp_ble_iso_tx_info_t tx_sync = {0};
    const uint8_t sdu[4] = {0x11, 0x22, 0x33, 0x44};

    /* Validation before attaching stream->iso */
    assert(esp_ble_audio_bap_stream_send(NULL, sdu, sizeof(sdu), 1u) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_stream_send(&stream, NULL, 1u, 1u) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_stream_send(&stream, sdu, sizeof(sdu), 1u) == ESP_ERR_INVALID_STATE);
    assert(esp_ble_audio_bap_stream_send_ts(&stream, sdu, sizeof(sdu), 1u, 5000u) ==
           ESP_ERR_INVALID_STATE);
    assert(esp_ble_audio_bap_stream_get_tx_sync(&stream, NULL) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_stream_get_tx_sync(&stream, &tx_sync) == ESP_ERR_INVALID_STATE);

    assert(esp_ble_audio_bap_stream_cb_register(&stream, &ops) == ESP_OK);
    assert(stream.ops == &ops);

    /* Register adv through BAP wrapper, create BIG, setup INPUT path, attach stream->iso */
    esp_ble_audio_bap_broadcast_adv_info_t adv = {.adv_handle = 2u};
    assert(esp_ble_audio_bap_broadcast_adv_add(NULL) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_broadcast_adv_add(&adv) == ESP_OK);
    assert(esp_ble_audio_bap_broadcast_adv_add(&adv) == ESP_ERR_INVALID_STATE);

    esp_ble_iso_chan_io_qos_t tx_qos = {.sdu = 100u, .phy = ESP_BLE_ISO_PHY_2M};
    esp_ble_iso_chan_qos_t qos = {.tx = &tx_qos, .num_subevents = 3u};
    esp_ble_iso_chan_ops_t iso_ops = {.sent = on_sent};
    esp_ble_iso_chan_t chan = {.qos = &qos, .ops = &iso_ops};
    esp_ble_iso_chan_t *list[] = {&chan};
    esp_ble_iso_big_create_param_t big_param = {
        .bis_channels = list,
        .num_bis = 1u,
        .interval = 10000u,
        .latency = 10u,
        .packing = ESP_BLE_ISO_PACKING_SEQUENTIAL,
        .framing = ESP_BLE_ISO_FRAMING_UNFRAMED,
        .irc = 3u,
        .iso_interval = 8u,
    };
    esp_ble_iso_big_t *big = NULL;
    assert(esp_ble_iso_big_create(2u, &big_param, &big) == ESP_OK);

    const esp_ble_iso_chan_path_t path = {
        .pid = ESP_BLE_ISO_DATA_PATH_HCI,
        .format = ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT,
    };
    assert(esp_ble_iso_setup_data_path(&chan, ESP_BLE_ISO_DATA_PATH_DIR_INPUT, &path) == ESP_OK);
    stream.iso = &chan;

    /* Attached stream_cb_register must be refused */
    assert(esp_ble_audio_bap_stream_cb_register(&stream, &ops) == ESP_ERR_INVALID_STATE);

    /* Send without and with timestamp through BAP stream wrappers */
    assert(esp_ble_audio_bap_stream_send(&stream, sdu, sizeof(sdu), 10u) == ESP_OK);
    assert(stream._prev_seq_num == 10u);
    assert(esp_ble_audio_bap_stream_send_ts(&stream, sdu, sizeof(sdu), 11u, 99000u) == ESP_OK);
    assert(stream._prev_seq_num == 11u);

    c3_native_iso_tx_sdu_t popped;
    assert(c3_native_iso_broadcaster_tx_pop(&chan, &popped));
    assert(!popped.has_ts && popped.seq_num == 10u && popped.length == sizeof(sdu));
    assert(c3_native_iso_broadcaster_tx_pop(&chan, &popped));
    assert(popped.has_ts && popped.ts_us == 99000u && popped.seq_num == 11u);

    assert(c3_native_iso_broadcaster_tx_complete(&chan, 11u, 120000u, 400u) == ESP_OK);
    assert(sent_cnt == 1u);
    assert(esp_ble_audio_bap_stream_get_tx_sync(&stream, &tx_sync) == ESP_OK);
    assert(tx_sync.ts == 120000u && tx_sync.offset == 400u && tx_sync.seq_num == 11u);

    assert(esp_ble_audio_bap_broadcast_adv_delete(&adv) == ESP_ERR_INVALID_STATE);
    assert(esp_ble_iso_big_terminate(big) == ESP_OK);
    assert(esp_ble_audio_bap_broadcast_adv_delete(&adv) == ESP_OK);

    c3_native_iso_broadcaster_reset_all();
    puts("BAP stream TX & adv API: PASS");
    return 0;
}
