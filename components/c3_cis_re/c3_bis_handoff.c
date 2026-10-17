#include "c3_controller_poll_probe.h"
#include "sdkconfig.h"
#include "c3_bis_handoff.h"
bool c3_bis_handoff_refresh_selected(c3_biginfo_t *info,c3_bis_plan_t *plan,
                                     c3_bis_rx_candidate_t *candidate)
{
    if (!info || !plan) return false;
    c3_biginfo_t latest;
    c3_bis_plan_t schedule;
    c3_bis_rx_candidate_t selected;
    if (!c3_bis_handoff_refresh(info,&latest,&schedule) ||
        (candidate && !c3_bis_rx_candidate_refresh(candidate,&latest,&selected)))
        return false;
    *info=latest; *plan=schedule;
    if (candidate) *candidate=selected;
    return true;
}
#if CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST
#include "c3_sync_probe.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
bool c3_bis_handoff_refresh(const c3_biginfo_t *previous,c3_biginfo_t *info,
                            c3_bis_plan_t *plan)
{
    if (!previous || !info || !plan || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle() || !c3_sync_probe_activity_released()) return false;
    c3_biginfo_t next;
    c3_bis_plan_t candidate;
    if (!c3_sync_probe_get_bis_candidate(&next,&candidate) ||
        !c3_biginfo_not_older(previous,&next)) return false;
    *info=next;*plan=candidate;
    return true;
}
#else
bool c3_bis_handoff_refresh(const c3_biginfo_t *previous,c3_biginfo_t *info,
                            c3_bis_plan_t *plan)
{ (void)previous;(void)info;(void)plan;return false; }
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
#include "c3_bt_probe.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <inttypes.h>
#include "host/ble_gap.h"
/* Exact source declaration; this internal host boundary stays in this component.
 * ble_hs_startup_go restores HCI/LE masks and features after its stock HCI reset. */
#include "ble_hs_startup_priv.h"
static bool clock_pair(uint64_t *controller, int64_t *esp, int64_t *span)
{
    uint32_t coarse, fine;
    int64_t first = esp_timer_get_time();
    c3_bt_probe_time_read(&coarse, &fine);
    int64_t last = esp_timer_get_time();
    *controller = (uint64_t)coarse * 625 + fine;
    *esp = first + (last - first) / 2;
    *span = last - first;
    return coarse <= 0x0fffffffu && fine <= 624 && *span >= 0 && *span <= 100;
}
bool c3_bis_handoff_controller_reset(c3_bis_plan_t *plan)
{
    if (!plan) return false;
    uint64_t before, after;
    int64_t esp_before, esp_after, span_before, span_after;
    if (!clock_pair(&before, &esp_before, &span_before)) return false;
    int rc = ble_hs_startup_go();
    if (rc || !clock_pair(&after, &esp_after, &span_after)) {
        ESP_LOGE("c3_bis_handoff", "stock startup/reset failed or clock pair invalid rc=%d", rc);
        return false;
    }
    int64_t elapsed = esp_after - esp_before;
    if (elapsed < 0 || elapsed > 1000000) return false;
    uint64_t expected = (before + 2 * (uint64_t)elapsed) % C3_BT_CLOCK_WRAP_HUS;
    uint64_t raw_shift = (after + C3_BT_CLOCK_WRAP_HUS - expected) % C3_BT_CLOCK_WRAP_HUS;
    int64_t shift = raw_shift < C3_BT_CLOCK_WRAP_HUS / 2 ?
                    (int64_t)raw_shift : (int64_t)raw_shift - C3_BT_CLOCK_WRAP_HUS;
    bool continuous = shift >= -200 && shift <= 200;
    if (!continuous) {
        plan->anchor_hus = (plan->anchor_hus + raw_shift) % C3_BT_CLOCK_WRAP_HUS;
        for (unsigned i = 0; i < plan->count; ++i)
            plan->start_hus[i] = (plan->start_hus[i] + raw_shift) % C3_BT_CLOCK_WRAP_HUS;
        plan->uncertainty_hus += (uint16_t)(span_before + span_after);
    }
    ESP_LOGI("c3_bis_handoff", "stock startup/reset rc=0 elapsed_us=%" PRId64
             " clock_shift_hus=%" PRId64 " continuous=%u pair_span_us=%" PRId64 "/%" PRId64,
             elapsed, shift, continuous, span_before, span_after);
    (void)c3_controller_poll_probe_mark(C3_POLL_RESET_DONE);
    return true;
}
bool c3_bis_handoff_prepare(const c3_biginfo_t *info,c3_bis_plan_t *plan,
                            bool (*acl_idle)(void *),void *context,
                            uint32_t lead,uint32_t *coarse,uint32_t *fine)
{
    if (!info || !plan || !acl_idle || !coarse || !fine ||
        xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
        !c3_sync_probe_activity_released() || !acl_idle(context)) return false;
    c3_sync_probe_log_manager_states();
    bool idle=c3_sync_probe_controller_idle();
#if C3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG
    if(!idle && c3_sync_probe_retained_scan_idle()) {
        vTaskDelay(pdMS_TO_TICKS(10u));
        if(!acl_idle(context) || ble_gap_disc_active() || !c3_sync_probe_retained_scan_idle())return false;
        idle=true;
        ESP_LOGI("c3_bis_handoff","retained scan configuration quiescent; no controller reset");
    }
#endif
    for (unsigned i=0;i<20u && !idle;++i) {
        vTaskDelay(pdMS_TO_TICKS(10u));idle=c3_sync_probe_controller_idle();
    }
    if (!idle) {
        c3_sync_probe_log_manager_states();
#if C3_CIS_RE_HANDOFF_NO_RESET
        /* Research profile: preserve the controller and refuse the handoff.
         * This does not admit concurrent ACL or allocate a shared RX activity. */
        ESP_LOGW("c3_bis_handoff", "controller not idle; no-reset handoff refused");
        return false;
#else
        if (!acl_idle(context) || ble_gap_disc_active() ||
            !c3_bis_handoff_controller_reset(plan)) return false;
#endif
        c3_sync_probe_log_manager_states();
        if (!c3_sync_probe_controller_idle()) return false;
    }
    c3_bt_probe_time_read(coarse,fine);
    if (*coarse>0x0fffffffu || *fine>624u) return false;
    return c3_bis_plan_advance(plan,info,(uint64_t)*coarse*625u+*fine,lead);
}
#else
bool c3_bis_handoff_controller_reset(c3_bis_plan_t *plan) { (void)plan; return false; }
bool c3_bis_handoff_prepare(const c3_biginfo_t *info,c3_bis_plan_t *plan,
                            bool (*idle)(void *),void *context,
                            uint32_t lead,uint32_t *coarse,uint32_t *fine)
{ (void)info;(void)plan;(void)idle;(void)context;(void)lead;(void)coarse;(void)fine;return false; }
#endif
