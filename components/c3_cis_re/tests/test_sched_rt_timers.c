#include "c3_sched_rt_timers.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
 const uint32_t coarse[]={0,0x0fffffff,0x10000000,UINT32_MAX};
 for(unsigned c=0;c<4;c++) {
  assert(c3_sched_rt_hs_target_valid(coarse[c])==(c!=2));
  for(unsigned fine=0;fine<625;fine++)
   assert(c3_sched_rt_hus_target_valid((c3_iso_timer_target_t){coarse[c],fine})==
    (c<2||(c==3&&!fine)));
  assert(!c3_sched_rt_hus_target_valid((c3_iso_timer_target_t){coarse[c],625}));
  assert(!c3_sched_rt_hus_target_valid((c3_iso_timer_target_t){coarse[c],UINT32_MAX}));
 }
 c3_sched_rt_timers_t context,before;memset(&context,0x5a,sizeof context);before=context;
 c3_sched_rt_clock_t clock={0};c3_sched_alarm_service_t hs={0},hs_before=hs;
 c3_sched_timer_service_t hus={0},hus_before=hus;
 assert(!c3_sched_rt_timers_native_bind(&context,&clock,&hs,&hus));
 assert(!memcmp(&context,&before,sizeof context)&&!memcmp(&hs,&hs_before,sizeof hs)&&!memcmp(&hus,&hus_before,sizeof hus));
 assert(!c3_sched_rt_timers_native_bind(NULL,&clock,&hs,&hus));
 assert(!c3_sched_rt_timers_native_bind(&context,NULL,&hs,&hus));
 puts("RT timers: PASS (2500 valid-range cases, disable/fine boundaries, native OFF preserves outputs)");
}
