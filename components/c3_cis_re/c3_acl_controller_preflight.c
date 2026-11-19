#include "c3_acl_controller_preflight.h"
#include "c3_acl_epoch.h"
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
#include "c3_acl_controller_rx.h"
#include "c3_activity_guard.h"
#endif
#include "c3_backing_observation.h"
#if C3_CIS_RE_ACL_CONTROLLER_NOOP
#include "c3_acl_controller_noop.h"
#endif
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <inttypes.h>
/* EMPTY->WRITING->READY->RUNNING->DONE->EMPTY. Software mailbox ownership
 * only; rejection never means a native arbiter object can be discarded. */
static DRAM_ATTR atomic_uint state,dropped;
static struct {
    c3_acl_timing_snapshot_t timing;
    c3_iso_scheduler_t model;
    uint32_t offered_tick;
    uint16_t handle;
} request;
static c3_acl_timing_snapshot_t current;
static c3_backing_observation_t backing;
typedef struct {
    uintptr_t task;
    uint32_t offered_tick,tick,before,after,cycles;
    uint16_t handle,event;
    bool readable,captured,fit,backing_valid;
    uint16_t backing_mask;
} preflight_result_t;
static preflight_result_t result;
#if C3_CIS_RE_ACL_CONTROLLER_BUFFERED
#define RECEIPTS 16u
static preflight_result_t receipts[RECEIPTS];
static atomic_uint receipt_write,receipt_read;
void c3_acl_controller_preflight_collect(void)
{
    if(atomic_load_explicit(&state,memory_order_acquire)!=4u)return;
    unsigned w=atomic_load_explicit(&receipt_write,memory_order_relaxed);
    unsigned r=atomic_load_explicit(&receipt_read,memory_order_acquire);
    if(w-r==RECEIPTS)return; /* Backpressure, never overwrite unconsumed evidence. */
    receipts[w%RECEIPTS]=result;
    atomic_store_explicit(&receipt_write,w+1u,memory_order_release);
    atomic_store_explicit(&state,0u,memory_order_release);
}
#endif
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
bool c3_acl_controller_preflight_offer(uint16_t handle,
    const c3_acl_timing_snapshot_t *timing,const c3_iso_scheduler_t *model)
{
    if(!timing || !model || !timing->lifecycle_epoch || xPortInIsrContext())return false;
    unsigned expected=0;
    if(!atomic_compare_exchange_strong_explicit(&state,&expected,1u,
        memory_order_acquire,memory_order_relaxed)) {
        atomic_fetch_add_explicit(&dropped,1u,memory_order_relaxed);return false;
    }
    request.timing=*timing;request.model=*model;request.handle=handle;
    request.offered_tick=(uint32_t)xTaskGetTickCount();
    atomic_store_explicit(&state,2u,memory_order_release);return true;
}
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
static c3_acl_timing_snapshot_t stream_second;
static c3_iso_scheduler_t stream_model,stream_workspace;
static c3_iso_sched_request_t stream_request;
#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE
static c3_iso_sched_request_t stream_pair[2];
#endif
static atomic_uint stream_checks,stream_fits,stream_stage[5];
/* Selection/admission attempts, not unique SDUs or native publications.
 * Controller task updates; task logger drains only after stream completion. */
static atomic_uint request_by_bis_copy[2][3],fit_by_bis_copy[2][3];
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
static atomic_uint pair_primary_only;
#endif
static uint32_t stream_generation;
/* Immutable bounded prefix, controller task produces; logger reads only after
 * stream_done. No callback UART, allocation or overwritten evidence. */
#define REFUSALS 32u
static struct {
    uint64_t now,acl,receive,payload;
    uint16_t event;uint8_t bis,copy;
} refusals[REFUSALS];
static atomic_uint refusal_count,refusal_dropped;
static uint64_t refusal_last[2];
static bool refusal_seen[2],refusal_logged;
static void stream_refusal(uint64_t now)
{
    unsigned b=stream_request.bis-1u;
    if(b>1u || (refusal_seen[b] && refusal_last[b]==stream_request.payload_count))return;
    refusal_seen[b]=true;refusal_last[b]=stream_request.payload_count;
    unsigned n=atomic_load_explicit(&refusal_count,memory_order_relaxed);
    if(n==REFUSALS){atomic_fetch_add(&refusal_dropped,1u);return;}
    refusals[n].now=now;
    refusals[n].acl=(uint64_t)stream_second.scheduled_coarse*625u+stream_second.scheduled_fine;
    refusals[n].receive=stream_request.start_hus;refusals[n].payload=stream_request.payload_count;
    refusals[n].event=stream_second.identity.event_counter;
    refusals[n].bis=stream_request.bis;refusals[n].copy=stream_request.copy;
    atomic_store_explicit(&refusal_count,n+1u,memory_order_release);
}

/* task.o r_btdm_task_post_hack: a0 event,a1 pointer,a2 length,a3 wait selector.
 * Event0 is excluded by0x2f84; impl skips payload/queue and gives existing
 * native scheduler semaphore. intc.o uses the ISR counterpart with event0.
 * See docs/reverse_engineering/controller_stream_wake.md. */
extern intptr_t r_btdm_task_post_hack(uintptr_t,uintptr_t,uintptr_t,uintptr_t);
static atomic_uint stream_wakes,stream_wake_errors;
void c3_acl_controller_stream_wake(void)
{
    uint16_t handle;
    if(xPortInIsrContext() || !c3_activity_guard_acl_constructor_owned() ||
       !c3_acl_controller_noop_ready(&handle) || atomic_load(&stream_wake_errors))return;
    (void)handle;
    intptr_t rc=r_btdm_task_post_hack(0u,0u,0u,0u);
    atomic_fetch_add(&stream_wakes,1u);
    if(rc)atomic_fetch_add(&stream_wake_errors,1u);
}
static void stream_poll(void)
{
    uint16_t handle;
    if(!c3_acl_controller_noop_ready(&handle))return;
    /* Controller task only. The owner publishes ready after backing/rearm.
     * Capture concrete native ACL timing here, not a stale host mailbox. */
    portENTER_CRITICAL(&mux);
    bool ok=c3_coex_acl_timing_capture(handle,&current) &&
        c3_coex_acl_timing_capture(handle,&stream_second);
    if(ok)atomic_fetch_add(&stream_stage[0],1u);
    uint64_t now=(uint64_t)stream_second.captured_coarse*625u+stream_second.captured_fine;
    if(ok)ok=c3_acl_controller_rx_request(now,&stream_request);
    if(ok)atomic_fetch_add(&stream_stage[1],1u);
    bool selected=ok && stream_request.bis>=1u && stream_request.bis<=2u && stream_request.copy<3u;
    if(selected)atomic_fetch_add(&request_by_bis_copy[stream_request.bis-1u][stream_request.copy],1u);
    if(++stream_generation==0u)++stream_generation;
#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE
    if(ok) {
        stream_pair[0]=stream_request;
        unsigned count=1u;
        if(stream_request.copy==0u) {
            ok=c3_acl_controller_rx_pair_tail(&stream_request,&stream_pair[1]);count=2u;
        }
        if(ok)ok=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,stream_pair,count,
            NULL,0u,now,3075u,&stream_workspace);
    }
#else
    if(ok)ok=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,&stream_request,1u,
        NULL,0u,now,3075u,&stream_workspace);
#endif
    if(ok)atomic_fetch_add(&stream_stage[2],1u);
    if(ok) {
        ok=c3_acl_protection_before_anchor(&stream_model,stream_generation,&current,&stream_second,
            handle,now,2000u,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,3075u);
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
        if(!ok && stream_model.count==2u) {
            /* No native publication occurred. Keep a safe first opportunity
             * even when only its fallback crosses the protected ACL boundary. */
            if(++stream_generation==0u)++stream_generation;
            ok=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,&stream_request,1u,
                NULL,0u,now,3075u,&stream_workspace) &&
                c3_acl_protection_before_anchor(&stream_model,stream_generation,&current,&stream_second,
                    handle,now,2000u,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,3075u);
            if(ok)atomic_fetch_add(&pair_primary_only,1u);
        }
#endif
        if(!ok)stream_refusal(now);
    }
    if(ok)atomic_fetch_add(&stream_stage[3],1u);
    if(ok) {
        static const uint8_t ids[7]={2,3,8,4,5,6,7};uint16_t mask=0;
        ok=c3_coex_backing_preview(handle,&stream_second,&backing) &&
            c3_backing_observation_validate(&backing,handle,ids,7u,&mask);
    }
    if(ok)atomic_fetch_add(&stream_stage[4],1u);
    atomic_fetch_add(&stream_checks,1u);
    if(ok){
        if(selected)atomic_fetch_add(&fit_by_bis_copy[stream_request.bis-1u][stream_request.copy],1u);
        atomic_fetch_add(&stream_fits,1u);c3_acl_controller_noop_try(&stream_model,&stream_second);
    }
    portEXIT_CRITICAL(&mux);
}
#endif
void c3_acl_controller_preflight_poll(void)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return;
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    stream_poll();return;
#endif
    unsigned expected=2u;
    if(!atomic_compare_exchange_strong_explicit(&state,&expected,3u,
        memory_order_acquire,memory_order_relaxed))return;
    result.task=(uintptr_t)xTaskGetCurrentTaskHandle();
    result.handle=request.handle;result.event=request.timing.identity.event_counter;
    result.offered_tick=request.offered_tick;result.tick=(uint32_t)xTaskGetTickCount();
    result.before=result.after=0;result.captured=result.fit=result.backing_valid=false;
    result.backing_mask=0;
    portENTER_CRITICAL(&mux);
    uint32_t begin=esp_cpu_get_cycle_count();
    result.readable=c3_acl_epoch_current(&result.before);
    if(result.readable && result.before==request.timing.lifecycle_epoch) {
        result.captured=c3_coex_acl_timing_capture(request.handle,&current);
        if(result.captured)result.fit=c3_acl_protection_before_anchor(&request.model,
            request.model.generation,&request.timing,&current,request.handle,
            (uint64_t)current.captured_coarse*625u+current.captured_fine,2000u,2500u,2500u,3075u);
    }
    if(result.fit) {
        static const uint8_t ids[7]={2,3,8,4,5,6,7};
        result.backing_valid=c3_coex_backing_preview(request.handle,&current,&backing) &&
            c3_backing_observation_validate(&backing,request.handle,ids,7u,&result.backing_mask);
    }
    bool stable=c3_acl_epoch_current(&result.after) && result.after==result.before;
    result.fit=result.fit && stable;
    result.backing_valid=result.backing_valid && stable;
#if C3_CIS_RE_ACL_CONTROLLER_NOOP
    bool permitted=result.fit;
#if C3_CIS_RE_ACL_CONTROLLER_LEASE
    permitted=permitted && result.backing_valid;
#endif
    if(permitted)c3_acl_controller_noop_try(&request.model,&current);
#endif
    result.cycles=esp_cpu_get_cycle_count()-begin;
    portEXIT_CRITICAL(&mux);
    atomic_store_explicit(&state,4u,memory_order_release);
}
#if !C3_CIS_RE_ACL_CONTROLLER_STREAM
static void log_result(const preflight_result_t *value)
{
    ESP_LOGI("c3_acl_ctrl_check","task=%08" PRIxPTR " name=%s handle=%u event=%u delay_ticks=%" PRIu32
        " readable=%u captured=%u fit=%u epoch=%" PRIu32 "/%" PRIu32 " cycles=%" PRIu32
        " dropped=%u preflight_only=%u backing_preview=%u backing_mask=%03x writes=0 lease=0",
        value->task,pcTaskGetName((TaskHandle_t)value->task),value->handle,value->event,
        value->tick-value->offered_tick,value->readable,value->captured,value->fit,
        value->before,value->after,value->cycles,atomic_load_explicit(&dropped,memory_order_relaxed),!C3_CIS_RE_ACL_CONTROLLER_NOOP,value->backing_valid,value->backing_mask);
}
#endif
void c3_acl_controller_preflight_drain(void)
{
#if C3_CIS_RE_ACL_CONTROLLER_NOOP
    c3_acl_controller_noop_drain();
#endif
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    bool stream_clean;
    if(!refusal_logged && c3_acl_controller_stream_done(&stream_clean)) {
        refusal_logged=true;
        for(unsigned b=0;b<2u;++b)
            ESP_LOGI("c3_acl_ctrl_admission","bis=%u requests=%u/%u/%u fits=%u/%u/%u",
                b+1u,atomic_load(&request_by_bis_copy[b][0]),atomic_load(&request_by_bis_copy[b][1]),
                atomic_load(&request_by_bis_copy[b][2]),atomic_load(&fit_by_bis_copy[b][0]),
                atomic_load(&fit_by_bis_copy[b][1]),atomic_load(&fit_by_bis_copy[b][2]));
        unsigned n=atomic_load_explicit(&refusal_count,memory_order_acquire);
        ESP_LOGI("c3_acl_ctrl_refusal","records=%u dropped=%u",n,atomic_load(&refusal_dropped));
        for(unsigned i=0;i<n;++i)
            ESP_LOGI("c3_acl_ctrl_refusal","bis=%u copy=%u payload=%" PRIu64 " now_hus=%" PRIu64
                " receive_hus=%" PRIu64 " acl_hus=%" PRIu64 " acl_event=%u",
                refusals[i].bis,refusals[i].copy+1u,refusals[i].payload,refusals[i].now,
                refusals[i].receive,refusals[i].acl,refusals[i].event);
    }
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
    ESP_LOGI("c3_acl_ctrl_stream","primary_only=%u",atomic_load(&pair_primary_only));
#endif
    ESP_LOGI("c3_acl_ctrl_stream","controller_checks=%u fits=%u",atomic_load(&stream_checks),atomic_load(&stream_fits));
    ESP_LOGI("c3_acl_ctrl_stream","wakes=%u errors=%u",atomic_load(&stream_wakes),atomic_load(&stream_wake_errors));
    ESP_LOGI("c3_acl_ctrl_stream","stages capture/request/model/protection/backing=%u/%u/%u/%u/%u",atomic_load(&stream_stage[0]),atomic_load(&stream_stage[1]),atomic_load(&stream_stage[2]),atomic_load(&stream_stage[3]),atomic_load(&stream_stage[4]));
#elif C3_CIS_RE_ACL_CONTROLLER_BUFFERED
    unsigned r=atomic_load_explicit(&receipt_read,memory_order_relaxed);
    unsigned w=atomic_load_explicit(&receipt_write,memory_order_acquire);
    while(r!=w) {
        log_result(&receipts[r%RECEIPTS]);
        atomic_store_explicit(&receipt_read,++r,memory_order_release);
    }
#else
    if(atomic_load_explicit(&state,memory_order_acquire)!=4u)return;
    log_result(&result);
    atomic_store_explicit(&state,0u,memory_order_release);
#endif
}
