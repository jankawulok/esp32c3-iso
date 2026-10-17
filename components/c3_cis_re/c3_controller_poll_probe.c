#include "c3_controller_poll_probe.h"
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
static DRAM_ATTR struct {
    uintptr_t task;
    uint32_t tick,table;
    uint8_t count,states[20];
} samples[SAMPLE_LIMIT];
static DRAM_ATTR atomic_uint published;
/* 0=idle,1=requested,2=producer writing,3=quota complete. The consumer must
 * not rearm a writer that has not published its immutable record yet. */
static DRAM_ATTR atomic_uint request_state=1u;
static DRAM_ATTR unsigned consumed;

void IRAM_ATTR __wrap_r_rwip_schedule(void)
{
    __real_r_rwip_schedule();
#ifdef ESP_PLATFORM
    /* Native polling may occur around cache-off flash operations. All optional
     * task/snapshot helpers below require cache; skip without consuming request. */
    if(!spi_flash_cache_enabled())return;
#endif
    if(xPortInIsrContext())return;
    unsigned expected=1u;
    if(!atomic_compare_exchange_strong_explicit(&request_state,&expected,2u,
        memory_order_acquire,memory_order_relaxed))return;
    unsigned index=atomic_load_explicit(&published,memory_order_relaxed);
    if(index>=SAMPLE_LIMIT) {
        atomic_store_explicit(&request_state,3u,memory_order_release);return;
    }
    TaskHandle_t task=xTaskGetCurrentTaskHandle();
    if(!task || (index && samples[0].task!=(uintptr_t)task)) {
        atomic_store_explicit(&request_state,1u,memory_order_release);return;
    }
    samples[index].task=(uintptr_t)task;
    samples[index].tick=(uint32_t)xTaskGetTickCount();
    samples[index].count=(uint8_t)c3_sync_probe_manager_snapshot(samples[index].states,&samples[index].table);
    atomic_store_explicit(&published,index+1u,memory_order_release);
    atomic_store_explicit(&request_state,index+1u==SAMPLE_LIMIT?3u:0u,memory_order_release);
}

void c3_controller_poll_probe_drain(void)
{
    unsigned count=atomic_load_explicit(&published,memory_order_acquire);
    while(consumed<count) {
        unsigned i=consumed++;
        ESP_LOGI("c3_controller_poll","sample=%u task=%08" PRIxPTR " name=%s tick=%" PRIu32
                 " table=%08" PRIx32 " count=%u",i+1u,samples[i].task,pcTaskGetName((TaskHandle_t)samples[i].task),
                 samples[i].tick,samples[i].table,samples[i].count);
        if(samples[i].count)ESP_LOG_BUFFER_HEX("c3_controller_poll",samples[i].states,samples[i].count);
    }
    if(count<SAMPLE_LIMIT) {
        unsigned expected=0u;
        (void)atomic_compare_exchange_strong_explicit(&request_state,&expected,1u,
            memory_order_release,memory_order_relaxed);
    }
}
