/*
 * Minimal ESP32-C3 IEEE 802.15.4 verification example using ONLY the official
 * ESP-IDF <esp_ieee802154.h> public API (no internal c3_cis_re headers).
 */

#include <stdio.h>
#include "esp_bt.h"
#include "esp_err.h"
#include "esp_ieee802154.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

static const char *TAG = "i154_bench";

static volatile uint32_t s_rx_count;
static volatile uint32_t s_tx_done_count;
static volatile uint32_t s_tx_fail_count;

static void on_rx_done(uint8_t *frame, esp_ieee802154_frame_info_t *frame_info)
{
    ++s_rx_count;
    (void)frame_info;
    if (frame) {
        (void)esp_ieee802154_receive_handle_done(frame);
    }
}

static void on_tx_done(const uint8_t *frame,
                       const uint8_t *ack,
                       esp_ieee802154_frame_info_t *ack_frame_info)
{
    (void)frame;
    (void)ack_frame_info;
    ++s_tx_done_count;
    if (ack) {
        (void)esp_ieee802154_receive_handle_done(ack);
    }
}

static void on_tx_failed(const uint8_t *frame, esp_ieee802154_tx_error_t error)
{
    (void)frame;
    (void)error;
    ++s_tx_fail_count;
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&bt_cfg));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_BLE));

    esp_ieee802154_event_cb_list_t cbs = {
        .rx_done_cb = on_rx_done,
        .tx_done_cb = on_tx_done,
        .tx_failed_cb = on_tx_failed,
    };
    ESP_ERROR_CHECK(esp_ieee802154_event_callback_list_register(cbs));
    ESP_ERROR_CHECK(esp_ieee802154_enable());
    ESP_ERROR_CHECK(esp_ieee802154_set_channel(20));
    ESP_ERROR_CHECK(esp_ieee802154_set_promiscuous(true));
    ESP_ERROR_CHECK(esp_ieee802154_set_txpower(0));

    /* Transmit 4 consecutive frames of varying lengths (5 B ACK, 18 B beacon, 20 B data, 25 B PSDU). */
    const uint8_t ack5[] = {
        5,                  /* PSDU length (3 B + 2 B FCS) */
        0x02, 0x00, 0x01,   /* FCF: ACK, seq=1 */
        0x00, 0x00          /* FCS placeholder */
    };
    const uint8_t beacon[] = {
        18,                 /* PSDU length (16 B + 2 B FCS) */
        0x00, 0x80,         /* FCF: Beacon, short src addr */
        0x02,               /* Sequence number */
        0x34, 0x12,         /* Src PAN ID 0x1234 */
        0x01, 0x00,         /* Src Short Addr 0x0001 */
        0xff, 0xcf,         /* Superframe spec */
        0x00, 0x00,         /* GTS / Pending */
        'C', '3', '1', '5', '4',
        0x00, 0x00          /* FCS placeholder */
    };
    const uint8_t data20[] = {
        20,                 /* PSDU length (18 B + 2 B FCS) */
        0x41, 0x88,         /* FCF: Data, PAN comp, short dst/src */
        0x03,               /* Sequence number */
        0x34, 0x12,         /* Dst PAN ID 0x1234 */
        0xff, 0xff,         /* Dst Short Addr broadcast */
        0x01, 0x00,         /* Src Short Addr 0x0001 */
        'D', 'A', 'T', 'A', '0', '1', '2', '3', '4',
        0x00, 0x00          /* FCS placeholder */
    };
    const uint8_t data25[] = {
        25,                 /* PSDU length (23 B + 2 B FCS) -> 248 B encoded (<=255 B FORMAT=2 cap) */
        0x41, 0x88,         /* FCF: Data, PAN comp, short dst/src */
        0x04,               /* Sequence number */
        0x34, 0x12,         /* Dst PAN ID 0x1234 */
        0xff, 0xff,         /* Dst Short Addr broadcast */
        0x01, 0x00,         /* Src Short Addr 0x0001 */
        'H', 'E', 'L', 'L', 'O', '_', '8', '0', '2', '1', '5', '4', '!', '!',
        0x00, 0x00          /* FCS placeholder */
    };

    const uint8_t *frames[4] = {ack5, beacon, data20, data25};
    for (int i = 0; i < 4; ++i) {
        esp_err_t tx_rc = esp_ieee802154_transmit(frames[i], false);
        ESP_LOGI(TAG, "tx[%d] len=%u rc=%s done=%lu fail=%lu ch=%u",
                 i, frames[i][0], esp_err_to_name(tx_rc),
                 (unsigned long)s_tx_done_count,
                 (unsigned long)s_tx_fail_count,
                 esp_ieee802154_get_channel());
    }

    ESP_ERROR_CHECK(esp_ieee802154_receive());
    vTaskDelay(pdMS_TO_TICKS(250));
    ESP_ERROR_CHECK(esp_ieee802154_set_channel(22));
    vTaskDelay(pdMS_TO_TICKS(250));
    ESP_LOGI(TAG, "done=%lu fail=%lu rx_count=%lu ch=%u state=%d",
             (unsigned long)s_tx_done_count,
             (unsigned long)s_tx_fail_count,
             (unsigned long)s_rx_count,
             esp_ieee802154_get_channel(),
             (int)esp_ieee802154_get_state());
}
