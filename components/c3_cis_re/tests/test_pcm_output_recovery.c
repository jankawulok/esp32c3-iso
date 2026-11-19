#include <assert.h>
#include <string.h>
#include <setjmp.h>
#include "../c3_bis_pcm_output.c"
static unsigned preload_calls,enable_calls,disable_calls;
static int disable_error,preload_error,enable_error;static bool short_preload,ack=true;
int64_t esp_timer_get_time(void) {return 1000000;}
void vTaskDelay(unsigned ticks) {(void)ticks;if(ack)atomic_store(&parked,true);}
void xTaskNotifyGive(TaskHandle_t t) {(void)t;if(ack)atomic_store(&parked,true);}
int i2s_channel_disable(void *c) {(void)c;++disable_calls;return disable_error;}
int i2s_channel_enable(void *c) {
 (void)c;++enable_calls;
 if(reanchor_pending)assert(preload_calls==C3_CIS_RE_I2S_DMA_BUFFERS);
 return enable_error;
}
static jmp_buf writer_exit;
static unsigned notifications,writes;
static bool stop_during_write;
unsigned ulTaskNotifyTake(int clear,unsigned ticks) {
 (void)clear;(void)ticks;if(notifications++)longjmp(writer_exit,1);return 1;
}
int i2s_channel_write(void *c,const void *p,size_t n,size_t *w,unsigned ticks) {
 (void)c;(void)p;(void)ticks;++writes;*w=n;
 if(stop_during_write) {
  atomic_store(&discard_for_reanchor,true);atomic_store(&active,false);
 }
 return 0;
}
static void run_writer(void) {
 notifications=0;
 if(!setjmp(writer_exit))writer(NULL);
 assert(atomic_load(&parked));
}
int i2s_channel_preload_data(void *c,const void *p,size_t n,size_t *loaded) {
 (void)c;assert(n==960);const unsigned char *b=p;
 for(size_t i=0;i<n;i++)assert(!b[i]);
 ++preload_calls;*loaded=short_preload?n-1:n;return preload_error;
}
static void reset(void) {
 output=(void *)1;task=(void *)1;
 reanchor_pending=false;reanchor_failed=false;ack=true;
 preload_calls=enable_calls=disable_calls=0;disable_error=preload_error=enable_error=0;short_preload=false;
 writes=0;stop_during_write=false;frames=480;channels=2;
 atomic_store(&active,true);atomic_store(&parked,true);
 atomic_store(&head,3);atomic_store(&tail,0);atomic_store(&discard_for_reanchor,false);
}
int main(void) {
 /* Execute the real writer, not a synthetic parking acknowledgment. */
 reset();atomic_store(&discard_for_reanchor,true);atomic_store(&active,false);
 atomic_store(&parked,false);run_writer();
 assert(!writes && atomic_load(&tail)==atomic_load(&head));
 reset();atomic_store(&active,false);atomic_store(&parked,false);run_writer();
 assert(writes==3 && atomic_load(&tail)==atomic_load(&head)); /* normal drain */
 reset();stop_during_write=true;atomic_store(&parked,false);run_writer();
 assert(writes==1 && atomic_load(&tail)==atomic_load(&head)); /* in-flight copy */
 reset();assert(c3_bis_pcm_output_abort_for_reanchor()==ESP_OK);
 assert(!atomic_load(&active) && atomic_load(&head)==atomic_load(&tail));
 assert(disable_calls==1 && reanchor_pending);
 unsigned gen=atomic_load(&session_generation);
 assert(c3_bis_pcm_output_begin(48000,2)==ESP_OK);
 assert(preload_calls==C3_CIS_RE_I2S_DMA_BUFFERS && enable_calls==1);
 assert(atomic_load(&session_generation)!=gen && !reanchor_pending);
 assert(!atomic_load(&discard_for_reanchor));
 reset();ack=false;atomic_store(&parked,false);
 assert(c3_bis_pcm_output_abort_for_reanchor()==ESP_ERR_TIMEOUT);
 atomic_store(&parked,true);
 assert(c3_bis_pcm_output_begin(48000,2)==ESP_ERR_INVALID_STATE && !enable_calls);
 reset();disable_error=ESP_FAIL;
 assert(c3_bis_pcm_output_abort_for_reanchor()==ESP_FAIL);
 assert(c3_bis_pcm_output_begin(48000,2)==ESP_ERR_INVALID_STATE);
 reset();assert(c3_bis_pcm_output_abort_for_reanchor()==ESP_OK);
 enable_error=ESP_FAIL;
 assert(c3_bis_pcm_output_begin(48000,2)==ESP_FAIL);
 assert(c3_bis_pcm_output_begin(48000,2)==ESP_ERR_INVALID_STATE);
 for(unsigned i=0;i<2;i++) {
  reset();assert(c3_bis_pcm_output_abort_for_reanchor()==ESP_OK);
  if(i)short_preload=true;else preload_error=ESP_FAIL;
  assert(c3_bis_pcm_output_begin(48000,2)==ESP_FAIL && !enable_calls);
  assert(c3_bis_pcm_output_begin(48000,2)==ESP_ERR_INVALID_STATE);
 }
 return 0;
}
