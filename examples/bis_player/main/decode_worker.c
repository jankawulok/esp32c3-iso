#include "decode_worker.h"
#if C3_SAMPLE_DECODE_WORKER
#include "c3_bis_sdu_queue.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <stdatomic.h>
#include <string.h>
#include <inttypes.h>
#define SLOT_COUNT 4u
_Static_assert((SLOT_COUNT&(SLOT_COUNT-1u))==0u,"counter wrap requires power-of-two slots");
static struct {
    c3_bis_receiver_frame_t frames[2];
    uint8_t payload[2][C3_BIS_SDU_BYTES],channels;
} slots[SLOT_COUNT];
static StackType_t stack[4096/sizeof(StackType_t)];
static StaticTask_t task_storage;
static TaskHandle_t task;
static atomic_uint head,tail;
static atomic_bool active,fault;
static sample_decode_fn decode;
static uint32_t offered,completed,max_depth,max_us;
static void worker(void *unused)
{
    (void)unused;
    for(;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        unsigned read=atomic_load_explicit(&tail,memory_order_relaxed);
        while(read!=atomic_load_explicit(&head,memory_order_acquire)) {
            unsigned index=read%SLOT_COUNT;
            int64_t begin=esp_timer_get_time();
            decode(slots[index].frames,slots[index].channels);
            uint32_t us=(uint32_t)(esp_timer_get_time()-begin);
            if(us>max_us)max_us=us;
            ++completed;
            atomic_store_explicit(&tail,++read,memory_order_release);
        }
    }
}
bool sample_decode_begin(sample_decode_fn fn)
{
    if(!fn || xPortInIsrContext() || atomic_load_explicit(&active,memory_order_acquire) ||
       atomic_load_explicit(&head,memory_order_acquire)!=atomic_load_explicit(&tail,memory_order_acquire))return false;
    if(!task)task=xTaskCreateStatic(worker,"bis_decode",sizeof(stack),NULL,SAMPLE_DECODE_TASK_PRIORITY,stack,&task_storage);
    if(!task)return false;
    decode=fn;offered=completed=max_depth=max_us=0;
    atomic_store_explicit(&fault,false,memory_order_relaxed);
    atomic_store_explicit(&active,true,memory_order_release);
    return true;
}
bool sample_decode_can_accept(void)
{
    if (!atomic_load_explicit(&active,memory_order_acquire) ||
        atomic_load_explicit(&fault,memory_order_relaxed))return false;
    unsigned write=atomic_load_explicit(&head,memory_order_relaxed);
    return write-atomic_load_explicit(&tail,memory_order_acquire)<SLOT_COUNT;
}
bool sample_decode_offer(const c3_bis_receiver_frame_t *frames,uint8_t channels)
{
    if(!frames || !channels || channels>2u || xPortInIsrContext() ||
       !atomic_load_explicit(&active,memory_order_acquire) || atomic_load_explicit(&fault,memory_order_relaxed))return false;
    for(unsigned i=0;i<channels;i++)if(frames[i].length>C3_BIS_SDU_BYTES ||
        (frames[i].valid && (!frames[i].payload || !frames[i].length)))return false;
    unsigned write=atomic_load_explicit(&head,memory_order_relaxed);
    unsigned depth=write-atomic_load_explicit(&tail,memory_order_acquire);
    if(depth>=SLOT_COUNT){atomic_store_explicit(&fault,true,memory_order_release);return false;}
    unsigned index=write%SLOT_COUNT;
    for(unsigned i=0;i<channels;i++) {
        slots[index].frames[i]=frames[i];
        if(frames[i].valid) {
            memcpy(slots[index].payload[i],frames[i].payload,frames[i].length);
            slots[index].frames[i].payload=slots[index].payload[i];
        } else { slots[index].frames[i].payload=NULL;slots[index].frames[i].length=0; }
    }
    slots[index].channels=channels;
    ++offered;if(depth+1u>max_depth)max_depth=depth+1u;
    atomic_store_explicit(&head,write+1u,memory_order_release);
    xTaskNotifyGive(task);
    return true;
}
bool sample_decode_finish(void)
{
    if(xPortInIsrContext() || !atomic_load_explicit(&active,memory_order_acquire))return false;
    atomic_store_explicit(&active,false,memory_order_release);
    int64_t end=esp_timer_get_time()+100000;
    while(atomic_load_explicit(&head,memory_order_acquire)!=atomic_load_explicit(&tail,memory_order_acquire)) {
        if(esp_timer_get_time()>=end)return false;
        vTaskDelay(pdMS_TO_TICKS(1u));
    }
    bool clean=!atomic_load_explicit(&fault,memory_order_acquire);
    ESP_LOGI("sample_decode","offered=%" PRIu32 " completed=%" PRIu32 " depth_max=%" PRIu32
        " max_us=%" PRIu32 " free_stack=%u clean=%u",offered,completed,max_depth,max_us,
        (unsigned)uxTaskGetStackHighWaterMark(task),clean);
    return clean;
}
#endif
