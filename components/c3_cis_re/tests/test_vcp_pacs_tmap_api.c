#include "esp_ble_audio_pacs_api.h"
#include "esp_ble_audio_tmap_api.h"
#include "esp_ble_audio_vcp_api.h"
#include "freertos/task.h"

#include <assert.h>
#include <stdio.h>

static int s_task_token = 1;
TaskHandle_t xTaskGetCurrentTaskHandle(void) { return &s_task_token; }
int xPortInIsrContext(void) { return 0; }

static unsigned s_vcp_state_cnt;
static unsigned s_vcp_flags_cnt;
static uint8_t s_last_vol;
static uint8_t s_last_mute;
static uint8_t s_last_flags;

static void on_vcp_state(struct bt_conn *conn, int err, uint8_t vol, uint8_t mute)
{
    (void)conn;
    assert(err == 0);
    ++s_vcp_state_cnt;
    s_last_vol = vol;
    s_last_mute = mute;
}

static void on_vcp_flags(struct bt_conn *conn, int err, uint8_t flags)
{
    (void)conn;
    assert(err == 0);
    ++s_vcp_flags_cnt;
    s_last_flags = flags;
}

int main(void)
{
    /* VCP Volume Renderer (12 official APIs) */
    esp_ble_audio_vcp_vol_rend_cb_t vcp_cb = {
        .state = on_vcp_state,
        .flags = on_vcp_flags,
    };
    esp_ble_audio_vcp_vol_rend_register_param_t vcp_param = {
        .step = 16u,
        .mute = ESP_BLE_AUDIO_VCP_STATE_UNMUTED,
        .volume = 128u,
        .cb = &vcp_cb,
    };
    assert(esp_ble_audio_vcp_vol_rend_set_vol(10u) == ESP_ERR_INVALID_STATE);
    assert(esp_ble_audio_vcp_vol_rend_register(&vcp_param) == ESP_OK);

    esp_ble_audio_vcp_included_t inc;
    assert(esp_ble_audio_vcp_vol_rend_included_get(&inc) == ESP_OK);
    assert(inc.vocs_cnt == 0u && inc.aics_cnt == 0u);

    assert(esp_ble_audio_vcp_vol_rend_get_state() == ESP_OK && s_last_vol == 128u);
    assert(esp_ble_audio_vcp_vol_rend_get_flags() == ESP_OK && s_vcp_flags_cnt == 1u && s_last_flags == 0x01u);
    assert(esp_ble_audio_vcp_vol_rend_set_step(20u) == ESP_OK);
    assert(esp_ble_audio_vcp_vol_rend_vol_up() == ESP_OK && s_last_vol == 148u);
    assert(esp_ble_audio_vcp_vol_rend_vol_down() == ESP_OK && s_last_vol == 128u);
    assert(esp_ble_audio_vcp_vol_rend_mute() == ESP_OK && s_last_mute == ESP_BLE_AUDIO_VCP_STATE_MUTED);
    assert(esp_ble_audio_vcp_vol_rend_unmute_vol_down() == ESP_OK && s_last_mute == 0u && s_last_vol == 108u);
    assert(esp_ble_audio_vcp_vol_rend_mute() == ESP_OK && s_last_mute == 1u);
    assert(esp_ble_audio_vcp_vol_rend_unmute_vol_up() == ESP_OK && s_last_mute == 0u && s_last_vol == 128u);
    assert(esp_ble_audio_vcp_vol_rend_set_vol(220u) == ESP_OK && s_last_vol == 220u);
    assert(esp_ble_audio_vcp_vol_rend_mute() == ESP_OK);
    assert(esp_ble_audio_vcp_vol_rend_unmute() == ESP_OK && s_last_mute == 0u);

    /* PACS (10 official APIs) */
    const esp_ble_audio_pacs_register_param_t pacs_param = {.snk_pac = true, .snk_loc = true};
    assert(esp_ble_audio_pacs_register(&pacs_param) == ESP_OK);
    struct bt_audio_codec_cap dummy_cap = {0};
    esp_ble_audio_pacs_cap_t cap = {.codec_cap = &dummy_cap};
    assert(esp_ble_audio_pacs_cap_register(ESP_BLE_AUDIO_DIR_SINK, &cap) == ESP_OK);
    assert(esp_ble_audio_pacs_set_location(
               ESP_BLE_AUDIO_DIR_SINK,
               (esp_ble_audio_location_t)(BT_AUDIO_LOCATION_FRONT_LEFT | BT_AUDIO_LOCATION_FRONT_RIGHT)) == ESP_OK);
    assert(esp_ble_audio_pacs_set_available_contexts(
               ESP_BLE_AUDIO_DIR_SINK,
               (esp_ble_audio_context_t)(BT_AUDIO_CONTEXT_TYPE_MEDIA | BT_AUDIO_CONTEXT_TYPE_CONVERSATIONAL)) == ESP_OK);
    assert(esp_ble_audio_pacs_get_available_contexts(ESP_BLE_AUDIO_DIR_SINK) ==
           (esp_ble_audio_context_t)(BT_AUDIO_CONTEXT_TYPE_MEDIA | BT_AUDIO_CONTEXT_TYPE_CONVERSATIONAL));
    esp_ble_audio_context_t conn_ctx = BT_AUDIO_CONTEXT_TYPE_MEDIA;
    assert(esp_ble_audio_pacs_conn_set_available_contexts_for_conn(0x0040u, ESP_BLE_AUDIO_DIR_SINK, &conn_ctx) == ESP_OK);
    assert(esp_ble_audio_pacs_get_available_contexts_for_conn(0x0040u, ESP_BLE_AUDIO_DIR_SINK) == conn_ctx);
    assert(esp_ble_audio_pacs_conn_set_available_contexts_for_conn(0x0040u, ESP_BLE_AUDIO_DIR_SINK, NULL) == ESP_OK);
    assert(esp_ble_audio_pacs_set_supported_contexts(ESP_BLE_AUDIO_DIR_SINK, BT_AUDIO_CONTEXT_TYPE_MEDIA) == ESP_OK);
    assert(esp_ble_audio_pacs_cap_unregister(ESP_BLE_AUDIO_DIR_SINK, &cap) == ESP_OK);
    assert(esp_ble_audio_pacs_unregister() == ESP_OK);

    /* TMAP (3 official APIs) */
    assert(esp_ble_audio_tmap_register(ESP_BLE_AUDIO_TMAP_ROLE_BMR) == ESP_OK);
    esp_ble_audio_tmap_set_role((esp_ble_audio_tmap_role_t)(ESP_BLE_AUDIO_TMAP_ROLE_BMR | ESP_BLE_AUDIO_TMAP_ROLE_UMR));
    esp_ble_audio_tmap_cb_t tmap_cb = {0};
    assert(esp_ble_audio_tmap_discover(0x0040u, &tmap_cb) == ESP_ERR_NOT_SUPPORTED);

    puts("VCP (12), PACS (10), TMAP (3) official APIs: PASS");
    return 0;
}
