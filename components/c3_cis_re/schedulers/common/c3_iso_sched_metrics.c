#include "c3_iso_sched_metrics.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include <inttypes.h>
/* Exact declaration from IDF FreeRTOS portable/riscv/port.c:117. Read-only
 * bounds, never scan or write ISR stack memory. C3 is single-core. */
extern StackType_t xIsrStack[portNUM_PROCESSORS][configISR_STACK_SIZE];
typedef struct {uint32_t calls,max_cycles,min_free,task_calls,invalid;} stats_t;
typedef struct {uint32_t phase,cycles,sp,free_bytes;} record_t;
static DRAM_ATTR stats_t stats[C3_METRIC_COUNT];
static DRAM_ATTR record_t ring[32];
static DRAM_ATTR uint32_t producer,consumer,dropped;
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
void IRAM_ATTR c3_iso_metric_end(unsigned phase,uint32_t begin)
{
    uint32_t end=esp_cpu_get_cycle_count(),sp;
    __asm__ volatile("mv %0, sp":"=r"(sp)::"memory");
    if(phase>=C3_METRIC_COUNT)return;
    uint32_t cycles=end-begin;
    bool isr=xPortInIsrContext();
    uintptr_t bottom=(uintptr_t)&xIsrStack[0][0],top=bottom+sizeof(xIsrStack[0]);
    bool valid=isr && sp>=bottom && sp<=top;
    uint32_t free_bytes=valid?(uint32_t)(sp-bottom):UINT32_MAX;
    portENTER_CRITICAL_SAFE(&mux);
    stats_t *s=&stats[phase];
    if(!s->calls)s->min_free=UINT32_MAX;
    bool record=!s->calls || cycles>s->max_cycles ||
        (valid && free_bytes<s->min_free);
    ++s->calls;
    if(cycles>s->max_cycles)s->max_cycles=cycles;
    if(!isr)++s->task_calls;
    else if(!valid)++s->invalid;
    if(valid && free_bytes<s->min_free)s->min_free=free_bytes;
    if(record) {
        if(producer-consumer<32u) {
            ring[producer%32u]=(record_t){phase,cycles,sp,free_bytes};++producer;
        } else ++dropped;
    }
    portEXIT_CRITICAL_SAFE(&mux);
}
void c3_iso_metric_log(void)
{
    if(xPortInIsrContext())return;
    stats_t copy[C3_METRIC_COUNT];uint32_t lost;
    /* Drain a bounded number of compact records from the normal logger. */
    for(unsigned i=0;i<32u;++i) {
        record_t r;bool available;
        portENTER_CRITICAL(&mux);
        available=consumer!=producer;
        if(available){r=ring[consumer%32u];++consumer;}
        portEXIT_CRITICAL(&mux);
        if(!available)break;
        ESP_LOGI("c3_sched_cost","sample phase=%" PRIu32 " cycles=%" PRIu32 " sp=%08" PRIx32 " isr_free=%" PRIu32,
            r.phase,r.cycles,r.sp,r.free_bytes);
    }
    portENTER_CRITICAL(&mux);
    for(unsigned i=0;i<C3_METRIC_COUNT;++i)copy[i]=stats[i];
    lost=dropped;
    portEXIT_CRITICAL(&mux);
    for(unsigned i=0;i<C3_METRIC_COUNT;++i)ESP_LOGI("c3_sched_cost",
        "phase=%u calls=%" PRIu32 " task_calls=%" PRIu32 " max_cycles=%" PRIu32 " min_isr_free=%" PRIu32 " invalid=%" PRIu32 " dropped=%" PRIu32,
        i,copy[i].calls,copy[i].task_calls,copy[i].max_cycles,copy[i].min_free,copy[i].invalid,lost);
}
