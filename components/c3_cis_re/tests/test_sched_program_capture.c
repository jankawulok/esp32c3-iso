#include "c3_sched_program_capture.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void fixture(c3_sched_program_capture_image_t *s)
{
 memset(s,0,sizeof *s);s->software.raw[258]=16;
 for(unsigned i=0;i<16;i++) {
  s->software.raw[16*i+12]=1;
  s->hardware[16*i]=(uint8_t)i;s->hardware[16*i+1]=(uint8_t)(0xa0+i);
 }
}
int main(void)
{
 c3_sched_program_capture_image_t a,b,out,saved;fixture(&a);b=a;
 assert(c3_sched_program_capture_stable(&a,&b,&out));assert(!memcmp(&a,&out,sizeof a));
 for(unsigned slot=0;slot<16;slot++) {
  uint16_t word=0;assert(c3_sched_program_capture_control(&a,slot,&word));
  assert(word==(uint16_t)(slot|((0xa0+slot)<<8)));
 }
 memset(&out,0xa5,sizeof out);saved=out;
 for(unsigned byte=0;byte<sizeof a.software.raw;byte++) {
  b.software.raw[byte]^=1;assert(!c3_sched_program_capture_stable(&a,&b,&out));
  assert(!memcmp(&out,&saved,sizeof out));b.software.raw[byte]^=1;
 }
 for(unsigned byte=0;byte<sizeof a.hardware;byte++) {
  b.hardware[byte]^=1;assert(!c3_sched_program_capture_stable(&a,&b,&out));
  assert(!memcmp(&out,&saved,sizeof out));b.hardware[byte]^=1;
 }
 assert(!c3_sched_program_capture_stable(&a,&b,&a));
 assert(!c3_sched_program_capture_stable(&a,&b,&b));
 assert(!c3_sched_program_capture_stable(NULL,&b,&out));
 assert(!c3_sched_program_capture_stable(&a,NULL,&out));
 assert(!c3_sched_program_capture_stable(&a,&b,NULL));
 a.software.raw[258]=17;b=a;assert(!c3_sched_program_capture_stable(&a,&b,&out));
 fixture(&a);a.software.raw[12]=2;b=a;assert(!c3_sched_program_capture_stable(&a,&b,&out));
 uint16_t word=0xaced;
 assert(!c3_sched_program_capture_control(&a,0,&word)&&word==0xaced);
 fixture(&a);assert(!c3_sched_program_capture_control(&a,16,&word)&&word==0xaced);
 memset(&a,0,sizeof a);b=a;assert(c3_sched_program_capture_stable(&a,&b,&out));
 assert(!c3_sched_program_capture_control(&a,0,&word)&&word==0xaced);
 assert(!c3_sched_program_capture_control(NULL,0,&word));
 assert(!c3_sched_program_capture_control(&a,0,NULL));
 c3_sched_program_capture_t state={0},before=state;bool exclusive=false;
 memset(&out,0xa5,sizeof out);saved=out;
 assert(!c3_sched_program_capture_native_mapping());
 assert(!c3_sched_program_capture_native_prepare(&state,NULL,NULL,NULL,NULL));
 assert(!c3_sched_program_capture_native_read(&state,&out));
 assert(!c3_sched_program_capture_native_frame(&state,&out.software,&exclusive));
 assert(!memcmp(&state,&before,sizeof state)&&!memcmp(&out,&saved,sizeof out)&&!exclusive);
 assert(!c3_sched_program_capture_native_read(NULL,NULL));
 assert(!c3_sched_program_capture_native_frame(NULL,NULL,NULL));
 puts("program capture: PASS (full-image mutation refusal, 16 controls, OFF preservation; no native reads)");
}
