#include "sdkconfig.h"
#include "c3_bis_reacquire.h"
#include "c3_bis_receiver.h"
#if CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST
#include "c3_sync_probe.h"
#include "c3_bis_handoff.h"
#include "host/ble_gap.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
bool c3_bis_acquisition_release_for_rx(atomic_bool *enabled,
                                      atomic_bool *established,
                                      atomic_uint *sync_handle)
{
    if (!enabled || !established || !sync_handle || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    atomic_store_explicit(enabled,false,memory_order_release);
    int rc=ble_gap_disc_cancel();
    ESP_LOGI("c3_bis_reacquire","BIS handoff scan cancel rc=%d active=%d",rc,ble_gap_disc_active());
    if ((rc!=0 && rc!=BLE_HS_EALREADY) || ble_gap_disc_active()) return false;
    uint16_t handle=atomic_load_explicit(sync_handle,memory_order_acquire);
    rc=ble_gap_periodic_adv_sync_terminate(handle);
    ESP_LOGI("c3_bis_reacquire","BIS handoff periodic terminate handle=%u rc=%d",handle,rc);
    if (rc) return false;
    for (unsigned i=0;i<100u;++i) {
        if (c3_sync_probe_activity_released() &&
            !atomic_load_explicit(established,memory_order_acquire)) return true;
        vTaskDelay(pdMS_TO_TICKS(10u));
    }
    ESP_LOGW("c3_bis_reacquire","BIS handoff stopped: periodic activity/host receipt not released");
    return false;
}
bool c3_bis_acquisition_recover(atomic_bool *enabled,atomic_bool *request,
                              atomic_uint *receipt,bool (*acl_idle)(void *),
                              bool (*start_scan)(void *),void *context)
{
    if (!enabled || !request || !receipt || !acl_idle || !start_scan ||
        xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return false;
    atomic_store_explicit(enabled,false,memory_order_release);
    int rc=ble_gap_disc_cancel();
    if (rc!=0 && rc!=BLE_HS_EALREADY) return false;
    for (unsigned i=0;i<100u && !c3_sync_probe_activity_released();++i)
        vTaskDelay(pdMS_TO_TICKS(10u));
    if (!c3_sync_probe_activity_released() || ble_gap_disc_active() || !acl_idle(context))
        return false;
    atomic_store_explicit(receipt,0u,memory_order_relaxed);
    atomic_store_explicit(request,true,memory_order_release);
    for (unsigned i=0;i<100u && !atomic_load_explicit(receipt,memory_order_acquire);++i)
        vTaskDelay(pdMS_TO_TICKS(10u));
    if (atomic_load_explicit(receipt,memory_order_acquire)!=1u) return false;
    return start_scan(context);
}
bool c3_bis_reacquire(bool acl_idle,atomic_bool *request,atomic_uint *receipt,
                     bool (*start_scan)(void *),void *context)
{
    if (!request || !receipt || !start_scan || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    if (!acl_idle || !c3_sync_probe_activity_released() || ble_gap_disc_active()) {
        ESP_LOGE("c3_bis_reacquire","Reacquisition refused: acquisition ownership remains");
        return false;
    }
    c3_sync_probe_log_manager_states();
    bool idle=c3_sync_probe_controller_idle();
#if C3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG
    if(!idle && c3_sync_probe_retained_scan_idle()) {
        vTaskDelay(pdMS_TO_TICKS(10u));
        if(ble_gap_disc_active() || !c3_sync_probe_retained_scan_idle())return false;
        idle=true;
        ESP_LOGI("c3_bis_reacquire","retained scan configuration quiescent; rearm without reset");
    }
#endif
    if (!idle) {
#if C3_CIS_RE_HANDOFF_NO_RESET
        ESP_LOGW("c3_bis_reacquire","manager not idle; no-reset reacquisition refused");
        return false;
#else
        /* Qualified stock startup reset after all RX retirement receipts.
         * The next session reacquires fresh BIGInfo; no old anchor is reused. */
        c3_bis_plan_t unused_plan={0};
        if (!c3_bis_handoff_controller_reset(&unused_plan) ||
            !c3_sync_probe_controller_idle()) {
            ESP_LOGE("c3_bis_reacquire","Manager remains busy after stock reset");
            return false;
        }
        c3_sync_probe_log_manager_states();
#endif
    }
    atomic_store_explicit(receipt,0u,memory_order_relaxed);
    atomic_store_explicit(request,true,memory_order_release);
    for (unsigned i=0;i<100u && !atomic_load_explicit(receipt,memory_order_acquire);++i)
        vTaskDelay(pdMS_TO_TICKS(10u));
    if (atomic_load_explicit(receipt,memory_order_acquire)!=1u) {
        ESP_LOGE("c3_bis_reacquire","Reacquisition reset receipt failed");return false;
    }
    return start_scan(context);
}
bool c3_bis_acquisition_cancel(const c3_bis_acquisition_state_t *s)
{
    if (!s || !s->enabled || !s->pause_request || !s->pause_receipt ||
        !s->sync_requested || !s->sync_established || !s->sync_handle ||
        xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return false;
    c3_bis_receiver_stopping();
    atomic_store_explicit(s->enabled,false,memory_order_release);
    atomic_store(s->pause_receipt,false);
    atomic_store_explicit(s->pause_request,true,memory_order_release);
    for (unsigned i=0;i<100u && !atomic_load_explicit(s->pause_receipt,memory_order_acquire);++i)
        vTaskDelay(pdMS_TO_TICKS(10u));
    if (!atomic_load_explicit(s->pause_receipt,memory_order_acquire)) return false;
    int rc=ble_gap_disc_cancel();
    if (rc!=0 && rc!=BLE_HS_EALREADY) return false;
    bool pending=atomic_load(s->sync_requested) && !atomic_load(s->sync_established);
    rc=ble_gap_periodic_adv_sync_create_cancel();
    ESP_LOGI("c3_bis_reacquire","Application CreateSync cancel pending=%u rc=%d",(unsigned)pending,rc);
    if (rc!=0 && rc!=BLE_HS_EALREADY) return false;
    for (unsigned i=0;i<100u && atomic_load(s->sync_requested) &&
        !atomic_load(s->sync_established);++i) vTaskDelay(pdMS_TO_TICKS(10u));
    if (atomic_load_explicit(s->sync_established,memory_order_acquire)) {
        uint16_t handle=atomic_load(s->sync_handle);
        rc=ble_gap_periodic_adv_sync_terminate(handle);
        if (rc!=0 && rc!=BLE_HS_ENOTCONN) return false;
        /* Preserve previously qualified cancellation path. Physical slot
         * release is still required below; cleared flags alone are insufficient. */
        c3_sync_probe_set_established(false);
        atomic_store(s->sync_established,false);
        atomic_store(s->sync_requested,false);
    }
    for (unsigned i=0;i<100u && !c3_sync_probe_activity_released();++i)
        vTaskDelay(pdMS_TO_TICKS(10u));
    bool clean=!ble_gap_disc_active() && !atomic_load(s->sync_requested) &&
        !atomic_load(s->sync_established) && c3_sync_probe_activity_released();
    ESP_LOGI("c3_bis_reacquire","Application acquisition cancel clean=%u",(unsigned)clean);
    return clean;
}
#else
bool c3_bis_acquisition_release_for_rx(atomic_bool *enabled,atomic_bool *established,
                                      atomic_uint *handle)
{ (void)enabled;(void)established;(void)handle;return false; }
bool c3_bis_acquisition_recover(atomic_bool *enabled,atomic_bool *request,
                              atomic_uint *receipt,bool (*idle)(void *),
                              bool (*scan)(void *),void *context)
{ (void)enabled;(void)request;(void)receipt;(void)idle;(void)scan;(void)context;return false; }
bool c3_bis_reacquire(bool idle,atomic_bool *request,atomic_uint *receipt,
                     bool (*start_scan)(void *),void *context)
{ (void)idle;(void)request;(void)receipt;(void)start_scan;(void)context;return false; }
bool c3_bis_acquisition_cancel(const c3_bis_acquisition_state_t *state)
{ (void)state;return false; }
#endif
