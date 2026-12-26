#include <assert.h>
#include <string.h>
#include <setjmp.h>
#include "../c3_bis_pcm_output.c"
static uint64_t now_us;
static jmp_buf writer_exit;
static bool writer_test,allow_silence,injected,recover_phase_test;
static unsigned writer_notifications,writer_calls,delay_calls;
static uint64_t inject_time,next_target;
static const int16_t *last_written_pcm;
static void queue_one(uint16_t,uint64_t);
static unsigned enables,disables,preloads;
static bool short_load,cancel_wait,untimed,fail_enable,right_only,fail_tune;
int64_t esp_timer_get_time(void){return (int64_t)now_us++;}
int i2s_channel_get_info(void *o,i2s_chan_info_t *i)
{(void)o;i->sclk_hz=160000000;i->mclk_hz=12288000;return ESP_OK;}
int i2s_channel_tune_rate(void *o,const i2s_tuning_config_t *c,i2s_tuning_info_t *i)
{
 (void)o;assert(!enables && !atomic_load(&output_started));
 assert(c->tune_mode==I2S_TUNING_MODE_SET && c->max_delta_mclk==1229 && c->min_delta_mclk== -1229);
 assert(c->tune_mclk_val==(C3_CIS_RE_I2S_START_RATE_PPM>0?12288356u:12287644u));
 if(fail_tune)return ESP_FAIL;
 i->curr_mclk_hz=(int32_t)c->tune_mclk_val;i->delta_mclk_hz=i->curr_mclk_hz-12288000;return ESP_OK;
}
void c3_bt_probe_time_read(uint32_t *c,uint32_t *f)
{uint64_t h=(2u*now_us)% (625ULL<<28);*c=(uint32_t)(h/625);*f=(uint32_t)(h%625);}
void esp_rom_delay_us(uint32_t n){now_us+=n;}
void vTaskDelay(unsigned n){now_us+=1000u*n;if(cancel_wait)atomic_store(&active,false);
 if(writer_test){++delay_calls;if(inject_time && now_us>=inject_time){inject_time=0;injected=true;
  if(recover_phase_test){queue_one(2,next_target);queue_one(3,next_target+20000u);}else queue_one(2,next_target);}}}
void xTaskNotifyGive(void *t){(void)t;}
unsigned ulTaskNotifyTake(int c,unsigned n){(void)c;(void)n;
 if(writer_test && writer_notifications++)longjmp(writer_exit,1);return 1;}
int i2s_channel_enable(void *o){(void)o;++enables;return fail_enable?ESP_FAIL:ESP_OK;}
int i2s_channel_disable(void *o){(void)o;++disables;return ESP_OK;}
int i2s_channel_preload_data(void *o,const void *p,size_t n,size_t *loaded)
{
 (void)o;assert(n==1920);const int16_t *pcm=p;
 /* Production mono packing duplicates the sample into both I2S slots. */
 for(unsigned i=0;i<480;i++)assert(pcm[2*i]==(right_only?0:(int16_t)i) && pcm[2*i+1]==(int16_t)i);
 ++preloads;now_us+=5;*loaded=short_load?n-4:n;return ESP_OK;
}
int i2s_channel_write(void *o,const void *p,size_t n,size_t *w,unsigned t)
{(void)o;(void)t;*w=n;
 if(writer_test){assert(allow_silence || p!=silence);last_written_pcm=(const int16_t *)p;++writer_calls;now_us+=10000;
  if(recover_phase_test){
   if(writer_calls==2)inject_time=now_us+2000u;
   if(writer_calls==3)atomic_store(&active,false);
  } else {
   if(writer_calls==1)inject_time=now_us+(allow_silence?10000u:6000u);
   if(writer_calls==2)atomic_store(&active,false);
  }}
 return ESP_OK;}
static void reset(void)
{
 output=(void *)1;task=(void *)1;now_us=1000000;
 reanchor_pending=reanchor_failed=false;start_preloaded=false;
 atomic_store(&active,false);atomic_store(&parked,true);
 atomic_store(&output_started,false);
 writer_test=allow_silence=injected=recover_phase_test=false;writer_notifications=writer_calls=delay_calls=0;inject_time=0;last_written_pcm=NULL;
 enables=disables=preloads=0;short_load=cancel_wait=untimed=fail_enable=right_only=fail_tune=false;
}
static void queue_one(uint16_t counter,uint64_t target)
{
 int16_t pcm[480];for(unsigned i=0;i<480;i++)pcm[i]=(int16_t)i;
 assert(c3_bis_pcm_output_push_timed(pcm,sizeof pcm,counter,target,false));
}
static void queue_frame(uint64_t target)
{ queue_one(1,target);queue_one(2,(target+20000u)%(625ULL<<28)); }
int main(void)
{
 uint64_t out=999;
 assert(c3_playout_start_target_buffered(8000,2000,625ULL<<28,1000,1002,&out));
 out=999;assert(!c3_playout_start_target_buffered(5999,2000,625ULL<<28,1000,1002,&out) && out==999);

 assert(c3_playout_start_target(22000,2000,625ULL<<28,1000,1002,&out) && out==11001);
 assert(c3_playout_start_target(12900,2000,625ULL<<28,1000,1002,&out) && out==6451); /* 10900 hus = 5.45ms post-decode B2c2 */
 assert(c3_playout_start_target(10000,2000,625ULL<<28,1000,1002,&out) && out==5001); /* 8000 hus = 4.0ms boundary */
 out=999;assert(!c3_playout_start_target(9999,2000,625ULL<<28,1000,1002,&out) && out==999);
 out=999;assert(!c3_playout_start_target(8000,2000,625ULL<<28,1000,1002,&out) && out==999); /* 6000 hus = 3.0ms too tight */
 out=999;assert(!c3_playout_start_target(1000,2000,625ULL<<28,1000,1002,&out) && out==999);
 assert(!c3_playout_start_target(22000,2000,625ULL<<28,1000,1051,&out) && out==999);
 assert(!c3_playout_start_target(72001,2000,625ULL<<28,1000,1002,&out));
 assert(c3_playout_start_target(10000,(625ULL<<28)-10000,625ULL<<28,1000,1002,&out) && out==11001);
 assert(!c3_playout_start_target(22000,2000,625ULL<<28,UINT64_MAX-4,UINT64_MAX,&out));
 reset();assert(c3_bis_pcm_output_begin(48000,1)==ESP_OK && !enables);
 uint64_t target=now_us+5450;queue_one(1,target*2u);
 /* A single full frame with 5.45ms post-decode runway (10ms pres_delay B2c2) starts cleanly. */
 assert(presentation_start(0,ring[0],1920));
 assert(enables==1 && preloads==1 && atomic_load(&output_started));
 assert(now_us>=target && now_us<target+20 && atomic_load(&tail)==1);
 assert(refill_wait_until>now_us+7900u && refill_wait_until<=now_us+8000u);
 atomic_store(&tail,atomic_load(&head)); /* mock the next frame having drained */
 atomic_store(&parked,true);assert(c3_bis_pcm_output_end()==ESP_OK && disables==1);
 reset();assert(c3_bis_pcm_output_begin(48000,1)==ESP_OK);
 target=now_us+3500;queue_one(1,target*2u);
 assert(presentation_start(0,ring[0],1920) && !enables && !preloads);
 queue_one(2,(target+10000u)*2u);
 assert(presentation_start(0,ring[0],1920) && enables==1 && preloads==1);
 reset();assert(c3_bis_pcm_output_begin(48000,1)==ESP_OK);queue_frame(2u*(now_us-1000));
 assert(presentation_start(0,ring[0],1920));
 assert(!preloads && !enables && atomic_load(&tail)==1 && atomic_load(&start_skipped)==1);
 for(unsigned failure=0;failure<3;failure++) {
  reset();assert(c3_bis_pcm_output_begin(48000,1)==ESP_OK);
  queue_frame(2u*(now_us+10000));
  short_load=failure==0;fail_enable=failure==1;cancel_wait=failure==2;
  assert(!presentation_start(0,ring[0],1920));
  assert(reanchor_failed && !atomic_load(&output_started));
  atomic_store(&active,false);atomic_store(&parked,true);
  assert(c3_bis_pcm_output_begin(48000,1)==ESP_ERR_INVALID_STATE);
 }
 reset();assert(c3_bis_pcm_output_begin(48000,1)==ESP_OK);
 assert(c3_bis_pcm_output_end()==ESP_OK && !disables); /* READY, never enabled */
 reset();assert(c3_bis_pcm_output_begin(48000,2)==ESP_OK);
 right_only=true;int16_t stereo[960];
 for(unsigned i=0;i<480;i++){stereo[2*i]=0;stereo[2*i+1]=(int16_t)i;}
 uint64_t stereo_target=2u*(now_us+10000);
 assert(c3_bis_pcm_output_push_timed(stereo,sizeof stereo,1,stereo_target,false));
 assert(c3_bis_pcm_output_push_timed(stereo,sizeof stereo,2,stereo_target+20000u,false));
 assert(presentation_start(0,ring[0],1920) && enables==1);
#if C3_CIS_RE_I2S_START_RATE_PPM != 0
 reset();fail_tune=true;assert(c3_bis_pcm_output_begin(48000,1)==ESP_FAIL && !enables);
 assert(reanchor_failed);
#endif
 /* Real writer loop: a producer6ms late is admitted while queued DMA audio
  * remains. A producer10ms late hits the bounded8ms wait, not an endless spin. */
 for(unsigned timeout=0;timeout<2;timeout++) {
  reset();assert(c3_bis_pcm_output_begin(48000,1)==ESP_OK);
  next_target=2u*(now_us+20000u);queue_one(1,next_target-20000u);
  atomic_store(&output_started,true);refill_wait_until=0;
  writer_test=true;allow_silence=timeout!=0;
  if(!setjmp(writer_exit))writer(NULL);
  assert(writer_calls==2 && atomic_load(&parked));
  assert(atomic_load(&underruns)==timeout);
  assert(timeout?(!injected && delay_calls>=8):(injected && delay_calls>=6));
  writer_test=false;
 }
 /* Startup already has a full preloaded ring. A6ms-late first refill must
  * not insert a10ms silence frame and permanently shift the output epoch. */
 reset();assert(c3_bis_pcm_output_begin(48000,1)==ESP_OK);
 atomic_store(&output_started,true);refill_wait_until=now_us+8000u;
 next_target=2u*(now_us+10000u);inject_time=now_us+6000u;writer_test=true;
 if(!setjmp(writer_exit))writer(NULL);
 assert(writer_calls==2 && injected && atomic_load(&underruns)==0);
 writer_test=false;
 reset();assert(c3_bis_pcm_output_begin(48000,1)==ESP_OK);
 next_target=2u*(now_us+20000u);queue_one(1,next_target-20000u);
 atomic_store(&output_started,true);refill_wait_until=0;
 writer_test=true;allow_silence=true;recover_phase_test=true;
 if(!setjmp(writer_exit))writer(NULL);
 assert(writer_calls==3 && atomic_load(&parked));
 assert(atomic_load(&underruns)==1 && atomic_load(&phase_drops)==1 && atomic_load(&consumed)==3);
 assert(last_written_pcm!=silence);
 writer_test=false;
 reset();assert(c3_bis_pcm_output_begin(24000,1)==ESP_ERR_INVALID_STATE);
 return 0;
}
