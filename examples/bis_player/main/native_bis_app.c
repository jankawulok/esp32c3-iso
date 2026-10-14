#include "sdkconfig.h"
#if C3_CIS_RE_NATIVE_BACKEND && !C3_CIS_RE_NATIVE_CONTRACT_PROBE
#include "native_bis_app.h"
#include "esp_log.h"
#include <inttypes.h>
#ifndef C3_SAMPLE_BIS_INDEX
#define C3_SAMPLE_BIS_INDEX 1
#endif
static native_bis_app_t *app;
static const char *TAG="c3_cis_baseline";
static void gap(esp_ble_iso_gap_app_event_t *event)
{
    if(!app || !event || event->type!=ESP_BLE_ISO_GAP_EVENT_BIGINFO_RECV || app->big) return;
    esp_ble_iso_chan_t *channels[]={&app->channel,&app->second_channel};
    esp_ble_iso_big_sync_param_t param={.bis_channels=channels,.num_bis=C3_CIS_RE_DUAL_BIS_BACKEND?2u:1u,
        .bis_bitfield=C3_CIS_RE_DUAL_BIS_BACKEND?3u:ESP_BLE_ISO_BIS_INDEX_BIT(C3_SAMPLE_BIS_INDEX),.mse=event->biginfo_recv.nse,
        .sync_timeout=100,.encryption=event->biginfo_recv.encryption};
    esp_err_t rc=esp_ble_iso_big_sync(event->biginfo_recv.sync_handle,&param,&app->big);
    if(rc!=ESP_OK) ++app->errors;
    ESP_LOGI(TAG,"Application BIGInfo callback BIG sync rc=%d",rc);
}
static void receive(esp_ble_iso_chan_t *channel,const esp_ble_iso_recv_info_t *info,
    const uint8_t *payload,uint16_t length)
{
    if(!app) return;
    if((channel!=&app->channel && (!C3_CIS_RE_DUAL_BIS_BACKEND || channel!=&app->second_channel)) || !info) { ++app->errors;return; }
    if((info->flags & ~ESP_BLE_ISO_FLAGS_TS)==BT_ISO_FLAGS_VALID && payload && length && length<=200u) ++app->valid;
    else if((info->flags & ~ESP_BLE_ISO_FLAGS_TS)==BT_ISO_FLAGS_LOST && !payload && !length) ++app->missing;
    else ++app->errors;
    unsigned index=channel==&app->second_channel?1u:0u;
    if (!(info->flags & ESP_BLE_ISO_FLAGS_TS)) {
        ++app->timestamp[index].absent;
        app->timestamp[index].active=false;
        return;
    }
    if (app->timestamp[index].active) {
        uint16_t steps=(uint16_t)(info->seq_num-app->timestamp[index].last_seq);
        uint32_t elapsed=info->ts-app->timestamp[index].last_ts;
        uint32_t expected=(uint32_t)steps*10000u;
        uint32_t jitter=elapsed>expected?elapsed-expected:expected-elapsed;
        if (jitter>app->timestamp[index].max_jitter_us) app->timestamp[index].max_jitter_us=jitter;
        /* Advisory tolerance, not a Bluetooth compliance threshold. Anchors
         * include receiver phase tracking. Never stop ownership on this check. */
        if (!steps || steps>=0x8000u || jitter>250u) ++app->timestamp[index].cadence_bad;
    }
    app->timestamp[index].last_ts=info->ts;
    app->timestamp[index].last_seq=info->seq_num;
    app->timestamp[index].active=true;
    ++app->timestamp[index].samples;
}
static void connected(esp_ble_iso_chan_t *channel)
{
    if(!app) return;
    if((channel!=&app->channel && (!C3_CIS_RE_DUAL_BIS_BACKEND || channel!=&app->second_channel))) { ++app->errors;return; }
    const esp_ble_iso_chan_path_t path={.pid=ESP_BLE_ISO_DATA_PATH_HCI,
        .format=ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT};
    app->path_error=esp_ble_iso_setup_data_path(channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path);
    if(app->path_error!=ESP_OK) ++app->errors;
    ESP_LOGI(TAG,"Application connected callback data path rc=%d",app->path_error);
    esp_ble_iso_info_t info;
    esp_err_t info_rc=esp_ble_iso_chan_get_info(channel,&info);
    if(info_rc!=ESP_OK || info.sync_receiver.bis_number!=(channel==&app->second_channel?2u:C3_CIS_RE_DUAL_BIS_BACKEND?1u:C3_SAMPLE_BIS_INDEX)) ++app->errors;
    ESP_LOGI(TAG,"Official channel info BIS=%u rc=%d",info_rc==ESP_OK?info.sync_receiver.bis_number:0u,info_rc);
    app->timestamp[channel==&app->second_channel?1u:0u].active=false;
    ++app->connections;
}
static void disconnected(esp_ble_iso_chan_t *channel,uint8_t reason)
{
    (void)reason;
    if(!app) return;
    if(channel==&app->channel || (C3_CIS_RE_DUAL_BIS_BACKEND && channel==&app->second_channel)) ++app->disconnections;else ++app->errors;
    /* Backend retains the BIG capability until its cleanup receipt. */
}
static void big_started(esp_ble_iso_big_t *big)
{
    if(!app) return;
    if(big!=app->big || !app->connections) ++app->errors;
    ESP_LOGI(TAG,"Application BIG started");
}
static void big_stopped(esp_ble_iso_big_t *big,uint8_t reason)
{
    if(!app) return;
    if(big!=app->big || !app->disconnections) ++app->errors;
    ESP_LOGI(TAG,"Application BIG stopped reason=%02x",reason);
    for(unsigned i=0;i<(C3_CIS_RE_DUAL_BIS_BACKEND?2u:1u);i++)
        ESP_LOGI(TAG,"ISO timestamp channel=%u samples=%" PRIu32 " absent=%" PRIu32
            " cadence_bad=%" PRIu32 " max_jitter_us=%" PRIu32,
            i+1u,app->timestamp[i].samples,app->timestamp[i].absent,
            app->timestamp[i].cadence_bad,app->timestamp[i].max_jitter_us);
}
static esp_ble_iso_big_cb_t big_callbacks={.started=big_started,.stopped=big_stopped};
esp_err_t native_bis_app_init(native_bis_app_t *application)
{
    if(!application) return ESP_ERR_INVALID_ARG;
    if(app) return ESP_ERR_INVALID_STATE;
    *application=(native_bis_app_t){
        .rx={.sdu=C3_CIS_RE_DUAL_BIS_BACKEND?100:C3_SAMPLE_BIS_INDEX==2?100:200,.max_pdu=C3_SAMPLE_BIS_INDEX==2?100:0,
            .phy=BT_GAP_LE_PHY_2M},
        .qos={.rx=&application->rx,.num_subevents=3},
        .ops={.recv=receive,.connected=connected,.disconnected=disconnected},
        .channel={.qos=&application->qos,.ops=&application->ops},
        .second_channel={.qos=&application->qos,.ops=&application->ops},
        .info={.gap_cb=gap},
    };
    app=application;
    /* Keep address-stable state on failure; no controller rollback implied. */
    esp_err_t rc=esp_ble_iso_common_init(&application->info);
    return rc==ESP_OK ? esp_ble_iso_big_register_cb(&big_callbacks) : rc;
}
#endif
