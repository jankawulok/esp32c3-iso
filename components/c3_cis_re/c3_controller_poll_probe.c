#include "c3_controller_poll_probe.h"
#if C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT
#include "c3_acl_controller_preflight.h"
#endif
#include "c3_sync_probe.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <stdatomic.h>
#ifdef ESP_PLATFORM
#include "esp_private/cache_utils.h"
#endif

/* Pinned archive: rw_schedule invokes module slot+644 and ignores its result;
 * modules_funcs.o relocation+0x284 identifies r_rwip_schedule. Its body consumes
 * no arguments. Preserve its native event dispatch exactly once. Wrapping
 * rw_schedule itself is insufficient: its caller is in the same archive object. */
extern void __real_r_rwip_schedule(void);
#define SAMPLE_LIMIT 8u
_Static_assert(C3_POLL_STAGE_COUNT==SAMPLE_LIMIT,"one bounded record per lifecycle tag");
static DRAM_ATTR struct {
    uintptr_t task;
    uint32_t tick,requested_tick,table;
    uint8_t stage;
    uint8_t count,states[20];
} samples[SAMPLE_LIMIT];
static DRAM_ATTR atomic_uint published;
/* Each stage has one immutable request record. Publish its pending bit only
 * after filling that record. This is a trace mailbox, never a command queue. */
static DRAM_ATTR atomic_uint seen=1u,pending=1u,writer;
static DRAM_ATTR uint32_t requested_tick[SAMPLE_LIMIT];
static DRAM_ATTR unsigned consumed,reported_seen,reported_count;

bool c3_controller_poll_probe_mark(c3_controller_poll_stage_t stage)
{
    if((unsigned)stage>=SAMPLE_LIMIT || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return false;
    unsigned bit=1u<<(unsigned)stage;
    if(atomic_fetch_or_explicit(&seen,bit,memory_order_relaxed)&bit)return false;
    requested_tick[stage]=(uint32_t)xTaskGetTickCount();
    atomic_fetch_or_explicit(&pending,bit,memory_order_release);
    return true;
}

void IRAM_ATTR __wrap_r_rwip_schedule(void)
{
    __real_r_rwip_schedule();
#ifdef ESP_PLATFORM
    /* Native polling may occur around cache-off flash operations. All optional
     * task/snapshot helpers below require cache; skip without consuming request. */
    if(!spi_flash_cache_enabled())return;
#endif
#if C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT
    if(!xPortInIsrContext())c3_acl_controller_preflight_poll();
#endif
    if(xPortInIsrContext() || !atomic_load_explicit(&pending,memory_order_acquire))return;
    unsigned expected=0u;
    if(!atomic_compare_exchange_strong_explicit(&writer,&expected,1u,
        memory_order_acquire,memory_order_relaxed))return;
    unsigned index=atomic_load_explicit(&published,memory_order_acquire);
    TaskHandle_t task=xTaskGetCurrentTaskHandle();
    if(index>=SAMPLE_LIMIT || !task || (index && samples[0].task!=(uintptr_t)task)) {
        atomic_store_explicit(&writer,0u,memory_order_release);return;
    }
    unsigned bits=atomic_load_explicit(&pending,memory_order_acquire),stage=0u;
    if(!bits){atomic_store_explicit(&writer,0u,memory_order_release);return;}
    while(stage<SAMPLE_LIMIT && !(bits&(1u<<stage)))stage++;
    if(stage==SAMPLE_LIMIT){atomic_store_explicit(&writer,0u,memory_order_release);return;}
    atomic_fetch_and_explicit(&pending,~(1u<<stage),memory_order_acquire);
    samples[index].stage=(uint8_t)stage;
    samples[index].requested_tick=requested_tick[stage];
    samples[index].task=(uintptr_t)task;
    samples[index].tick=(uint32_t)xTaskGetTickCount();
    samples[index].count=(uint8_t)c3_sync_probe_manager_snapshot(samples[index].states,&samples[index].table);
    atomic_store_explicit(&published,index+1u,memory_order_release);
    atomic_store_explicit(&writer,0u,memory_order_release);
}

void c3_controller_poll_probe_drain(void)
{
    unsigned count=atomic_load_explicit(&published,memory_order_acquire);
    while(consumed<count) {
        unsigned i=consumed++;
        ESP_LOGI("c3_controller_poll","sample=%u task=%08" PRIxPTR " name=%s stage=%u requested_tick=%" PRIu32 " tick=%" PRIu32 " delay_ticks=%" PRIu32
                 " table=%08" PRIx32 " count=%u",i+1u,samples[i].task,pcTaskGetName((TaskHandle_t)samples[i].task),samples[i].stage,samples[i].requested_tick,
                 samples[i].tick,samples[i].tick-samples[i].requested_tick,samples[i].table,samples[i].count);
        if(samples[i].count)ESP_LOG_BUFFER_HEX("c3_controller_poll",samples[i].states,samples[i].count);
    }
    unsigned requests=atomic_load_explicit(&seen,memory_order_acquire);
    if(requests!=reported_seen || count!=reported_count) {
        ESP_LOGI("c3_controller_poll","requests=%02x pending=%02x captured=%u",requests,
            atomic_load_explicit(&pending,memory_order_acquire),count);
        reported_seen=requests;reported_count=count;
    }
}
