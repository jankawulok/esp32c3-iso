#include "sdkconfig.h"
#include "c3_bis_rx_loop.h"
#include "c3_rx_admission.h"
#include "c3_activity_guard.h"
#include "c3_split_reservation.h"
#include <stdatomic.h>

bool c3_bis_rx_profile_select(const c3_biginfo_t *info,
                              const c3_base_selection_t *base,
                              unsigned payload_capacity,c3_bis_profile_t *out)
{
    if (!out) return false;
    c3_bis_profile_t selected;
    if (!c3_bis_profile_select(info,base,payload_capacity,&selected)) return false;
#if C3_CIS_RE_RX_DEADLINE_PROBE
    /* Explicit24us capture margin. Necessary admission check, not a bound on
     * all packet offsets/interrupt latency; verify completion trace under load. */
    unsigned deadline=C3_CIS_RE_RX_DEADLINE_US;
#if C3_CIS_RE_RX_LONG_PDU_PROBE
    if (selected.sdu_bytes<=155u) deadline=750u;
    /* Conservative experimental rearm gap, not a silicon limit. Tight994us
     * long-packet streams are refused after the observed retirement stall. */
#if !C3_CIS_RE_RX_TIGHT_SPACING_DIAGNOSTIC
    if (selected.sdu_bytes>155u && info->sub_interval_us<1130u) return false;
#endif
#endif
    if (!c3_bis_profile_airtime_fits(&selected,deadline,24u)) return false;
#endif
    *out=selected;
    return true;
}
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
#include "c3_dtm_probe.h"
#include "c3_rx_param_probe.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "host/ble_gap.h"
#include <stdatomic.h>
#if C3_CIS_RE_RX_OWNED_STOP
#include "c3_radio_callback_probe.h"
#endif
#if C3_CIS_RE_RX_STATIC_OWNER
#include "c3_rx_owner.h"
#endif
#if C3_CIS_RE_RX_COMPLETION_TRACE
#include "c3_rx_completion_trace.h"
#endif
#if CONFIG_C3_CIS_RE_DTM_RX_TEST
static struct ble_gap_event_listener s_dtm_listener;
static atomic_uint s_dtm_result;
static bool s_dtm_registered;
static int s_dtm_event(struct ble_gap_event *event,void *arg)
{
    (void)arg;
    if (event->type==BLE_GAP_EVENT_TEST_UPDATE) {
        unsigned result=0x80000000u|((unsigned)event->dtm_state.update_evt<<24)|
            ((unsigned)event->dtm_state.status<<16)|event->dtm_state.num_pkt;
        atomic_store_explicit(&s_dtm_result,result,memory_order_release);
    }
    return 0;
}
int c3_bis_rx_host_listen_start(void)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || s_dtm_registered)
        return BLE_HS_EALREADY;
    atomic_init(&s_dtm_result,0u);
    int rc=ble_gap_event_listener_register(&s_dtm_listener,s_dtm_event,NULL);
    if (!rc) s_dtm_registered=true;
    return rc;
}
int c3_bis_rx_host_listen_stop(void)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || !s_dtm_registered)
        return BLE_HS_EINVAL;
    int rc=ble_gap_event_listener_unregister(&s_dtm_listener);
    if (!rc) s_dtm_registered=false;
    return rc;
}
void c3_bis_rx_host_receipt_clear(void)
{ atomic_store_explicit(&s_dtm_result,0u,memory_order_release); }
bool c3_bis_rx_host_wait(unsigned event,uint32_t *result,uint32_t timeout_ms)
{
    if (!s_dtm_registered || !result || !timeout_ms || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    TickType_t begin=xTaskGetTickCount(),timeout=pdMS_TO_TICKS(timeout_ms);
    if (!timeout) return false;
    do {
        unsigned value=atomic_load_explicit(&s_dtm_result,memory_order_acquire);
        if ((value&0x80000000u) && ((value>>24)&0x7fu)==event) {
            *result=value;return true;
        }
        vTaskDelay(pdMS_TO_TICKS(10u));
    } while ((TickType_t)(xTaskGetTickCount()-begin)<timeout);
    return false;
}
bool c3_bis_rx_start(unsigned channel,unsigned phy,c3_bis_rx_start_t *receipt)
{
    if (!receipt || channel>39u || phy>2u || !s_dtm_registered ||
        xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return false;
    c3_bis_rx_host_receipt_clear();
    c3_bis_rx_start_t start={.submit_rc=ble_gap_dtm_enh_rx_start((uint8_t)channel,0u,(uint8_t)phy)};
    start.confirmed=start.submit_rc==0 && c3_bis_rx_host_wait(
        BLE_GAP_DTM_RX_START_EVT,&start.result,3000u);
    *receipt=start;
    return start.confirmed && ((start.result>>16)&255u)==0u;
}
#else
int c3_bis_rx_host_listen_start(void) { return -1; }
int c3_bis_rx_host_listen_stop(void) { return -1; }
void c3_bis_rx_host_receipt_clear(void) {}
bool c3_bis_rx_host_wait(unsigned event,uint32_t *result,uint32_t timeout_ms)
{ (void)event;(void)result;(void)timeout_ms;return false; }
bool c3_bis_rx_start(unsigned channel,unsigned phy,c3_bis_rx_start_t *receipt)
{ (void)channel;(void)phy;(void)receipt;return false; }
#endif
bool c3_bis_rx_prepare(const c3_biginfo_t *info,const c3_bis_plan_t *plan,
    const c3_base_selection_t *base,c3_bis_profile_t *profile,c3_bis_rx_prepare_stage_t *stage)
{
    if (!stage) return false;
    *stage=C3_BIS_RX_PREPARE_ARGUMENT;
    if (!info || !plan || !base || !profile || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    c3_bis_profile_t selected;
    *stage=C3_BIS_RX_PREPARE_PROFILE;
    if (!c3_bis_rx_profile_select(info,base,c3_dtm_probe_prepare_payload_capacity(),&selected)) return false;
    *stage=C3_BIS_RX_PREPARE_TIMING;
    if (!c3_rx_param_probe_select_payload_timing(selected.sdu_bytes)) return false;
    *stage=C3_BIS_RX_PREPARE_CONFIGURE;
    if (!c3_rx_param_probe_configure_bis(info,plan)) return false;
    *stage=C3_BIS_RX_PREPARE_BACKING;
    if (!c3_rx_param_probe_backing_inventory()) return false;
#if C3_CIS_RE_RX_COMPLETION_TRACE
    *stage=C3_BIS_RX_PREPARE_TRACE;
    if (!c3_rx_completion_trace_reset()) return false;
#endif
    *profile=selected;
    *stage=C3_BIS_RX_PREPARE_READY;
    return true;
}
bool c3_bis_rx_loop(const c3_bis_rx_loop_hooks_t *hooks,void *context,
                     int64_t begin,uint32_t seconds,uint32_t period)
{
    if (!hooks || !hooks->poll || !hooks->consume || !hooks->stop ||
        !period || period>10u || !pdMS_TO_TICKS(period) || begin<0 ||
        xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return false;
    for (;;) {
        hooks->poll(context);
        c3_dtm_probe_drain();
#if C3_CIS_RE_RX_COMPLETION_TRACE
        c3_rx_completion_trace_drain();
#endif
        hooks->consume(context);
        if (hooks->stop(context)) return true;
        if (seconds && esp_timer_get_time()-begin>=(int64_t)seconds*1000000) {
            ESP_LOGI("c3_bis_rx_loop","RX configured time limit reached; requesting stock TestEnd");
            return true;
        }
        if (c3_rx_param_probe_completion_quota_reached()) {
            ESP_LOGI("c3_bis_rx_loop","RX completion quota reached; requesting stock TestEnd");
            /* Retain qualified task-only settling before stock TestEnd. */
            vTaskDelay(pdMS_TO_TICKS(50));return true;
        }
        vTaskDelay(pdMS_TO_TICKS(period));
    }
}
bool c3_bis_rx_retire(const c3_bis_rx_loop_hooks_t *hooks,void *context)
{
#if C3_CIS_RE_RX_OWNED_STOP
    if (!hooks || !hooks->poll || !hooks->consume || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    c3_radio_callback_probe_request_stop();
    int64_t deadline=esp_timer_get_time()+250000;
    while (!c3_radio_callback_probe_stop_retired() && esp_timer_get_time()<deadline) {
        hooks->poll(context);
        c3_dtm_probe_drain();
#if C3_CIS_RE_RX_COMPLETION_TRACE
        c3_rx_completion_trace_drain();
#endif
        hooks->consume(context);
        vTaskDelay(pdMS_TO_TICKS(1u));
    }
    bool retired=c3_radio_callback_probe_stop_retired();
    ESP_LOGI("c3_bis_rx_loop","Owned RX shutdown: queue_retired=%u",(unsigned)retired);
    if (!retired) {
        /* Task-only read-only evidence. Preserve ownership on failure. */
        uint32_t radio[6], owner[5];
        c3_radio_callback_probe_fault_observation(radio);
        c3_rx_param_probe_owner_observation(owner);
        ESP_LOGE("c3_bis_rx_loop",
                 "Retirement observation token=%lu state=%lu rx=%lu claimed=%lu retired=%lu bad=%lu",
                 (unsigned long)radio[0], (unsigned long)radio[1],
                 (unsigned long)radio[2], (unsigned long)radio[3],
                 (unsigned long)radio[4], (unsigned long)radio[5]);
        ESP_LOGE("c3_bis_rx_loop",
                 "Retirement receipts cancel=%lu bad=%lu job=%lu other=%lu callback=%08lx",
                 (unsigned long)owner[0], (unsigned long)owner[1],
                 (unsigned long)owner[2], (unsigned long)owner[3],
                 (unsigned long)owner[4]);
        c3_radio_callback_probe_log();
        return false;
    }
    /* A receipt may precede entry; drain that final publication as well. */
    c3_dtm_probe_drain();
#if C3_CIS_RE_RX_COMPLETION_TRACE
    c3_rx_completion_trace_drain();
#endif
    c3_rx_param_probe_stop_timer();
    return true;
#else
    (void)hooks;(void)context;return false;
#endif
}
bool c3_bis_rx_open(unsigned channel,unsigned phy,c3_bis_rx_open_t *receipt)
{
    if (!receipt || channel>39u || (phy!=1u && phy!=2u) ||
        xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return false;
    c3_bis_rx_open_t opened={0};
    opened.listener_rc=c3_bis_rx_host_listen_start();
    opened.listener_installed=opened.listener_rc==0;
    if (!opened.listener_installed) {
        ESP_LOGE("c3_bis_rx_loop","RX open listener refused rc=%d",opened.listener_rc);
        *receipt=opened;return false;
    }
#if C3_CIS_RE_RX_STATIC_OWNER
    opened.owner_installed=c3_rx_owner_install();
    if (!opened.owner_installed) {
        ESP_LOGE("c3_bis_rx_loop","RX open static owner installation refused");
        *receipt=opened;return false;
    }
#endif
    if(!c3_activity_guard_acquire()) {
        ESP_LOGE("c3_bis_rx_loop","activity allocation guard refused");
        *receipt=opened;return false;
    }
    if(!c3_rx_param_probe_spare_record(true)) {
        ESP_LOGE("c3_bis_rx_loop","spare record witness refused");
        *receipt=opened;return false;
    }
#if C3_CIS_RE_RX_SCAN_ADMISSION
    if(channel!=19u || phy!=2u || !c3_rx_admission_arm()) {
        ESP_LOGE("c3_bis_rx_loop","scoped RX admission arm refused");
        *receipt=opened;return false;
    }
#endif
    bool ready=c3_bis_rx_start(channel,phy,&opened.start);
    c3_rx_admission_disarm();
    if (!ready) {
        ESP_LOGE("c3_bis_rx_loop","RX open HCI start refused submit=%d confirmed=%u result=0x%08lx",
            opened.start.submit_rc,(unsigned)opened.start.confirmed,(unsigned long)opened.start.result);
#if C3_CIS_RE_RX_STATIC_OWNER
        c3_rx_owner_log();
#endif
    }
    *receipt=opened;
    return ready;
}
bool c3_bis_rx_end(c3_bis_rx_end_t *receipt)
{
    if (!receipt || !s_dtm_registered || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())
        return false;
    c3_rx_param_probe_begin_stop();
    c3_bis_rx_end_t end={.submit_rc=ble_gap_dtm_stop()};
    end.confirmed=end.submit_rc==0 && c3_bis_rx_host_wait(
        BLE_GAP_DTM_END_EVT,&end.result,3000u);
#if C3_CIS_RE_RX_STATIC_OWNER
    if (end.confirmed && !c3_rx_owner_idle()) {
        ESP_LOGE("c3_bis_rx_loop","HCI end completed but static receive ownership remains");
        end.confirmed=false;
    }
#endif
    c3_rx_param_probe_stop_timer();
    *receipt=end;
    return end.confirmed && ((end.result>>16)&255u)==0u;
}
bool c3_bis_rx_finish(c3_bis_sdu_task_stats_t *stats,void (*consume)(void),
    c3_bis_rx_finish_t *receipt)
{
    if (!stats || !consume || !receipt || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    c3_bis_rx_finish_t finish={.worker_rc=ESP_ERR_INVALID_STATE,.listener_rc=BLE_HS_EBUSY};
#if C3_CIS_RE_RX_OWNED_STOP
    if (!c3_radio_callback_probe_stop_retired()) { *receipt=finish;return false; }
#else
    *receipt=finish;return false;
#endif
    if (!c3_bis_rx_end(&finish.end)) { *receipt=finish;return false; }
    if(!c3_rx_param_probe_spare_record(false)) { *receipt=finish;return false; }
    if(!c3_activity_guard_release(true)) { *receipt=finish;return false; }
    c3_dtm_probe_drain();
    finish.worker_rc=c3_bis_rx_sdu_stop(stats,consume,&finish.worker_restart_ready);
    if (finish.worker_rc!=ESP_OK || !finish.worker_restart_ready || stats->pending) {
        *receipt=finish;return false;
    }
    c3_dtm_probe_set_sink(NULL,NULL);
    finish.listener_rc=c3_bis_rx_host_listen_stop();
#if C3_CIS_RE_SPLIT_RESERVATION_PROBE
    if(finish.listener_rc==0 && !c3_split_reservation_probe_run()) {
        ESP_LOGE("c3_bis_rx_loop","Split reservation preflight failed; objects retained");
        *receipt=finish;return false;
    }
#endif
    /* Keep UART diagnostics after SDU deadlines/workers are stopped. */
    c3_activity_guard_log();
#if C3_CIS_RE_RX_OWNED_END
    c3_rx_param_probe_owned_end_log();
#endif
#if C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL
    c3_radio_callback_probe_control_log();
#endif
#if C3_CIS_RE_RX_REPLACE_RETIRED_STOP
    c3_rx_owner_log();
#endif
    *receipt=finish;
    return finish.listener_rc==0;
}
esp_err_t c3_bis_rx_sdu_start(const c3_bis_timing_t *timing)
{
    if (!timing || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())
        return ESP_ERR_INVALID_ARG;
    return c3_bis_sdu_task_start(timing);
}
bool c3_bis_rx_sdu_take(c3_bis_sdu_delivery_t *delivery)
{
    if (!delivery || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())
        return false;
    return c3_bis_sdu_task_take(delivery);
}
esp_err_t c3_bis_rx_sdu_stop(c3_bis_sdu_task_stats_t *stats,
                              void (*consume)(void),
                              bool *restart_ready)
{
    if (!stats || !consume || !restart_ready || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_ARG;
    esp_err_t rc=c3_bis_sdu_task_stop(stats);
    /* Preserve the existing bounded application drain cadence after worker stop. */
    for (unsigned i=0;i<8u;++i) consume();
    *restart_ready=c3_bis_sdu_task_restart_ready();
    return rc;
}
#else
bool c3_bis_rx_prepare(const c3_biginfo_t *i,const c3_bis_plan_t *p,const c3_base_selection_t *b,c3_bis_profile_t *o,c3_bis_rx_prepare_stage_t *s)
{ (void)i;(void)p;(void)b;(void)o;(void)s;return false; }
bool c3_bis_rx_finish(c3_bis_sdu_task_stats_t *stats,void (*consume)(void),c3_bis_rx_finish_t *receipt)
{ (void)stats;(void)consume;(void)receipt;return false; }
bool c3_bis_rx_open(unsigned channel,unsigned phy,c3_bis_rx_open_t *receipt)
{ (void)channel;(void)phy;(void)receipt;return false; }
bool c3_bis_rx_retire(const c3_bis_rx_loop_hooks_t *hooks,void *context)
{ (void)hooks;(void)context;return false; }
int c3_bis_rx_host_listen_start(void) { return -1; }
int c3_bis_rx_host_listen_stop(void) { return -1; }
void c3_bis_rx_host_receipt_clear(void) {}
bool c3_bis_rx_host_wait(unsigned event,uint32_t *result,uint32_t timeout_ms)
{ (void)event;(void)result;(void)timeout_ms;return false; }
bool c3_bis_rx_start(unsigned channel,unsigned phy,c3_bis_rx_start_t *receipt)
{ (void)channel;(void)phy;(void)receipt;return false; }
bool c3_bis_rx_end(c3_bis_rx_end_t *receipt)
{ (void)receipt;return false; }
esp_err_t c3_bis_rx_sdu_start(const c3_bis_timing_t *timing)
{ (void)timing;return ESP_ERR_NOT_SUPPORTED; }
bool c3_bis_rx_sdu_take(c3_bis_sdu_delivery_t *delivery)
{ (void)delivery;return false; }
esp_err_t c3_bis_rx_sdu_stop(c3_bis_sdu_task_stats_t *stats,void (*consume)(void),bool *ready)
{ (void)stats;(void)consume;(void)ready;return ESP_ERR_NOT_SUPPORTED; }
bool c3_bis_rx_loop(const c3_bis_rx_loop_hooks_t *hooks,void *context,
                     int64_t begin,uint32_t seconds,uint32_t period)
{ (void)hooks;(void)context;(void)begin;(void)seconds;(void)period;return false; }
#endif
