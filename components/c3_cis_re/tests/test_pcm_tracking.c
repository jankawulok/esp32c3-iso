#include "c3_bis_pcm_tracking.h"
#include <assert.h>
#include <string.h>
#include <stdint.h>
int main(void) {
 c3_bis_pcm_timeline_t s={.generation=7};c3_bis_pcm_tag_t t;
 assert(c3_bis_pcm_tag_next(&s,480,0xfffffff0u,true,65535,100,true,&t));
 assert(t.first_sample==0 && t.plc && t.generation==7);
 assert(c3_bis_pcm_tag_next(&s,480,10,true,0,20100,false,&t));
 assert(t.first_sample==480 && t.enqueue_us==10);
 assert(c3_bis_pcm_tag_next(&s,480,20,true,3,80100,false,&t));
 assert(t.first_sample==1920); /* two absent intervals preserved */
 c3_bis_pcm_timeline_t before=s;c3_bis_pcm_tag_t old=t;
 assert(!c3_bis_pcm_tag_next(&s,480,30,true,3,0,false,&t));
 assert(!memcmp(&s,&before,sizeof s) && !memcmp(&t,&old,sizeof t));
 assert(!c3_bis_pcm_tag_next(&s,480,30,true,2,0,false,&t));
 assert(c3_bis_pcm_tag_next(&s,480,30,false,0,0,false,&t) && !t.timed);
 assert(c3_bis_pcm_tag_next(&s,480,40,true,100,0,false,&t));
 s.next_sample=UINT64_MAX-100;
 before=s;assert(!c3_bis_pcm_tag_next(&s,480,50,false,0,0,false,&t));
 assert(!memcmp(&s,&before,sizeof s));
 assert(!c3_bis_pcm_tag_next(NULL,480,0,false,0,0,false,&t));
 assert(!c3_bis_pcm_tag_next(&s,0,0,false,0,0,false,&t));
 return 0;
}
