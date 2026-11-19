#include "c3_bis_rate_feedback.h"
#include <assert.h>
#include <stdio.h>
static void simulation(int drift)
{
 c3_bis_rate_feedback_t s;assert(c3_bis_rate_feedback_init(&s,1));
 double phase=40;int32_t command=0;
 for(unsigned n=1;n<=200u*1800u;n++) {
  phase+=(drift-command)/200.0;
  int32_t before=command;
  bool update=c3_bis_rate_feedback_sample(&s,1,(uint64_t)n*5000u,(int32_t)phase,10,true,&command);
  assert(!s.faulted && command>=-100 && command<=100);
  if(update)assert(command-before>=-1 && command-before<=1);
  assert(phase> -2000 && phase<2000);
 }
 assert(command>=drift-2 && command<=drift+2);
}
int main(void)
{
 simulation(29);simulation(-50);simulation(50);simulation(0);
 c3_bis_rate_feedback_t s;assert(c3_bis_rate_feedback_init(&s,1));int32_t command=999;
 assert(!c3_bis_rate_feedback_sample(&s,2,1000,0,0,true,&command) && command==999);
 assert(!c3_bis_rate_feedback_sample(&s,1,1000,0,0,false,&command));
 assert(!c3_bis_rate_feedback_sample(&s,1,1000,0,0,true,&command));
 assert(!c3_bis_rate_feedback_sample(&s,1,1000,0,0,true,&command) && s.faulted);
 assert(!c3_bis_rate_feedback_sample(&s,1,2000,0,0,true,&command) && command==999);
 c3_bis_pcm_tag_t t={.first_sample=480,.presentation_hus=100,.generation=1,.timed=true};uint64_t target=999;
 assert(c3_bis_rate_physical_target(&t,1,0,1,&target) && target==(625ULL<<28)-9900);
 assert(c3_bis_rate_physical_target(&t,1,0,2,&target) && target==100);
 assert(c3_bis_rate_physical_target(&t,1,0,3,&target) && target==10100);
 t.plc=true;target=999;assert(!c3_bis_rate_physical_target(&t,1,0,3,&target) && target==999);
 t.plc=false;assert(!c3_bis_rate_physical_target(&t,1,0,100,&target));
 assert(!c3_bis_rate_physical_target(&t,1,UINT64_MAX,1,&target));
 puts("rate feedback: PASS (synthetic30min drift, wrap, stale/discontinuity guards)");return 0;
}
