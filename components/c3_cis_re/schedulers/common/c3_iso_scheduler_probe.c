#include "c3_iso_scheduler_probe.h"
#include "c3_iso_scheduler.h"
#include "c3_split_radio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <string.h>

extern const uint8_t rwip_prog_delay;
/* Only this probe task uses these objects after startup tests complete. */
static c3_iso_scheduler_t model,saved;
static c3_iso_sched_request_t requests[7],selected;
static c3_coex_calendar_snapshot_t snapshot;
static StaticTask_t task_state;
static StackType_t task_stack[3072/sizeof(StackType_t)];
static TaskHandle_t task;
static const char *TAG="c3_sched_model";

static void fixture(uint64_t first)
{
    for(unsigned i=0;i<7u;++i)requests[i]=(c3_iso_sched_request_t){
        .start_hus=(first+i*2396u)%C3_ISO_SCHED_WRAP,.duration_hus=i<6u?2300u:2700u,
        .payload_count=100,.token=i+1u,.bis=i<6u?i/3u+1u:0u,.copy=i<6u?i%3u:0u};
}
#define CHECK(e) do {++checks;if(!(e)){ESP_LOGE(TAG,"self-test failed line=%u checks=%u",(unsigned)__LINE__,checks);return false;}} while(0)
static bool self_test(void)
{
    unsigned checks=0;int64_t start=esp_timer_get_time();uint64_t earliest;
    CHECK(c3_iso_scheduler_native_earliest(10,0,3,&earliest) && earliest==9125u);
    CHECK(c3_iso_scheduler_native_earliest(0x0fffffffu,624,3,&earliest) && earliest==2874u);
    CHECK(!c3_iso_scheduler_native_earliest(0,625,3,&earliest));
    fixture(10000);model=(c3_iso_scheduler_t){0};
    CHECK(c3_iso_scheduler_load(&model,1,requests,7,NULL,0,7125,2875));
    CHECK(model.entries[0].state==C3_ISO_JOB_PENDING);
    CHECK(c3_iso_scheduler_load(&model,2,requests,7,NULL,0,7126,2875));
    CHECK(model.entries[0].state==C3_ISO_JOB_EXPIRED);
    CHECK(c3_iso_scheduler_peek(&model,7500,2875,&selected) && selected.token==2);
    CHECK(c3_iso_scheduler_publish(&model,2,2));
    CHECK(!c3_iso_scheduler_cancel(&model,2,2));
    CHECK(c3_iso_scheduler_activate(&model,2,2));
    CHECK(c3_iso_scheduler_cancel_copies(&model,2,1,100)==1);
    CHECK(model.entries[3].state==C3_ISO_JOB_PENDING);
    saved=model;
    CHECK(!c3_iso_scheduler_load(&model,3,requests,7,NULL,0,7500,2875));
    CHECK(!memcmp(&model,&saved,sizeof model));
    CHECK(!c3_iso_scheduler_retire(&model,2,2,false));
    CHECK(c3_iso_scheduler_retire(&model,2,2,true));
    CHECK(!c3_iso_scheduler_retire(&model,1,2,true));
    CHECK(c3_iso_scheduler_load(&model,3,requests,7,NULL,0,7500,2875));
    CHECK(c3_iso_scheduler_uncertain(&model,3,2));
    CHECK(!c3_iso_scheduler_peek(&model,7500,2875,&selected));
    CHECK(!c3_iso_scheduler_publish(&model,3,3));
    CHECK(c3_iso_scheduler_retire(&model,3,2,true));
    c3_iso_sched_block_t block={10000,2300};
    CHECK(c3_iso_scheduler_load(&model,4,requests,7,&block,1,7000,2875));
    CHECK(model.entries[0].state==C3_ISO_JOB_BLOCKED);
    CHECK(c3_iso_scheduler_peek(&model,7000,2875,&selected) && selected.token==2);
    fixture(C3_ISO_SCHED_WRAP-5000);model=(c3_iso_scheduler_t){0};
    CHECK(c3_iso_scheduler_load(&model,UINT32_MAX,requests,7,NULL,0,C3_ISO_SCHED_WRAP-8000,2875));
    CHECK(c3_iso_scheduler_load(&model,1,requests,7,NULL,0,C3_ISO_SCHED_WRAP-8000,2875));
    CHECK(!c3_iso_scheduler_load(&model,UINT32_MAX,requests,7,NULL,0,C3_ISO_SCHED_WRAP-8000,2875));
    CHECK(c3_iso_scheduler_peek(&model,C3_ISO_SCHED_WRAP-2000,2875,&selected) && selected.token==4);
    fixture(10000);model=(c3_iso_scheduler_t){0};
    CHECK(c3_iso_scheduler_load(&model,1,requests,7,NULL,0,7000,2875));
    CHECK(c3_iso_scheduler_peek(&model,7000,2875,&selected) && selected.token==1);
    CHECK(!c3_iso_scheduler_publish_at(&model,1,1,7126,2875));
    CHECK(model.entries[0].state==C3_ISO_JOB_EXPIRED);
    CHECK(c3_iso_scheduler_peek(&model,7126,2875,&selected) && selected.token==2);
    CHECK(c3_iso_scheduler_publish_at(&model,1,2,9521,2875));
    CHECK(!c3_iso_scheduler_publish_at(&model,1,2,9521,2875));
    CHECK(c3_iso_scheduler_uncertain(&model,1,2));
    saved=model;
    CHECK(!c3_iso_scheduler_publish_at(&model,1,3,0,2875));
    CHECK(!memcmp(&model,&saved,sizeof model));
    ESP_LOGI(TAG,"on-device policy self-test PASS checks=%u elapsed_us=%" PRId64 " scheduler_bytes=%u model_only=1",
        checks,esp_timer_get_time()-start,(unsigned)sizeof(model));
    return true;
}
#undef CHECK
static void worker(void *arg)
{
    (void)arg;
    uint32_t samples=0,not_ready=0,no_future=0,later=0,max_us=0,bins[7]={0};
    for(unsigned polls=1;;++polls) {
        if(c3_split_radio_calendar_snapshot(&snapshot)) {
            uint64_t now=(uint64_t)snapshot.captured_coarse*625u+snapshot.captured_fine;
            uint32_t lead=(uint32_t)rwip_prog_delay*625u+1000u;
            for(unsigned i=0;i<7u;++i)requests[i]=(c3_iso_sched_request_t){
                .start_hus=(uint64_t)snapshot.plan.window[i].coarse*625u+snapshot.plan.window[i].fine,
                .duration_hus=snapshot.plan.window[i].duration_hus,.token=i+1u,
                .payload_count=snapshot.payload_count,.bis=snapshot.plan.window[i].bis_index,
                .copy=snapshot.plan.window[i].copy_index};
            model=(c3_iso_scheduler_t){0};
            int64_t start=esp_timer_get_time();
            if(!c3_iso_scheduler_load(&model,snapshot.generation,requests,7,NULL,0,now,lead)) {
                ESP_LOGE(TAG,"live replay rejected generation=%" PRIu32 "; shadow stops; radio unchanged",snapshot.generation);
                vTaskDelete(NULL);return;
            }
            for(unsigned i=0;i<7u;++i)if(snapshot.canceled_mask&(1u<<i))
                (void)c3_iso_scheduler_cancel(&model,snapshot.generation,i+1u);
            bool found=c3_iso_scheduler_peek(&model,now,lead,&selected);
            uint32_t elapsed=(uint32_t)(esp_timer_get_time()-start);
            if(elapsed>max_us)max_us=elapsed;
            ++samples;
            if(found) {
                ++bins[selected.token-1u];
                if(model.entries[0].state==C3_ISO_JOB_EXPIRED && selected.token>1u)++later;
            } else ++no_future;
        } else ++not_ready;
        if(!(polls%64u))ESP_LOGI(TAG,"live samples=%" PRIu32 " unavailable=%" PRIu32 " no_future=%" PRIu32 " late_first_retained=%" PRIu32 " choices=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 " max_us=%" PRIu32 " stack_free=%u model_only=1",
            samples,not_ready,no_future,later,bins[0],bins[1],bins[2],bins[3],bins[4],bins[5],bins[6],
            max_us,(unsigned)uxTaskGetStackHighWaterMark(NULL));
        vTaskDelay(pdMS_TO_TICKS(137));
    }
}
bool c3_iso_scheduler_probe_start(void)
{
    if(task || !self_test())return false;
    task=xTaskCreateStatic(worker,"iso_sched_model",sizeof(task_stack),NULL,1u,task_stack,&task_state);
    return task!=NULL;
}
