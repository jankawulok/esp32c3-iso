/* Source-level subset of the pinned public BAP API; no H4 archive linkage. */
#include "esp_ble_audio_bap_api.h"
#include "freertos/task.h"

esp_err_t esp_ble_audio_bap_stream_cb_register(esp_ble_audio_bap_stream_t *stream,
    esp_ble_audio_bap_stream_ops_t *ops)
{
    if(!stream || !ops)return ESP_ERR_INVALID_ARG;
    /* Register before attaching. Callback tables are borrowed for the stream
     * lifetime; replacing an active table would race dispatch/retirement. */
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || stream->iso || stream->group)
        return ESP_ERR_INVALID_STATE;
    stream->ops=ops;
    return ESP_OK;
}
