#include "c3_bis_i2s_observer.h"
#include <assert.h>
#include <stdint.h>
uint32_t c3_i2s_copy_begin(void *,void *,size_t,const void *,size_t);
void c3_i2s_copy_end(uint32_t);
static int16_t pcm[960];
static void *const channel=(void *)1,*const buffer=(void *)16;
static c3_bis_pcm_tag_t tag={.generation=7,.timed=true,.first_sample=100,.presentation_hus=20000};
static unsigned callbacks;
static void completed(const c3_bis_i2s_completion_t *c,void *ctx) {
 assert(ctx==(void *)2 && c->generation==7 && c->samples==240);
 assert(c->local_us==123456 && c->frame.presentation_hus==20000);
 assert(c->block_first_sample==100 && c->frame.first_sample==100);
 ++callbacks;
}
static void reset(void) { c3_bis_i2s_observer_init(channel,7,2,240);c3_bis_i2s_observer_write(pcm,sizeof pcm,&tag); }
int main(void) {
 uint32_t ticket;
 reset();c3_bis_i2s_observer_bind(completed,(void *)2);ticket=c3_i2s_copy_begin(channel,buffer,0,pcm,960);assert(ticket);c3_i2s_copy_end(ticket);
 c3_bis_i2s_observer_eof(buffer,960,123456);assert(c3_bis_i2s_observer_drain()==1);
 c3_bis_i2s_observer_eof(buffer,960,123456);assert(c3_bis_i2s_observer_drain()==1); /* cleared */
 assert(callbacks==1);
 reset();ticket=c3_i2s_copy_begin(channel,buffer,0,pcm,480);assert(ticket);c3_i2s_copy_end(ticket);
 ticket=c3_i2s_copy_begin(channel,buffer,480,(uint8_t *)pcm+480,480);assert(ticket);
 c3_bis_i2s_observer_eof(buffer,960,123456);assert(c3_bis_i2s_observer_drain()==0); /* interrupt during copy */
 c3_i2s_copy_end(ticket);c3_bis_i2s_observer_eof(buffer,960,123456);assert(c3_bis_i2s_observer_drain()==0);
 reset();ticket=c3_i2s_copy_begin(channel,buffer,0,pcm,960);c3_i2s_copy_end(ticket);
 c3_bis_i2s_observer_write_end();ticket=c3_i2s_copy_begin(channel,buffer,0,pcm,960);c3_i2s_copy_end(ticket);
 c3_bis_i2s_observer_eof(buffer,960,123456);assert(c3_bis_i2s_observer_drain()==0); /* unowned write invalidates */
 reset();ticket=c3_i2s_copy_begin(channel,buffer,0,pcm,960);c3_i2s_copy_end(ticket);
 ticket=c3_i2s_copy_begin(channel,buffer,0,pcm,960);c3_i2s_copy_end(ticket);
 c3_bis_i2s_observer_eof(buffer,960,123456);assert(c3_bis_i2s_observer_drain()==0); /* overwrite before EOF */
 reset();tag.timed=false;c3_bis_i2s_observer_write(pcm,sizeof pcm,&tag);
 ticket=c3_i2s_copy_begin(channel,buffer,0,pcm,960);c3_i2s_copy_end(ticket);
 c3_bis_i2s_observer_eof(buffer,960,123456);assert(c3_bis_i2s_observer_drain()==0);
 tag.timed=true;tag.generation=6;reset();
 ticket=c3_i2s_copy_begin(channel,buffer,0,pcm,960);c3_i2s_copy_end(ticket);
 c3_bis_i2s_observer_eof(buffer,960,123456);assert(c3_bis_i2s_observer_drain()==0); /* stale generation */
 tag.generation=7;reset();
 for(unsigned i=0;i<40;i++) {
  ticket=c3_i2s_copy_begin(channel,buffer,0,pcm,960);c3_i2s_copy_end(ticket);
 }
 c3_bis_i2s_observer_eof(buffer,960,123456);
 assert(c3_bis_i2s_observer_drain()==0 && c3_bis_i2s_observer_faulted());
 reset();assert(!c3_bis_i2s_observer_faulted());
 return 0;
}
