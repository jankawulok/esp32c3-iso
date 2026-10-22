#include "controller_stream_audio.h"
#if C3_SAMPLE_CONTROLLER_AUDIO
#include "controller_audio_pair.h"
#include "c3_acl_controller_rx.h"
#include "c3_lc3_stereo.h"
#include "c3_bis_pcm_output.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <stdatomic.h>
#include <string.h>
#include <inttypes.h>
#define INPUTS 32u
static struct { uint64_t counter;uint8_t bis,length,data[100]; } inputs[INPUTS];
static atomic_uint head,tail;
static atomic_bool fault;
static StaticTask_t tcb;
static StackType_t stack[4096/sizeof(StackType_t)];
static c3_lc3_stereo_t codec;
static controller_pair_window_t window;
static controller_pair_t pair;
static bool used;
static bool receive(uint8_t bis,uint64_t counter,const uint8_t *data,unsigned length,void *context)
{
    (void)context;
    if(atomic_load(&fault) || bis<1u || bis>2u || (length && (length!=100u || !data)))return false;
    unsigned w=atomic_load_explicit(&head,memory_order_relaxed);
    if(w-atomic_load_explicit(&tail,memory_order_acquire)>=INPUTS){atomic_store(&fault,true);return false;}
    unsigned index=w%INPUTS;inputs[index].counter=counter;inputs[index].bis=bis;inputs[index].length=length;
    if(length)memcpy(inputs[index].data,data,length);
    atomic_store_explicit(&head,w+1u,memory_order_release);return true;
}
static void worker(void *arg)
{
    (void)arg;int64_t next=0,stop_at=0;unsigned frames=0,both=0,valid[2]={0},plc[2]={0};
    unsigned stale=0,future=0,dropped=0,errors=0,max_decode_us=0;
    for(;;) {
        unsigned r=atomic_load_explicit(&tail,memory_order_relaxed);
        while(r!=atomic_load_explicit(&head,memory_order_acquire)) {
            unsigned index=r%INPUTS;
            int offered=controller_pair_offer(&window,inputs[index].bis,inputs[index].counter,
                inputs[index].length?inputs[index].data:NULL,inputs[index].length);
            if(offered==-1)++stale;else if(offered==-2)++future;
            else if(offered==-3){++errors;atomic_store(&fault,true);}
            if(window.active && !next)next=esp_timer_get_time()+40000;
            atomic_store_explicit(&tail,++r,memory_order_release);
        }
        int64_t now=esp_timer_get_time();bool clean;
        if(c3_acl_controller_stream_done(&clean) && !stop_at)stop_at=now+40000;
        if(stop_at && now>=stop_at)break;
        if(next && now>=next) {
            unsigned mask=controller_pair_take(&window,&pair);
            int64_t begin=esp_timer_get_time();
            uint8_t decoded=c3_lc3_stereo_decode(&codec,(mask&1u)?pair.data[0]:NULL,(mask&1u)?100u:0u,
                (mask&2u)?pair.data[1]:NULL,(mask&2u)?100u:0u);
            unsigned us=(unsigned)(esp_timer_get_time()-begin);if(us>max_decode_us)max_decode_us=us;
            if(decoded!=3u){++errors;atomic_store(&fault,true);}
            if(!c3_bis_pcm_output_can_push() || !c3_bis_pcm_output_push(codec.pcm,480u*4u))++dropped;
            for(unsigned c=0;c<2u;++c)if(mask&(1u<<c))++valid[c];else ++plc[c];
            if(mask==3u)++both;
            ++frames;next+=10000;
            if(frames%100u==0u) {
                ESP_LOGI("acl_stereo_audio","frames=%u paired=%u valid=%u/%u PLC=%u/%u stale=%u future=%u output_drop=%u errors=%u max_decode_us=%u",
                    frames,both,valid[0],valid[1],plc[0],plc[1],stale,future,dropped,errors,max_decode_us);
                c3_bis_pcm_output_log_progress();
            }
        }
        vTaskDelay(1);
    }
    esp_err_t output=c3_bis_pcm_output_end();
    esp_audio_err_t decoder=c3_lc3_stereo_close(&codec);
    ESP_LOGI("acl_stereo_audio","stopped frames=%u paired=%u valid=%u/%u PLC=%u/%u output_drop=%u errors=%u output_rc=%d codec_rc=%d free_stack=%u",
        frames,both,valid[0],valid[1],plc[0],plc[1],dropped,errors,output,decoder,(unsigned)uxTaskGetStackHighWaterMark(NULL));
    for(;;)vTaskSuspend(NULL);
}
bool controller_stream_audio_begin(void)
{
    if(used)return false;
    used=true;
    if(c3_lc3_stereo_open(&codec,48000u,100u)!=ESP_AUDIO_ERR_OK)return false;
    if(c3_bis_pcm_output_begin(48000u,2u)!=ESP_OK){(void)c3_lc3_stereo_close(&codec);return false;}
    bool bound=c3_acl_controller_stream_bind(receive,NULL);
    if(bound && xTaskCreateStatic(worker,"acl_stereo",sizeof(stack),NULL,4,stack,&tcb))return true;
    atomic_store(&fault,true);
    (void)c3_bis_pcm_output_end();(void)c3_lc3_stereo_close(&codec);return false;
}
#endif
