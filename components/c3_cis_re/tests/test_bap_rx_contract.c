#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "c3_bap_rx_contract.h"
int main(void)
{
    c3_bap_rx_selection_t s={0},saved;
    assert(c3_bap_rx_select(6,6,2,&s)==ESP_OK);
    assert(s.bap_mask==6 && s.iso_mask==3 && s.count==2 && s.bis[0]==1 && s.bis[1]==2);
    assert(c3_bap_rx_select(4,6,1,&s)==ESP_OK && s.iso_mask==2 && s.count==1 && s.bis[0]==2);
    assert(c3_bap_rx_select(UINT32_MAX,6,1,&s)==ESP_OK && s.bap_mask==2 && s.iso_mask==1);
    assert(c3_bap_rx_select(UINT32_MAX,4,1,&s)==ESP_OK && s.bis[0]==2);
    assert(c3_bap_rx_select(UINT32_MAX,14,2,&s)==ESP_OK && s.bap_mask==6);
    saved=s;
    assert(c3_bap_rx_select(6,6,1,&s)==ESP_ERR_NOT_SUPPORTED);
    assert(c3_bap_rx_select(4,2,1,&s)==ESP_ERR_NOT_FOUND);
    assert(c3_bap_rx_select(8,14,2,&s)==ESP_ERR_NOT_SUPPORTED);
    assert(c3_bap_rx_select(UINT32_MAX,8,2,&s)==ESP_ERR_NOT_SUPPORTED);
    assert(c3_bap_rx_select(0,6,2,&s)==ESP_ERR_INVALID_ARG);
    assert(c3_bap_rx_select(3,6,2,&s)==ESP_ERR_INVALID_ARG);
    assert(c3_bap_rx_select(2,7,2,&s)==ESP_ERR_INVALID_ARG);
    assert(c3_bap_rx_select(2,0,2,&s)==ESP_ERR_INVALID_ARG);
    assert(c3_bap_rx_select(2,6,0,&s)==ESP_ERR_INVALID_ARG);
    assert(c3_bap_rx_select(2,6,3,&s)==ESP_ERR_INVALID_ARG);
    assert(c3_bap_rx_select(2,6,1,NULL)==ESP_ERR_INVALID_ARG);
    assert(!memcmp(&s,&saved,sizeof s));
    /* Explicit 0-indexed BASS BIS_Sync <-> 1-indexed BAP mask conversion. */
    assert(c3_bap_rx_mask_from_bass_sync(0x00000001u)==2u);
    assert(c3_bap_rx_mask_from_bass_sync(0x00000002u)==4u);
    assert(c3_bap_rx_mask_from_bass_sync(0x00000003u)==6u);
    assert(c3_bap_rx_mask_from_bass_sync(0xFFFFFFFFu)==UINT32_MAX);
    assert(c3_bap_rx_mask_from_bass_sync(0u)==0u);
    assert(c3_bap_rx_mask_from_bass_sync(0x80000001u)==0u);
    assert(c3_bap_rx_bass_sync_from_mask(2u)==0x00000001u);
    assert(c3_bap_rx_bass_sync_from_mask(4u)==0x00000002u);
    assert(c3_bap_rx_bass_sync_from_mask(6u)==0x00000003u);
    assert(c3_bap_rx_bass_sync_from_mask(UINT32_MAX)==UINT32_MAX);
    assert(c3_bap_rx_bass_sync_from_mask(1u)==0u);
    assert(c3_bap_rx_select_bass(0x00000001u,6,1,&s)==ESP_OK && s.bap_mask==2 && s.iso_mask==1 && s.bis[0]==1);
    assert(c3_bap_rx_select_bass(0x00000002u,6,1,&s)==ESP_OK && s.bap_mask==4 && s.iso_mask==2 && s.bis[0]==2);
    assert(c3_bap_rx_select_bass(0x00000003u,6,2,&s)==ESP_OK && s.bap_mask==6 && s.iso_mask==3 && s.count==2);
    assert(c3_bap_rx_select_bass(0xFFFFFFFFu,6,2,&s)==ESP_OK && s.bap_mask==6 && s.iso_mask==3 && s.count==2);
    assert(c3_bap_rx_select_bass(0u,6,2,&s)==ESP_ERR_INVALID_ARG);
    assert(c3_bap_rx_select_bass(0x80000001u,6,2,&s)==ESP_ERR_INVALID_ARG);
    esp_ble_audio_codec_cfg_t codec={.path_id=ESP_BLE_ISO_DATA_PATH_HCI,.id=6};
    uint8_t lc3_ltv[]={2,1,8};codec.data=lc3_ltv;codec.data_len=sizeof lc3_ltv;
    esp_ble_iso_chan_path_t path;
    assert(c3_bap_rx_path(&codec,&path)==ESP_OK);
    assert(path.pid==ESP_BLE_ISO_DATA_PATH_HCI && path.format==ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT);
    assert(!path.cid && !path.vid && !path.delay && !path.cc_len && !path.cc);
    esp_ble_iso_chan_path_t old=path;
    codec.ctlr_transcode=true;
    assert(c3_bap_rx_path(&codec,&path)==ESP_ERR_NOT_SUPPORTED);
    codec.ctlr_transcode=false;codec.path_id=1;
    assert(c3_bap_rx_path(&codec,&path)==ESP_ERR_NOT_SUPPORTED);
    assert(c3_bap_rx_path(NULL,&path)==ESP_ERR_INVALID_ARG);
    assert(c3_bap_rx_path(&codec,NULL)==ESP_ERR_INVALID_ARG);
    assert(!memcmp(&path,&old,sizeof path));
    puts("BAP mask selection and transparent path: PASS (no PA/radio)");
}
