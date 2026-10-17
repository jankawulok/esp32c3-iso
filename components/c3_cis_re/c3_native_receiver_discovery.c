#include "c3_controller_poll_probe.h"
#include "c3_native_receiver_discovery.h"
#include "c3_native_gap_nimble.h"
#include "host/ble_gap.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
typedef struct {
    const c3_native_discovery_t *config;
    c3_native_discovery_stage_t *stage;
    bool started;
} discovery_wait_t;
static bool discovery_acl_idle(void *context)
{
    const c3_native_discovery_t *d=context;
    return d->acl_idle && d->acl_idle(d->context);
}
static bool discovery_restart(void *context)
{
    const c3_native_discovery_t *d=context;
    if(!c3_bis_acquisition_prepare_rescan(d->acquisition))return false;
    return c3_bis_acquisition_begin(d->acquisition,d->observers,d->observation,
        d->tick,d->own_addr_type,d->duplicates)==0 && ble_gap_disc_active();
}
static c3_bis_acquisition_wait_result_t discovery_service(void *context)
{
    discovery_wait_t *wait=context;
    const c3_native_discovery_t *d=wait->config;
    *wait->stage=C3_NATIVE_DISCOVERY_PA_EVENTS;
    if(!c3_native_gap_nimble_drain_pa())return C3_BIS_ACQUISITION_FAILED;
    if(d->service) {
        *wait->stage=C3_NATIVE_DISCOVERY_SERVICE;
        c3_bis_acquisition_wait_result_t result=d->service(d->context);
        if(result!=C3_BIS_ACQUISITION_WAITING)
            return result==C3_BIS_ACQUISITION_CANCELLED?result:C3_BIS_ACQUISITION_FAILED;
    }
    if(c3_bis_receiver_stop_requested()) {
        *wait->stage=C3_NATIVE_DISCOVERY_CANCELLED;
        return C3_BIS_ACQUISITION_CANCELLED;
    }
    if(d->recover_lost_sync) {
        bool enabled=atomic_load_explicit(&d->acquisition->owner.enabled,memory_order_acquire);
        if(enabled)wait->started=true;
        if(wait->started && !enabled) {
            *wait->stage=C3_NATIVE_DISCOVERY_DISABLED;
            return C3_BIS_ACQUISITION_FAILED;
        }
        if(atomic_exchange_explicit(&d->acquisition->owner.sync_lost_pending,false,memory_order_acquire)) {
            *wait->stage=C3_NATIVE_DISCOVERY_RECOVERY;
            if(!c3_bis_acquisition_recover_owned(d->acquisition,discovery_acl_idle,
                discovery_restart,(void *)d))return C3_BIS_ACQUISITION_FAILED;
        }
    }
    *wait->stage=C3_NATIVE_DISCOVERY_SELECTION;
    return C3_BIS_ACQUISITION_WAITING;
}
c3_bis_acquisition_wait_result_t c3_native_receiver_discovery_wait(
    const c3_native_discovery_t *d,uint32_t timeout,c3_biginfo_t *info,
    c3_bis_plan_t *plan,c3_bis_rx_candidate_t *candidate,c3_native_discovery_stage_t *stage)
{
    if(!stage)return C3_BIS_ACQUISITION_FAILED;
    *stage=C3_NATIVE_DISCOVERY_ARGUMENT;
    if(!d || !info || !plan || !c3_bis_acquisition_bindings_valid(d->acquisition) ||
       timeout>10000u || d->own_addr_type>BLE_OWN_ADDR_RPA_RANDOM_DEFAULT ||
       (d->recover_lost_sync && !d->acl_idle) || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())
        return C3_BIS_ACQUISITION_FAILED;
    discovery_wait_t wait={.config=d,.stage=stage};
    c3_bis_acquisition_wait_result_t result=c3_bis_acquisition_wait_selected(
        d->acquisition,info,plan,candidate,timeout,discovery_service,&wait);
    if(result==C3_BIS_ACQUISITION_READY)*stage=C3_NATIVE_DISCOVERY_READY;
    return result;
}
esp_err_t c3_native_receiver_discovery_request(uint16_t handle,
    const c3_biginfo_t *info,esp_ble_iso_big_t **out)
{
    if(!info || !out || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return ESP_ERR_INVALID_ARG;
    if(!c3_native_gap_nimble_drain_pa())return ESP_ERR_INVALID_STATE;
    esp_err_t rc=c3_native_receiver_announcement(handle,info);
    if(rc!=ESP_OK)return rc;
    esp_ble_iso_big_t *big=*out;
    if(!big) {
        rc=c3_native_receiver_request_sync(handle,&big);
        if(rc!=ESP_OK)return rc;
    }
    if(!big)return ESP_ERR_INVALID_STATE;
    *out=big;
    return ESP_OK;
}
bool c3_native_receiver_discovery_release_notify(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() && c3_native_gap_nimble_drain_pa();
}

typedef struct {
    const c3_native_discovery_t *config;
    esp_ble_iso_big_t **big;
} discovery_handoff_t;
static bool handoff_request(const c3_biginfo_t *info,const c3_bis_rx_candidate_t *candidate,
    uint16_t handle,void *context)
{
    (void)candidate;
    discovery_handoff_t *handoff=context;
    return c3_native_receiver_discovery_request(handle,info,handoff->big)==ESP_OK;
}
static bool handoff_notify(void *context)
{
    (void)context;
    return c3_native_receiver_discovery_release_notify();
}
static bool handoff_acl_idle(void *context)
{
    discovery_handoff_t *handoff=context;
    return discovery_acl_idle((void *)handoff->config);
}
bool c3_native_receiver_discovery_handoff(const c3_native_discovery_t *d,
    c3_biginfo_t *info,c3_bis_plan_t *plan,c3_bis_rx_candidate_t *candidate,
    esp_ble_iso_big_t **big,uint32_t lead,c3_bis_acquisition_handoff_result_t *result)
{
    if(!result)return false;
    *result=(c3_bis_acquisition_handoff_result_t){.stage=C3_BIS_HANDOFF_ARGUMENT};
    if(!d || !d->acl_idle || !big || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return false;
    discovery_handoff_t context={.config=d,.big=big};
    const c3_bis_acquisition_handoff_t handoff={.acquisition=d->acquisition,
        .before_release=handoff_request,.after_release=handoff_notify,
        .acl_idle=handoff_acl_idle,.context=&context,.lead_hus=lead};
    return c3_bis_acquisition_handoff_run(&handoff,info,plan,candidate,result);
}

esp_err_t c3_native_receiver_discovery_begin(const c3_native_session_start_t *s,
    bool recover,bool (*acl_idle)(void *),void *context,c3_native_discovery_t *out,
    c3_native_session_stage_t *stage,int *status)
{
    if(!out || !stage || !status)return ESP_ERR_INVALID_ARG;
    *stage=C3_NATIVE_SESSION_ARGUMENT;*status=0;
    if(!s || (recover && !acl_idle))return ESP_ERR_INVALID_ARG;
    const c3_native_discovery_t next={.acquisition=s->acquisition,
        .observers=s->observers,.observation=s->observation,.tick=s->tick,
        .own_addr_type=s->own_addr_type,.duplicates=s->duplicates,
        .recover_lost_sync=recover,.acl_idle=acl_idle,.context=context};
    esp_err_t rc=c3_native_receiver_session_begin(s,stage,status);
    if(rc==ESP_OK){*out=next;(void)c3_controller_poll_probe_mark(C3_POLL_DISCOVERY);}
    return rc;
}

esp_err_t c3_native_receiver_acquire(const c3_native_acquire_t *s,c3_biginfo_t *info,
    c3_bis_plan_t *plan,c3_bis_rx_candidate_t *candidate,c3_native_acquire_result_t *out)
{
    if(!out)return ESP_ERR_INVALID_ARG;
    *out=(c3_native_acquire_result_t){.selection=C3_BIS_ACQUISITION_FAILED,
        .discovery_stage=C3_NATIVE_DISCOVERY_ARGUMENT,.handoff.stage=C3_BIS_HANDOFF_ARGUMENT};
    if(!s || !s->discovery || !s->big || !info || !plan ||
       !s->discovery->acl_idle || s->timeout_ms>10000u || s->lead_hus>1000000u)
        return ESP_ERR_INVALID_ARG;
    out->selection=c3_native_receiver_discovery_wait(s->discovery,s->timeout_ms,
        info,plan,candidate,&out->discovery_stage);
    if(out->selection==C3_BIS_ACQUISITION_TIMEOUT)return ESP_ERR_TIMEOUT;
    if(out->selection!=C3_BIS_ACQUISITION_READY)return ESP_ERR_INVALID_STATE;
    return c3_native_receiver_discovery_handoff(s->discovery,info,plan,candidate,
        s->big,s->lead_hus,&out->handoff)?ESP_OK:ESP_FAIL;
}
