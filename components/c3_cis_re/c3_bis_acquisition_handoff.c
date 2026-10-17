#include "c3_controller_poll_probe.h"
#include "c3_bis_acquisition_handoff.h"
#include "c3_sync_probe.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <stdatomic.h>
bool c3_bis_acquisition_handoff_run(const c3_bis_acquisition_handoff_t *s,
    c3_biginfo_t *info,c3_bis_plan_t *plan,c3_bis_rx_candidate_t *candidate,
    c3_bis_acquisition_handoff_result_t *result)
{
    if(!result) return false;
    *result=(c3_bis_acquisition_handoff_result_t){.stage=C3_BIS_HANDOFF_ARGUMENT};
    if(!s || !s->acquisition || !s->acquisition->bound || !info || !plan ||
        !s->acl_idle || s->lead_hus>1000000u || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    (void)c3_controller_poll_probe_mark(C3_POLL_HANDOFF_BEGIN);
    /* Opportunity for one newer report, not a guaranteed freshness receipt. */
    bool progressed=c3_bis_acquisition_wait_progress(s->acquisition,info,250u);
    ESP_LOGI("c3_bis_handoff","BIGInfo progress wait advanced=%u initial_payload_count=%" PRIu64,
        progressed,info->payload_count);
    result->stage=C3_BIS_HANDOFF_REQUEST;
    uint16_t handle=atomic_load_explicit(&s->acquisition->owner.sync_handle,memory_order_acquire);
    if(s->before_release && !s->before_release(info,candidate,handle,s->context)) return false;
    result->stage=C3_BIS_HANDOFF_RELEASE;
    if(!c3_bis_acquisition_release_owned(s->acquisition)) return false;
    (void)c3_controller_poll_probe_mark(C3_POLL_PA_RELEASED);
    result->stage=C3_BIS_HANDOFF_NOTIFY;
    if(s->after_release && !s->after_release(s->context)) return false;
    result->stage=C3_BIS_HANDOFF_REFRESH;
    /* Native PA release stops the producer, but the sole task consumer may
     * still be behind verbose traces. Wait for its tail publication rather
     * than refreshing an older candidate or draining from a second task. */
    TickType_t drain_begin=xTaskGetTickCount();
    const TickType_t drain_budget=pdMS_TO_TICKS(2000u);
    while (!c3_sync_probe_snapshots_drained()) {
        if (atomic_load_explicit(&s->acquisition->task.failed,memory_order_acquire) ||
            (TickType_t)(xTaskGetTickCount()-drain_begin)>=drain_budget) {
            ESP_LOGW("c3_bis_handoff","snapshot consumer completion missing; handoff retained");
            return false;
        }
        TickType_t delay=pdMS_TO_TICKS(10u);
        vTaskDelay(delay ? delay : 1u);
    }
    c3_biginfo_t latest_info=*info;
    c3_bis_plan_t latest_plan=*plan;
    if(!c3_bis_handoff_refresh_selected(&latest_info,&latest_plan,candidate)) return false;
    ESP_LOGI("c3_bis_handoff","BIS snapshot refresh payload_count=%" PRIu64 "->%" PRIu64
        " anchor_hus=%" PRIu64 "->%" PRIu64 " map=%02x%02x%02x%02x%02x",
        info->payload_count,latest_info.payload_count,plan->anchor_hus,latest_plan.anchor_hus,
        latest_info.channel_map[0],latest_info.channel_map[1],latest_info.channel_map[2],
        latest_info.channel_map[3],latest_info.channel_map[4]);
    *info=latest_info;*plan=latest_plan;
    if(s->after_refresh && !s->after_refresh(info,candidate,s->context))return false;
    c3_sync_probe_set_established(false);
    atomic_store_explicit(&s->acquisition->owner.sync_established,false,memory_order_release);
    result->stage=C3_BIS_HANDOFF_PREPARE;
    if(!c3_bis_handoff_prepare(info,plan,s->acl_idle,s->context,s->lead_hus,
        &result->coarse,&result->fine)) return false;
    result->stage=C3_BIS_HANDOFF_READY;
    return true;
}
