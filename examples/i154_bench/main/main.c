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

    /* Transmit one valid IEEE 802.15.4 beacon frame (18 B PSDU incl. 2 B FCS). */
    const uint8_t beacon[] = {
        18,                 /* PSDU length (16 B + 2 B hardware/SW FCS) */
        0x00, 0x80,         /* FCF: Beacon, short src addr */
        0x01,               /* Sequence number */
        0x34, 0x12,         /* Src PAN ID 0x1234 */
        0x01, 0x00,         /* Src Short Addr 0x0001 */
        0xff, 0xcf,         /* Superframe spec */
        0x00, 0x00,         /* GTS / Pending */
        'C', '3', '1', '5', '4',
        0x00, 0x00          /* FCS placeholder */
    };
    esp_err_t tx_rc = esp_ieee802154_transmit(beacon, false);
    ESP_LOGI(TAG, "beacon tx_rc=%s done=%lu fail=%lu ch=%u",
             esp_err_to_name(tx_rc),
             (unsigned long)s_tx_done_count,
             (unsigned long)s_tx_fail_count,
             esp_ieee802154_get_channel());

    ESP_ERROR_CHECK(esp_ieee802154_receive());
    vTaskDelay(pdMS_TO_TICKS(500));
    ESP_LOGI(TAG, "rx_count=%lu state=%d",
             (unsigned long)s_rx_count,
             (int)esp_ieee802154_get_state());
}
