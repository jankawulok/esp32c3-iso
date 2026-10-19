#include "c3_bis_pcm_output.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include <stdatomic.h>
#include <stdbool.h>
#define FRAMES 480u
#define SLOTS 4u
static int16_t ring[SLOTS][FRAMES*2], silence[FRAMES*2];
static atomic_uint head,tail,drops,underruns,errors;
static atomic_uint pushed,consumed,depth_sum,depth_samples,depth_max;
static atomic_uint dma_blocks,dma_bytes,dma_first_us,dma_last_us;
static atomic_bool active,parked=true;
static i2s_chan_handle_t output;
static TaskHandle_t task;
static StaticTask_t tcb;
static StackType_t stack[2048];
static unsigned channels,frames;
/* Driver TX-complete observation only: no logging/allocation/clock changes.
 * 32-bit microseconds wrap; not a calibrated DAC presentation timestamp. */
static bool IRAM_ATTR sent(i2s_chan_handle_t channel,i2s_event_data_t *event,void *context)
{
    (void)channel;(void)context;
    uint32_t now=(uint32_t)esp_timer_get_time();
    if(atomic_fetch_add_explicit(&dma_blocks,1,memory_order_relaxed)==0)
        atomic_store_explicit(&dma_first_us,now,memory_order_relaxed);
    atomic_fetch_add_explicit(&dma_bytes,(unsigned)event->size,memory_order_relaxed);
    atomic_store_explicit(&dma_last_us,now,memory_order_relaxed);
    return false;
}
static void writer(void *unused)
{
    (void)unused;
    for (;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        for (;;) {
            unsigned t=atomic_load_explicit(&tail,memory_order_relaxed);
            unsigned h=atomic_load_explicit(&head,memory_order_acquire);
            bool running=atomic_load_explicit(&active,memory_order_acquire);
            if (!running && t==h) break;
            const int16_t *pcm=t!=h ? ring[t%SLOTS] : silence;
            if (t==h) atomic_fetch_add(&underruns,1);
            size_t written=0,bytes=frames*4u;
            esp_err_t rc=i2s_channel_write(output,pcm,bytes,&written,30);
            if (rc!=ESP_OK || written!=bytes) atomic_fetch_add(&errors,1);
            if (t!=h) {
                atomic_fetch_add(&consumed,1);
                atomic_store_explicit(&tail,t+1,memory_order_release);
            }
        }
        atomic_store_explicit(&parked,true,memory_order_release);
    }
}
esp_err_t c3_bis_pcm_output_begin(unsigned rate,unsigned count)
{
    if ((rate!=24000u && rate!=48000u && rate!=16000u && rate!=32000u) ||
        (count!=1u && count!=2u) || !atomic_load(&parked) || atomic_load(&active))
        return ESP_ERR_INVALID_STATE;
    esp_err_t rc;
    if (!output) {
        /* MAX98357A I2S gain selection: GAIN_SLOT tied to GND = +12dB.
         * Set the output latch before enabling the GPIO driver. */
        rc=gpio_set_level(GPIO_NUM_4,0);if(rc!=ESP_OK)return rc;
        gpio_config_t gain={.pin_bit_mask=1ULL<<4,.mode=GPIO_MODE_OUTPUT};
        rc=gpio_config(&gain);if(rc!=ESP_OK)return rc;
        i2s_chan_config_t cfg=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0,I2S_ROLE_MASTER);
        cfg.dma_desc_num=C3_CIS_RE_I2S_DMA_BUFFERS;cfg.dma_frame_num=240;cfg.auto_clear=true;
        rc=i2s_new_channel(&cfg,&output,NULL);if(rc!=ESP_OK)return rc;
        i2s_std_config_t std={.clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(rate),
            .slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO),
            .gpio_cfg={.mclk=I2S_GPIO_UNUSED,.bclk=2,.ws=1,.dout=3,.din=I2S_GPIO_UNUSED}};
        rc=i2s_channel_init_std_mode(output,&std);if(rc!=ESP_OK)return rc;
        i2s_event_callbacks_t callbacks={.on_sent=sent};
        rc=i2s_channel_register_event_callback(output,&callbacks,NULL);if(rc!=ESP_OK)return rc;
        task=xTaskCreateStatic(writer,"bis_i2s",2048,NULL,6,stack,&tcb);
        if(!task)return ESP_ERR_NO_MEM;
    } else {
        i2s_std_clk_config_t clock=I2S_STD_CLK_DEFAULT_CONFIG(rate);
        rc=i2s_channel_reconfig_std_clock(output,&clock);if(rc!=ESP_OK)return rc;
    }
    channels=count;frames=rate/100u;
    atomic_store(&head,0);atomic_store(&tail,0);
    atomic_store(&drops,0);atomic_store(&errors,0);atomic_store(&underruns,0);
    atomic_store(&pushed,0);atomic_store(&consumed,0);
    atomic_store(&depth_sum,0);atomic_store(&depth_samples,0);atomic_store(&depth_max,0);
    atomic_store(&dma_blocks,0);atomic_store(&dma_bytes,0);
    atomic_store(&dma_first_us,0);atomic_store(&dma_last_us,0);
    rc=i2s_channel_enable(output);if(rc!=ESP_OK)return rc;
    atomic_store(&active,true);
    /* Startup prebuffer only; steady-state writer drains the fixed PCM ring. */
    ESP_LOGI("bis_i2s","ready rate=%u channels=%u pins WS1 BCLK2 DATA3 gain4 LOW amp_gain_db=12 pcm_scale=unity",rate,count);
    ESP_LOGI("bis_i2s","buffering prebuffer_frames=%u dma_buffers=%u dma_frame_samples=240",
        (unsigned)C3_CIS_RE_PCM_PREBUFFER_FRAMES,(unsigned)C3_CIS_RE_I2S_DMA_BUFFERS);
    return ESP_OK;
}
bool c3_bis_pcm_output_push(const int16_t *pcm,size_t bytes)
{
    if(!pcm || !atomic_load(&active) || bytes!=frames*channels*2u)return false;
    unsigned h=atomic_load_explicit(&head,memory_order_relaxed);
    unsigned t=atomic_load_explicit(&tail,memory_order_acquire);
    if(h-t>=SLOTS){atomic_fetch_add(&drops,1);return false;}
    for(unsigned i=0;i<frames;i++) {
        /* Unity PCM scale; preserve L/R, mono duplicated. */
        ring[h%SLOTS][2*i]=pcm[i*channels];
        ring[h%SLOTS][2*i+1]=pcm[i*channels+(channels==2u)];
    }
    unsigned depth=h+1-t;
    atomic_fetch_add(&pushed,1);
    atomic_fetch_add(&depth_sum,depth);atomic_fetch_add(&depth_samples,1);
    /* Only the producer updates the maximum. Snapshot is advisory. */
    if(depth>atomic_load(&depth_max))atomic_store(&depth_max,depth);
    atomic_store_explicit(&head,h+1,memory_order_release);
    if(atomic_load(&parked) && h+1-t>=C3_CIS_RE_PCM_PREBUFFER_FRAMES) {
        atomic_store(&parked,false);xTaskNotifyGive(task);
    }
    return true;
}
esp_err_t c3_bis_pcm_output_end(void)
{
    if(!output || !atomic_load(&active))return ESP_ERR_INVALID_STATE;
    atomic_store(&active,false);
    if(atomic_load(&parked) && atomic_load(&head)!=atomic_load(&tail)) {
        atomic_store(&parked,false);xTaskNotifyGive(task);
    }
    for(unsigned i=0;i<100 && !atomic_load(&parked);i++)vTaskDelay(pdMS_TO_TICKS(10));
    if(!atomic_load(&parked))return ESP_ERR_TIMEOUT;
    esp_err_t rc=i2s_channel_disable(output);
    ESP_LOGI("bis_i2s","stopped drops=%u underruns=%u errors=%u",atomic_load(&drops),atomic_load(&underruns),atomic_load(&errors));
    ESP_LOGI("bis_i2s","DMA observed blocks=%u bytes=%u span_us=%u",
        atomic_load(&dma_blocks),atomic_load(&dma_bytes),
        atomic_load(&dma_last_us)-atomic_load(&dma_first_us));
    unsigned samples=atomic_load(&depth_samples);
    ESP_LOGI("bis_i2s","queue pushed=%u consumed=%u depth_max=%u depth_mean_milli=%u",
        atomic_load(&pushed),atomic_load(&consumed),atomic_load(&depth_max),
        samples ? (unsigned)((uint64_t)atomic_load(&depth_sum)*1000u/samples) : 0u);
    return rc;
}

void c3_bis_pcm_output_log_progress(void)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || !atomic_load(&active)) return;
    ESP_LOGI("bis_i2s","progress pushed=%u consumed=%u drops=%u underruns=%u errors=%u dma_blocks=%u depth_max=%u",
        atomic_load(&pushed),atomic_load(&consumed),atomic_load(&drops),
        atomic_load(&underruns),atomic_load(&errors),atomic_load(&dma_blocks),
        atomic_load(&depth_max));
}

bool c3_bis_pcm_output_can_push(void)
{
    return atomic_load_explicit(&active,memory_order_acquire) &&
        atomic_load_explicit(&head,memory_order_relaxed)-atomic_load_explicit(&tail,memory_order_acquire)<SLOTS;
}
