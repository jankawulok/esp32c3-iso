/* Source-level subset of the pinned public BAP API; no H4 archive linkage. */
#include "esp_ble_audio_bap_api.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stddef.h>

static bool in_task_ctx(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() != NULL;
}

esp_err_t esp_ble_audio_bap_stream_cb_register(esp_ble_audio_bap_stream_t *stream,
                                               esp_ble_audio_bap_stream_ops_t *ops)
{
    if (!stream || !ops) {
        return ESP_ERR_INVALID_ARG;
    }
    /* Register before attaching. Callback tables are borrowed for the stream
     * lifetime; replacing an active table would race dispatch/retirement. */
    if (!in_task_ctx() || stream->iso || stream->group) {
        return ESP_ERR_INVALID_STATE;
    }
    stream->ops = ops;
    return ESP_OK;
}

static esp_err_t stream_send_common(esp_ble_audio_bap_stream_t *stream,
                                    const uint8_t *sdu,
                                    uint16_t sdu_len,
                                    uint16_t seq_num,
                                    bool has_ts,
                                    uint32_t ts)
{
    if (!stream || (!sdu && sdu_len)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !stream->iso) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t rc = has_ts ? esp_ble_iso_chan_send_ts(stream->iso, sdu, sdu_len, seq_num, ts)
                          : esp_ble_iso_chan_send(stream->iso, sdu, sdu_len, seq_num);
    if (rc == ESP_OK) {
        stream->_prev_seq_num = seq_num;
    }
    return rc;
}

esp_err_t esp_ble_audio_bap_stream_send(esp_ble_audio_bap_stream_t *stream,
                                        const uint8_t *sdu,
                                        uint16_t sdu_len,
                                        uint16_t seq_num)
{
    return stream_send_common(stream, sdu, sdu_len, seq_num, false, 0u);
}

esp_err_t esp_ble_audio_bap_stream_send_ts(esp_ble_audio_bap_stream_t *stream,
                                           const uint8_t *sdu,
                                           uint16_t sdu_len,
                                           uint16_t seq_num,
                                           uint32_t ts)
{
    return stream_send_common(stream, sdu, sdu_len, seq_num, true, ts);
}

esp_err_t esp_ble_audio_bap_stream_get_tx_sync(esp_ble_audio_bap_stream_t *stream,
                                               esp_ble_iso_tx_info_t *info)
{
    if (!stream || !info) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!in_task_ctx() || !stream->iso) {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_ble_iso_chan_get_tx_sync(stream->iso, info);
}

esp_err_t esp_ble_audio_bap_broadcast_adv_add(esp_ble_audio_bap_broadcast_adv_info_t *info)
{
    return esp_ble_iso_big_ext_adv_add(info);
}

esp_err_t esp_ble_audio_bap_broadcast_adv_delete(esp_ble_audio_bap_broadcast_adv_info_t *info)
{
    return esp_ble_iso_big_ext_adv_delete(info);
}
