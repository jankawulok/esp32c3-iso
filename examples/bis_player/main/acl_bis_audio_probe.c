#include "acl_bis_audio_probe.h"
#if C3_CIS_RE_ACL_BIS_AUDIO_PROBE
#include "c3_lc3_decoder.h"
#include "c3_bis_pcm_output.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <stdatomic.h>
#include <string.h>
#define CAPACITY 32u
static struct {uint16_t counter;uint8_t length,data[100];} ring[CAPACITY];
static atomic_uint write_index,read_index;
static atomic_bool stop,done;
static StaticTask_t worker_tcb;
static TaskHandle_t worker_handle;
static StackType_t worker_stack[4096/sizeof(StackType_t)];
static c3_lc3_decoder_t codec;
static unsigned valid,missing,errors,drops,stale;
static bool used;
static bool output(const uint8_t *p,unsigned length,bool good)
{
    const int16_t *pcm;size_t bytes;
    if(c3_lc3_decoder_decode(&codec,p,length,!good,&pcm,&bytes)!=C3_LC3_DECODE_OK){++errors;return false;}
    for(unsigned n=0;n<100u && !c3_bis_pcm_output_can_push();++n)vTaskDelay(1);
    if(!c3_bis_pcm_output_can_push() || !c3_bis_pcm_output_push(pcm,bytes)){++drops;return false;}
    if(good)++valid;else ++missing;
    return true;
}
static void worker(void *arg)
{
    (void)arg;bool have=false;uint16_t last=0;unsigned reported=0;
    while(!atomic_load(&stop) || atomic_load(&read_index)!=atomic_load(&write_index)) {
        unsigned r=atomic_load_explicit(&read_index,memory_order_relaxed);
        if(r==atomic_load_explicit(&write_index,memory_order_acquire)){vTaskDelay(1);continue;}
        unsigned slot=r%CAPACITY;uint16_t counter=ring[slot].counter;
        unsigned advance=have?(uint16_t)(counter-last):1u;
        if(!advance || advance>=0x8000u){++stale;}
        else if(advance>100u){++errors;atomic_store(&stop,true);break;}
        else {
            for(unsigned gap=1;gap<advance;++gap)(void)output(NULL,0,false);
            (void)output(ring[slot].length?ring[slot].data:NULL,ring[slot].length,ring[slot].length==100u);
            have=true;last=counter;
        }
        atomic_store_explicit(&read_index,r+1u,memory_order_release);
        if(valid+missing>=reported+500u) {
            reported=valid+missing;
            ESP_LOGI("acl_bis_audio","progress valid=%u PLC=%u errors=%u drops=%u pending=%u",
                valid,missing,errors,drops,atomic_load(&write_index)-(r+1u));
            c3_bis_pcm_output_log_progress();
        }
    }
    atomic_store_explicit(&done,true,memory_order_release);
    for(;;)vTaskSuspend(NULL);
}
static bool packet(const uint8_t *p,unsigned length,uint16_t counter,void *arg)
{
    (void)arg;
    if(atomic_load(&stop) || (length && length!=100u))return false;
    unsigned w=atomic_load_explicit(&write_index,memory_order_relaxed);
    if(w-atomic_load_explicit(&read_index,memory_order_acquire)>=CAPACITY)return false;
    unsigned slot=w%CAPACITY;ring[slot].counter=counter;ring[slot].length=length;
    if(length)memcpy(ring[slot].data,p,length);
    atomic_store_explicit(&write_index,w+1u,memory_order_release);return true;
}
bool acl_bis_audio_probe(uint16_t handle,const c3_biginfo_t *info,const c3_bis_plan_t *plan)
{
    if(used)return false; /* Static worker/storage are one session per boot. */
    used=true;
    /* Known diagnostic source only: BIS1 mono48k100/10ms, no BASE negotiation. */
    ESP_LOGI("acl_bis_audio","source ISO=%u max_sdu=%u max_pdu=%u",info->iso_interval,info->max_sdu,info->max_pdu);
    if(info->max_sdu<100u || info->iso_interval!=8u)return false;
    esp_audio_err_t rc=c3_lc3_decoder_open_profile(&codec,48000u,100u);
    if(rc!=ESP_AUDIO_ERR_OK){ESP_LOGE("acl_bis_audio","decoder open rc=%d",rc);return false;}
    if(c3_bis_pcm_output_begin(48000u,1u)!=ESP_OK){c3_lc3_decoder_close(&codec);return false;}
    worker_handle=xTaskCreateStatic(worker,"acl_lc3",sizeof(worker_stack),NULL,5,worker_stack,&worker_tcb);
    if(!worker_handle){c3_bis_pcm_output_end();c3_lc3_decoder_close(&codec);return false;}
    ESP_LOGI("acl_bis_audio","starting%usecond mono test; radio8 decode5; PLC includes skipped ISO events",(unsigned)C3_CIS_RE_ACL_BIS_AUDIO_SECONDS);
    bool clean=c3_acl_bis_stream_run(handle,info,plan,C3_CIS_RE_ACL_BIS_AUDIO_SECONDS,packet,NULL);
    atomic_store(&stop,true);
    for(unsigned n=0;n<1000u && !atomic_load_explicit(&done,memory_order_acquire);++n)vTaskDelay(1);
    if(!atomic_load_explicit(&done,memory_order_acquire)) {
        ESP_LOGE("acl_bis_audio","worker did not stop; codec/output ownership retained");return false;
    }
    c3_bis_pcm_output_log_progress();
    ESP_LOGI("acl_bis_audio","radio_clean=%u worker_done=%u valid=%u PLC=%u errors=%u drops=%u stale=%u stack_free=%u",
        clean,atomic_load(&done),valid,missing,errors,drops,stale,(unsigned)uxTaskGetStackHighWaterMark(worker_handle));
    bool output_clean=c3_bis_pcm_output_end()==ESP_OK;
    bool codec_clean=c3_lc3_decoder_close(&codec)==ESP_AUDIO_ERR_OK;
    return clean && output_clean && codec_clean && !errors && !drops;
}
#endif
