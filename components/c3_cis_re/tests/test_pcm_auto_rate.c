#include <assert.h>
#include <stdio.h>
#include "../c3_bis_pcm_output.c"
static uint64_t fake_now;
static double actual_ppm;
static unsigned tune_calls;
static bool fail_tune,quantized;
void i2s_hal_calc_mclk_precise_division(uint32_t source,uint32_t requested,hal_utils_clk_div_t *d)
{
 /* Ideal rate for drift simulation, coarse10ppm fixture for no-op policy. */
 uint32_t target=requested;
 if(quantized) {
  int64_t delta=(int64_t)requested-12288000;
  int32_t ppm=(int32_t)(delta*1000000/12288000);
  int32_t coarse=(ppm+(ppm>=0?5:-5))/10*10;
  target=(uint32_t)(12288000+(int64_t)12288000*coarse/1000000);
 }
 *d=(hal_utils_clk_div_t){.integer=source/target,.denominator=target,.numerator=source%target};
}
int64_t esp_timer_get_time(void){return (int64_t)fake_now;}
void c3_bt_probe_time_read(uint32_t *c,uint32_t *f){uint64_t h=2*fake_now;*c=(uint32_t)(h/625);*f=(uint32_t)(h%625);}
void esp_rom_delay_us(uint32_t n){fake_now+=n;}
void vTaskDelay(unsigned n){fake_now+=n*1000u;}
void xTaskNotifyGive(void *t){(void)t;}
unsigned ulTaskNotifyTake(int c,unsigned n){(void)c;(void)n;return 0;}
int i2s_channel_enable(void *o){(void)o;return ESP_OK;}
int i2s_channel_disable(void *o){(void)o;return ESP_OK;}
int i2s_channel_preload_data(void *o,const void *p,size_t n,size_t *w){(void)o;(void)p;*w=n;return ESP_OK;}
int i2s_channel_write(void *o,const void *p,size_t n,size_t *w,unsigned t){(void)o;(void)p;(void)t;*w=n;return ESP_OK;}
int i2s_channel_get_info(void *o,i2s_chan_info_t *i){(void)o;i->sclk_hz=160000000;i->mclk_hz=12288000;return ESP_OK;}
int i2s_channel_tune_rate(void *o,const i2s_tuning_config_t *c,i2s_tuning_info_t *i)
{
 (void)o;assert(atomic_load(&output_started) && atomic_load(&active));
 assert(c->tune_mode==I2S_TUNING_MODE_SET && c->min_delta_mclk== -1229 && c->max_delta_mclk==1229);
 assert(c->tune_mclk_val>=12286771u && c->tune_mclk_val<=12289229u);++tune_calls;
 if(fail_tune)return ESP_FAIL;
 i->curr_mclk_hz=(int32_t)c->tune_mclk_val;i->delta_mclk_hz=i->curr_mclk_hz-12288000;
 actual_ppm=i->delta_mclk_hz*1000000.0/12288000.0;return ESP_OK;
}
void c3_bis_i2s_observer_init(void *c,uint32_t g,unsigned n,unsigned b){(void)c;(void)g;(void)n;(void)b;}
void c3_bis_i2s_observer_bind(c3_bis_i2s_completion_cb_t f,void *c){(void)f;(void)c;}
void c3_bis_i2s_observer_write(const void *p,size_t n,const c3_bis_pcm_tag_t *t){(void)p;(void)n;(void)t;}
void c3_bis_i2s_observer_write_end(void){}
void c3_bis_i2s_observer_eof(void *b,size_t n,uint32_t t){(void)b;(void)n;(void)t;}
uint32_t c3_bis_i2s_observer_drain(void){return 0;}
bool c3_bis_i2s_observer_faulted(void){return false;}
int main(void)
{
 output=(void *)1;task=(void *)1;fake_now=1000000;
 atomic_store(&parked,true);assert(c3_bis_pcm_output_begin(48000,2)==ESP_OK);
 uint32_t gen=atomic_load(&session_generation);
 assert(c3_playout_clock_observe(&output_clock,2000000,1000000,1000000));
 assert(c3_playout_clock_observe(&output_clock,4000000,2000000,2000000));
 /* Wide but admitted clock bracket: fresh anchors must keep enough samples
  * without lowering the 100us uncertainty guard or 20-sample minimum. */
 output_clock.uncertainty_us=25;
 atomic_store(&output_started,true);rate_origin_sample=0;rate_eof=0;
 double local=3000000;
 const uint32_t sample_count=C3_CIS_RE_I2S_RATE_CENTER?120000u:24000u;
 for(uint32_t n=1;n<=sample_count;n++) {
  local+=5000.0/(1.0+actual_ppm/1000000.0);fake_now=(uint64_t)(local+0.5);
  sample_clock();
  uint64_t frame=(uint64_t)n*240/480;
  rate_reference=(c3_bis_pcm_tag_t){.first_sample=frame*480,
   .presentation_hus=(uint64_t)(6000000.0+frame*20000.0*(1.0-29.0/1000000.0)+0.5),
   .generation=gen,.timed=true};
  dma_observation_t r={.buffer=1,.bytes=960,.local_us=(uint32_t)fake_now,.generation=gen,.ordinal=n};
  rate_observe(&r);assert(!rate_feedback.faulted);
 }
 fprintf(stderr,"auto center=%u calls=%u windows=%u ppm=%.2f\n",(unsigned)C3_CIS_RE_I2S_RATE_CENTER,tune_calls,atomic_load(&rate_windows),actual_ppm);
 assert(tune_calls>(C3_CIS_RE_I2S_RATE_CENTER?5u:20u) && atomic_load(&rate_windows)>100 && actual_ppm>25 && actual_ppm<35);
 assert(atomic_load(&rate_measured_windows)>=5 && atomic_load(&rate_measured_ppm)>20 && atomic_load(&rate_measured_ppm)<40);
 /* A public driver failure freezes correction; never repeatedly force a write. */
 fail_tune=true;assert(!rate_apply(50) && rate_feedback.faulted && atomic_load(&rate_errors)==1);
 unsigned before=tune_calls;
 dma_observation_t r={.buffer=1,.bytes=960,.local_us=(uint32_t)fake_now,.generation=gen,.ordinal=sample_count+1u};
 rate_observe(&r);assert(tune_calls==before);
 /* Lost DMA chronology independently faults, retaining the last clock. */
 rate_feedback.faulted=false;fail_tune=false;r.ordinal=sample_count+2u;
 rate_observe(&r);assert(rate_feedback.faulted && atomic_load(&rate_fault)==1 && tune_calls==before);
 /* A rounded-away correction must never reach the live driver. */
 rate_feedback.faulted=false;rate_origin_hz=12288000;rate_source_hz=160000000;
 atomic_store(&rate_actual_hz,12288000);atomic_store(&rate_command_ppm,0);quantized=true;
 before=tune_calls;
 assert(rate_apply(1) && rate_apply(2) && rate_apply(0));
 assert(tune_calls==before && atomic_load(&rate_noops)>=3 && !rate_feedback.faulted);
 assert(rate_apply(10) && tune_calls==before+1);
 puts("PCM automatic rate: PASS (actual task policy/API failure; mocked driver, no hardware)");
 return 0;
}
