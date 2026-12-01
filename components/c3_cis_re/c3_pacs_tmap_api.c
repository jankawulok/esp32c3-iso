/* Source-level subset of the pinned ESP-IDF PACS and TMAP public APIs. */
#include "esp_ble_audio_pacs_api.h"
#include "esp_ble_audio_tmap_api.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

#define MAX_CAPS_PER_DIR 4u

typedef struct {
    bool registered;
    esp_ble_audio_location_t location;
    esp_ble_audio_context_t avail_ctx;
    esp_ble_audio_context_t supp_ctx;
    bool has_conn_ctx;
    uint16_t conn_handle;
    esp_ble_audio_context_t conn_ctx;
    const esp_ble_audio_pacs_cap_t *caps[MAX_CAPS_PER_DIR];
} dir_state_t;

static bool s_pacs_registered = false;
static dir_state_t s_sink;
static dir_state_t s_source;
static bool s_tmap_registered = false;
static esp_ble_audio_tmap_role_t s_tmap_role = 0;

static bool in_task_ctx(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() != NULL;
}

static dir_state_t *dir_slot(esp_ble_audio_dir_t dir)
{
    if (dir == ESP_BLE_AUDIO_DIR_SINK) {
        return &s_sink;
    }
    if (dir == ESP_BLE_AUDIO_DIR_SOURCE) {
        return &s_source;
    }
    return NULL;
}

esp_err_t esp_ble_audio_pacs_register(const esp_ble_audio_pacs_register_param_t *param)
{
    if (!param) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || s_pacs_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    memset(&s_sink, 0, sizeof(s_sink));
    memset(&s_source, 0, sizeof(s_source));
    s_sink.registered = param->snk_pac;
    s_source.registered = param->src_pac;
    s_pacs_registered = true;
    return ESP_OK;
}

esp_err_t esp_ble_audio_pacs_unregister(void)
{
    if (!in_task_ctx() || !s_pacs_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    s_pacs_registered = false;
    memset(&s_sink, 0, sizeof(s_sink));
    memset(&s_source, 0, sizeof(s_source));
    return ESP_OK;
}

esp_err_t esp_ble_audio_pacs_cap_register(esp_ble_audio_dir_t dir,
                                          esp_ble_audio_pacs_cap_t *cap)
{
    dir_state_t *d = dir_slot(dir);
    if (!d || !cap || !cap->codec_cap) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !s_pacs_registered || !d->registered) {
        return ESP_ERR_INVALID_STATE;
    }
    for (unsigned i = 0u; i < MAX_CAPS_PER_DIR; ++i) {
        if (d->caps[i] == cap) {
            return ESP_ERR_INVALID_STATE;
        }
    }
    for (unsigned i = 0u; i < MAX_CAPS_PER_DIR; ++i) {
        if (!d->caps[i]) {
            d->caps[i] = cap;
            return ESP_OK;
        }
    }
    return ESP_ERR_NO_MEM;
}

esp_err_t esp_ble_audio_pacs_cap_unregister(esp_ble_audio_dir_t dir,
                                            esp_ble_audio_pacs_cap_t *cap)
{
    dir_state_t *d = dir_slot(dir);
    if (!d || !cap) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !s_pacs_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    for (unsigned i = 0u; i < MAX_CAPS_PER_DIR; ++i) {
        if (d->caps[i] == cap) {
            d->caps[i] = NULL;
            return ESP_OK;
        }
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t esp_ble_audio_pacs_set_location(esp_ble_audio_dir_t dir,
                                          esp_ble_audio_location_t location)
{
    dir_state_t *d = dir_slot(dir);
    if (!d) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !s_pacs_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    d->location = location;
    return ESP_OK;
}

esp_err_t esp_ble_audio_pacs_set_available_contexts(esp_ble_audio_dir_t dir,
                                                    esp_ble_audio_context_t contexts)
{
    dir_state_t *d = dir_slot(dir);
    if (!d) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !s_pacs_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    d->avail_ctx = contexts;
    return ESP_OK;
}

esp_ble_audio_context_t esp_ble_audio_pacs_get_available_contexts(esp_ble_audio_dir_t dir)
{
    const dir_state_t *d = dir_slot(dir);
    return (d && s_pacs_registered) ? d->avail_ctx : (esp_ble_audio_context_t)0;
}

esp_err_t esp_ble_audio_pacs_conn_set_available_contexts_for_conn(
    uint16_t conn_handle,
    esp_ble_audio_dir_t dir,
    esp_ble_audio_context_t *contexts)
{
    dir_state_t *d = dir_slot(dir);
    if (!d) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !s_pacs_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!contexts) {
        d->has_conn_ctx = false;
        d->conn_handle = 0u;
        d->conn_ctx = (esp_ble_audio_context_t)0;
    } else {
        d->has_conn_ctx = true;
        d->conn_handle = conn_handle;
        d->conn_ctx = *contexts;
    }
    return ESP_OK;
}

esp_ble_audio_context_t esp_ble_audio_pacs_get_available_contexts_for_conn(
    uint16_t conn_handle,
    esp_ble_audio_dir_t dir)
{
    const dir_state_t *d = dir_slot(dir);
    if (!d || !s_pacs_registered) {
        return (esp_ble_audio_context_t)0;
    }
    if (d->has_conn_ctx && d->conn_handle == conn_handle) {
        return d->conn_ctx;
    }
    return d->avail_ctx;
}

esp_err_t esp_ble_audio_pacs_set_supported_contexts(esp_ble_audio_dir_t dir,
                                                    esp_ble_audio_context_t contexts)
{
    dir_state_t *d = dir_slot(dir);
    if (!d) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !s_pacs_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    d->supp_ctx = contexts;
    return ESP_OK;
}

esp_err_t esp_ble_audio_tmap_register(esp_ble_audio_tmap_role_t role)
{
    if (!in_task_ctx() || s_tmap_registered) {
        return ESP_ERR_INVALID_STATE;
    }
    s_tmap_role = role;
    s_tmap_registered = true;
    return ESP_OK;
}

esp_err_t esp_ble_audio_tmap_discover(uint16_t conn_handle,
                                      const esp_ble_audio_tmap_cb_t *tmap_cb)
{
    (void)conn_handle;
    if (!tmap_cb) {
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_ERR_NOT_SUPPORTED;
}

void esp_ble_audio_tmap_set_role(esp_ble_audio_tmap_role_t role)
{
    if (in_task_ctx() && s_tmap_registered) {
        s_tmap_role = role;
    }
}
