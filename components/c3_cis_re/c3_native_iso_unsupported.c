/* Receiver-only compatibility boundary. Real public IDF types; no controller
 * calls, ownership changes, output writes, or retained arguments on rejection.
 * Link compatibility does not imply CIS or broadcaster functionality. */
#include "esp_ble_iso_common_api.h"

esp_err_t esp_ble_iso_server_register(esp_ble_iso_server_t *server)
{
    return !server ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_server_unregister(esp_ble_iso_server_t *server)
{
    return !server ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_cig_create(esp_ble_iso_cig_param_t *param, esp_ble_iso_cig_t **out_cig)
{
    return !param || !out_cig ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_cig_reconfigure(esp_ble_iso_cig_t *cig, esp_ble_iso_cig_param_t *param)
{
    return !cig || !param ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_cig_terminate(esp_ble_iso_cig_t *cig)
{
    return !cig ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_chan_connect(esp_ble_iso_connect_param_t *param, uint16_t conn_handle, size_t count)
{
    (void)conn_handle;
    return !param || !count ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_chan_disconnect(esp_ble_iso_chan_t *chan)
{
    return !chan ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_big_ext_adv_add(esp_ble_iso_ext_adv_info_t *info)
{
    return !info ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_big_ext_adv_delete(esp_ble_iso_ext_adv_info_t *info)
{
    return !info ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_big_create(uint8_t adv_handle, esp_ble_iso_big_create_param_t *param, esp_ble_iso_big_t **out_big)
{
    (void)adv_handle;
    return !param || !out_big ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_chan_get_tx_sync(esp_ble_iso_chan_t *chan, esp_ble_iso_tx_info_t *info)
{
    return !chan || !info ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_chan_send(esp_ble_iso_chan_t *chan, const uint8_t *sdu, uint16_t sdu_len, uint16_t seq_num)
{
    (void)seq_num;
    return !chan || (!sdu && sdu_len) ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ble_iso_chan_send_ts(esp_ble_iso_chan_t *chan, const uint8_t *sdu, uint16_t sdu_len, uint16_t seq_num, uint32_t ts)
{
    (void)seq_num; (void)ts;
    return !chan || (!sdu && sdu_len) ? ESP_ERR_INVALID_ARG : ESP_ERR_NOT_SUPPORTED;
}
