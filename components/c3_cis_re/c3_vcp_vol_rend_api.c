/* Source-level subset of the pinned ESP-IDF VCP Volume Renderer API. */
#include "c3_le_audio_gatt_core.h"
#include "esp_ble_audio_vcp_api.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static bool s_registered = false;
static c3_le_audio_vcs_state_t s_vcs;
static esp_ble_audio_vcp_vol_rend_cb_t s_cb;

static bool in_task_ctx(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() != NULL;
}

static void notify_state(void)
{
    if (s_registered && s_cb.state) {
        s_cb.state(NULL, 0, s_vcs.volume, s_vcs.mute);
    }
}

static esp_err_t apply_cp(uint8_t opcode, bool has_vol, uint8_t vol)
{
    if (!in_task_ctx() || !s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t buf[3] = {opcode, s_vcs.change_counter, vol};
    bool changed = false;
    uint8_t att_rc = c3_le_audio_vcs_handle_cp(&s_vcs, buf, has_vol ? 3u : 2u, &changed);
    if (att_rc != 0u) {
        return ESP_ERR_INVALID_ARG;
    }
    if (changed) {
        notify_state();
    }
    return ESP_OK;
}

esp_err_t esp_ble_audio_vcp_vol_rend_included_get(esp_ble_audio_vcp_included_t *included)
{
    if (!included) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    memset(included, 0, sizeof(*included));
    return ESP_OK;
}

esp_err_t esp_ble_audio_vcp_vol_rend_register(esp_ble_audio_vcp_vol_rend_register_param_t *param)
{
    if (!param || param->step == 0u || param->mute > ESP_BLE_AUDIO_VCP_STATE_MUTED) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    c3_le_audio_vcs_init(&s_vcs, param->volume, param->step);
    s_vcs.mute = param->mute;
    s_cb = param->cb ? *param->cb : (esp_ble_audio_vcp_vol_rend_cb_t){0};
    s_registered = true;
    return ESP_OK;
}

esp_err_t esp_ble_audio_vcp_vol_rend_set_step(uint8_t volume_step)
{
    if (volume_step == 0u) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    s_vcs.step = volume_step;
    return ESP_OK;
}

esp_err_t esp_ble_audio_vcp_vol_rend_get_state(void)
{
    if (!in_task_ctx() || !s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    notify_state();
    return ESP_OK;
}

esp_err_t esp_ble_audio_vcp_vol_rend_get_flags(void)
{
    if (!in_task_ctx() || !s_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_cb.flags) {
        s_cb.flags(NULL, 0, s_vcs.flags);
    }
    return ESP_OK;
}

esp_err_t esp_ble_audio_vcp_vol_rend_vol_down(void)
{
    return apply_cp(0x00u, false, 0u);
}

esp_err_t esp_ble_audio_vcp_vol_rend_vol_up(void)
{
    return apply_cp(0x01u, false, 0u);
}

esp_err_t esp_ble_audio_vcp_vol_rend_unmute_vol_down(void)
{
    return apply_cp(0x02u, false, 0u);
}

esp_err_t esp_ble_audio_vcp_vol_rend_unmute_vol_up(void)
{
    return apply_cp(0x03u, false, 0u);
}

esp_err_t esp_ble_audio_vcp_vol_rend_set_vol(uint8_t volume)
{
    return apply_cp(0x04u, true, volume);
}

esp_err_t esp_ble_audio_vcp_vol_rend_unmute(void)
{
    return apply_cp(0x05u, false, 0u);
}

esp_err_t esp_ble_audio_vcp_vol_rend_mute(void)
{
    return apply_cp(0x06u, false, 0u);
}
