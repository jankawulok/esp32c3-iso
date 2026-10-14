#include "c3_native_receiver_session.h"
#include "esp_log.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
esp_err_t c3_native_receiver_session_begin(const c3_native_session_start_t *s,
    c3_native_session_stage_t *stage,int *discovery_status)
{
    if(!stage || !discovery_status) return ESP_ERR_INVALID_ARG;
    *stage=C3_NATIVE_SESSION_ARGUMENT;*discovery_status=0;
    if(!s || (!!s->client == !!s->info) ||
        !c3_bis_acquisition_bindings_valid(s->acquisition) ||
        s->own_addr_type>BLE_OWN_ADDR_RPA_RANDOM_DEFAULT ||
        s->host_wait_ms>3000u) return ESP_ERR_INVALID_ARG;
    *stage=C3_NATIVE_SESSION_ATTACH;
    esp_err_t rc=s->client ? c3_native_receiver_client_attach(s->client) :
        c3_native_receiver_prepare(s->info);
    if(rc!=ESP_OK)return rc;
    *stage=C3_NATIVE_SESSION_OBSERVER;
    if(s->after_attach && !s->after_attach())return ESP_ERR_INVALID_STATE;
    *stage=C3_NATIVE_SESSION_DISCOVERY;
    int status=c3_bis_acquisition_begin_ready(s->acquisition,s->observers,
        s->observation,s->tick,s->own_addr_type,s->duplicates,s->host_wait_ms);
    *discovery_status=status;
    ESP_LOGI("c3_native_session","periodic-sync extended scan start rc=%d",status);
    if(status)return ESP_FAIL;
    *stage=C3_NATIVE_SESSION_READY;
    return ESP_OK;
}

static bool discovery_rearm(void *context)
{
    c3_bis_acquisition_t *acquisition=context;
    if(!c3_bis_acquisition_prepare_rescan(acquisition)) return false;
    return ble_hs_synced() && !ble_gap_disc_active();
}
bool c3_native_receiver_session_rearm(c3_bis_acquisition_t *acquisition,
    uint8_t instance,bool acl_idle)
{
    if(!acl_idle || !c3_bis_acquisition_bindings_valid(acquisition)) return false;
    return c3_bis_acquisition_rearm_advertising_owned(acquisition,instance,
        acl_idle,discovery_rearm,acquisition);
}
