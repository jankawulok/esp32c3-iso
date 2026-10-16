#include "c3_bap_rx_contract.h"
esp_err_t c3_bap_rx_select(uint32_t requested,uint32_t available,
    uint8_t capacity,c3_bap_rx_selection_t *out)
{
    if(!out || !available || (available&1u) || !capacity || capacity>2u || !requested)
        return ESP_ERR_INVALID_ARG;
    uint32_t selected;
    if(requested==UINT32_MAX) {
        selected=available&6u;
        if(!selected)return ESP_ERR_NOT_SUPPORTED;
        if(capacity==1u)selected=(selected&2u)?2u:4u;
    } else {
        if(requested&1u)return ESP_ERR_INVALID_ARG;
        if(requested&~6u)return ESP_ERR_NOT_SUPPORTED;
        if(requested&~available)return ESP_ERR_NOT_FOUND;
        selected=requested;
    }
    c3_bap_rx_selection_t value={.bap_mask=selected,.iso_mask=selected>>1};
    for(uint8_t bis=1;bis<=2;bis++)if(selected&(1u<<bis))value.bis[value.count++]=bis;
    if(value.count>capacity)return ESP_ERR_NOT_SUPPORTED;
    *out=value;
    return ESP_OK;
}
esp_err_t c3_bap_rx_path(const esp_ble_audio_codec_cfg_t *codec,
    esp_ble_iso_chan_path_t *out)
{
    if(!codec || !out)return ESP_ERR_INVALID_ARG;
    if(codec->path_id!=ESP_BLE_ISO_DATA_PATH_HCI || codec->ctlr_transcode)
        return ESP_ERR_NOT_SUPPORTED;
    *out=(esp_ble_iso_chan_path_t){.pid=ESP_BLE_ISO_DATA_PATH_HCI,
        .format=ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT};
    return ESP_OK;
}
