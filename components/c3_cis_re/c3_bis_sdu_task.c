#include "c3_bis_sdu_task.h"
#include "c3_bt_probe.h"
#include <stdatomic.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#define RING_COUNT 8u
typedef struct { c3_bis_sdu_slot_t sdu; uint64_t reference; } record_t;
static record_t input[RING_COUNT];
static c3_bis_sdu_delivery_t output[RING_COUNT];
static uint64_t output_published_hus[RING_COUNT];
static atomic_uint live_output_drops,maximum_output_wait_hus;
static c3_bis_timing_t stream_timing;
static atomic_uint input_head, input_tail, output_head, output_tail, input_drops;
static atomic_bool stopping, running;
static atomic_bool stopped = ATOMIC_VAR_INIT(true);
static c3_bis_sdu_queue_t queue;
static c3_bis_sdu_task_stats_t stats;
static StaticTask_t task_state;
static StackType_t task_stack[2048 / sizeof(StackType_t)];
static TaskHandle_t task;
static uint64_t now_hus(void)
{
    uint32_t coarse,fine;
    c3_bt_probe_time_read(&coarse,&fine);
    return (uint64_t)coarse*625u+fine;
}
static void worker(void *arg)
{
    (void)arg;
    for (;;) {
        if (!atomic_load_explicit(&running,memory_order_acquire)) {
            ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
            continue;
        }
        unsigned tail=atomic_load_explicit(&input_tail,memory_order_relaxed);
        unsigned head=atomic_load_explicit(&input_head,memory_order_acquire);
        while (tail!=head) {
            const record_t *r=&input[tail%RING_COUNT];
            c3_bis_sdu_offer_t result=c3_bis_sdu_queue_offer(&queue,
                r->sdu.counter,r->reference,now_hus(),r->sdu.subevent,r->sdu.payload,r->sdu.length);
            switch(result) {
            case C3_BIS_SDU_LATE: ++stats.late; break;
            case C3_BIS_SDU_LATE_DUPLICATE: ++stats.late_duplicate; break;
            case C3_BIS_SDU_REJECTED: ++stats.rejected; break;
            case C3_BIS_SDU_DUPLICATE: ++stats.duplicate; break;
            case C3_BIS_SDU_STALE: ++stats.stale; break;
            default: break;
            }
            atomic_store_explicit(&input_tail,++tail,memory_order_release);
        }
        bool finish=atomic_load_explicit(&stopping,memory_order_acquire);
        for (unsigned i=0;i<C3_BIS_SDU_SLOTS && finish;++i)
            if (queue.slots[i].valid) finish=false;
        if (finish) {
            /* Producer must be quiesced before stop. Accepted input has been
             * offered above; do not invent post-stream PLC deadlines. */
            stats.pending=atomic_load(&input_head)-atomic_load(&input_tail);
            stats.input_drops=atomic_load(&input_drops);
            atomic_store_explicit(&running,false,memory_order_release);
            /* No queue/stat/ring writes after publishing this receipt until
             * a new start publishes running=true. Static worker stays alive. */
            atomic_store_explicit(&stopped,true,memory_order_release);
            continue;
        }
        uint64_t now=now_hus();
        record_t r;
        if (c3_bis_sdu_queue_poll(&queue,now,&r.sdu,&r.reference)) {
            if (r.sdu.valid) ++stats.valid; else ++stats.lost;
            uint64_t age=(now+C3_BIS_SDU_CLOCK_WRAP-r.reference)%C3_BIS_SDU_CLOCK_WRAP;
            uint64_t lateness=age-queue.delay_hus;
            if (lateness>stats.maximum_lateness_hus) stats.maximum_lateness_hus=lateness;
            unsigned oh=atomic_load_explicit(&output_head,memory_order_relaxed);
            unsigned ot=atomic_load_explicit(&output_tail,memory_order_acquire);
            if (oh-ot<RING_COUNT) {
                c3_bis_sdu_delivery_t *delivery=&output[oh%RING_COUNT];
                output_published_hus[oh%RING_COUNT]=now;
                delivery->sdu=r.sdu;
                delivery->anchor_hus=r.reference;
                c3_bis_timing_references(&stream_timing,r.reference,
                    &delivery->sync_hus,&delivery->presentation_hus);
                atomic_store_explicit(&output_head,oh+1u,memory_order_release);
            } else {
                ++stats.output_drops;
                atomic_fetch_add_explicit(&live_output_drops,1u,memory_order_relaxed);
            }
        }
        ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(1));
    }

}
esp_err_t c3_bis_sdu_task_start(const c3_bis_timing_t *timing)
{
    if (!atomic_load_explicit(&stopped,memory_order_acquire) ||
        atomic_load_explicit(&output_head,memory_order_acquire)!=
            atomic_load_explicit(&output_tail,memory_order_acquire))
        return ESP_ERR_INVALID_STATE;
    uint64_t sync,presentation;
    if (!c3_bis_timing_references(timing,0,&sync,&presentation)) return ESP_ERR_INVALID_ARG;
    if (configTICK_RATE_HZ<1000) return ESP_ERR_NOT_SUPPORTED;
    stream_timing=*timing;
    stats=(c3_bis_sdu_task_stats_t){0};
    atomic_store(&input_head,0); atomic_store(&input_tail,0);
    atomic_store(&output_head,0); atomic_store(&output_tail,0);
    atomic_store(&input_drops,0); atomic_store(&stopping,false);
    atomic_store(&live_output_drops,0);atomic_store(&maximum_output_wait_hus,0);
    atomic_store_explicit(&stopped,false,memory_order_release);
    c3_bis_sdu_queue_init(&queue,C3_CIS_RE_SDU_DELAY_US);
    atomic_store_explicit(&running,true,memory_order_release);
    if (!task) task=xTaskCreateStatic(worker,"c3_sdu",sizeof(task_stack),NULL,
#if C3_CIS_RE_I2S_PLAYBACK
        7,task_stack,&task_state);
#else
        tskIDLE_PRIORITY+2,task_stack,&task_state);
#endif
    if (!task) {
        atomic_store(&running,false); atomic_store(&stopped,true);
        return ESP_ERR_NO_MEM;
    }
    xTaskNotifyGive(task);
    return ESP_OK;
}
bool c3_bis_sdu_task_submit(uint16_t counter,uint64_t reference,
    uint8_t subevent,const uint8_t *payload,uint8_t length)
{
    if (!task || !atomic_load_explicit(&running,memory_order_acquire) ||
        atomic_load_explicit(&stopping,memory_order_acquire) ||
        !payload || !length || length>C3_BIS_SDU_BYTES) return false;
    unsigned head=atomic_load_explicit(&input_head,memory_order_relaxed);
    unsigned tail=atomic_load_explicit(&input_tail,memory_order_acquire);
    if (head-tail>=RING_COUNT) {
        atomic_store(&input_drops,atomic_load(&input_drops)+1u);
        return false;
    }
    record_t *r=&input[head%RING_COUNT];
    r->reference=reference;
    r->sdu=(c3_bis_sdu_slot_t){.counter=counter,.subevent=subevent,.length=length,.valid=true};
    memcpy(r->sdu.payload,payload,length);
    atomic_store_explicit(&input_head,head+1u,memory_order_release);
    xTaskNotifyGive(task);
    return true;
}
bool c3_bis_sdu_task_take(c3_bis_sdu_delivery_t *out)
{
    if (!out) return false;
    unsigned tail=atomic_load_explicit(&output_tail,memory_order_relaxed);
    unsigned head=atomic_load_explicit(&output_head,memory_order_acquire);
    if (tail==head) return false;
    *out=output[tail%RING_COUNT];
    uint64_t wait=(now_hus()+C3_BIS_SDU_CLOCK_WRAP-output_published_hus[tail%RING_COUNT])%C3_BIS_SDU_CLOCK_WRAP;
    if(wait<C3_BIS_SDU_CLOCK_WRAP/2u && wait<=UINT32_MAX &&
       wait>atomic_load_explicit(&maximum_output_wait_hus,memory_order_relaxed))
        atomic_store_explicit(&maximum_output_wait_hus,(uint32_t)wait,memory_order_relaxed);
    atomic_store_explicit(&output_tail,tail+1u,memory_order_release);
    return true;
}
esp_err_t c3_bis_sdu_task_stop(c3_bis_sdu_task_stats_t *out)
{
    if (!task || !out) return ESP_ERR_INVALID_STATE;
    atomic_store_explicit(&stopping,true,memory_order_release);
    xTaskNotifyGive(task);
    for (unsigned i=0;i<50u;++i) {
        if (atomic_load_explicit(&stopped,memory_order_acquire)) { *out=stats; return ESP_OK; }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return ESP_ERR_TIMEOUT;
}

bool c3_bis_sdu_task_restart_ready(void)
{
    return atomic_load_explicit(&stopped, memory_order_acquire) &&
        atomic_load_explicit(&output_head, memory_order_acquire) ==
        atomic_load_explicit(&output_tail, memory_order_acquire);
}

bool c3_bis_sdu_task_observe(c3_bis_sdu_task_live_t *out)
{
    if(!out || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return false;
    unsigned it=atomic_load_explicit(&input_tail,memory_order_acquire);
    unsigned ih=atomic_load_explicit(&input_head,memory_order_acquire);
    unsigned ot=atomic_load_explicit(&output_tail,memory_order_acquire);
    unsigned oh=atomic_load_explicit(&output_head,memory_order_acquire);
    out->input_depth=ih-it;out->output_depth=oh-ot;
    /* Snapshots are advisory; never authorize restart or controller mutation. */
    if(out->input_depth>RING_COUNT)out->input_depth=RING_COUNT;
    if(out->output_depth>RING_COUNT)out->output_depth=RING_COUNT;
    out->input_drops=atomic_load_explicit(&input_drops,memory_order_relaxed);
    out->output_drops=atomic_load_explicit(&live_output_drops,memory_order_relaxed);
    out->maximum_output_wait_hus=atomic_load_explicit(&maximum_output_wait_hus,memory_order_relaxed);
    return true;
}
