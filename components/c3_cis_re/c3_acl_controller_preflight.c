#include "c3_acl_controller_preflight.h"
#include "c3_acl_epoch.h"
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
void c3_acl_controller_preflight_poll(void)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return;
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
static void log_result(const preflight_result_t *value)
{
    ESP_LOGI("c3_acl_ctrl_check","task=%08" PRIxPTR " name=%s handle=%u event=%u delay_ticks=%" PRIu32
        " readable=%u captured=%u fit=%u epoch=%" PRIu32 "/%" PRIu32 " cycles=%" PRIu32
        " dropped=%u preflight_only=%u backing_preview=%u backing_mask=%03x writes=0 lease=0",
        value->task,pcTaskGetName((TaskHandle_t)value->task),value->handle,value->event,
        value->tick-value->offered_tick,value->readable,value->captured,value->fit,
        value->before,value->after,value->cycles,atomic_load_explicit(&dropped,memory_order_relaxed),!C3_CIS_RE_ACL_CONTROLLER_NOOP,value->backing_valid,value->backing_mask);
}
void c3_acl_controller_preflight_drain(void)
{
#if C3_CIS_RE_ACL_CONTROLLER_NOOP
    c3_acl_controller_noop_drain();
#endif
#if C3_CIS_RE_ACL_CONTROLLER_BUFFERED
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
