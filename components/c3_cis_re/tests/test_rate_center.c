#include "c3_bis_rate_center.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
static void simulate(int drift)
{
 c3_bis_rate_center_t s={0};int32_t command=0;int64_t phase=0;uint64_t prior=0;
 for(unsigned sec=1;sec<=1800;sec++) {
  phase+=drift-command;
  int noise=(int)(sec%7)*8-24;int32_t next=999;
  if(c3_bis_rate_center_observe(&s,(uint64_t)sec*1000000,(int32_t)phase+noise,&next)) {
   assert(abs(next-command)<=15 && (!prior || (uint64_t)sec*1000000-prior>=15000000));
   prior=(uint64_t)sec*1000000;command=next;
  }
  assert(llabs(phase)<2000 && command>=-100 && command<=100);
 }
 assert(abs(command-drift)<=3 && llabs(phase)<200 && s.windows>80);
}
int main(void)
{
 simulate(0);simulate(29);simulate(-50);simulate(50);
 c3_bis_rate_center_t s={0};int32_t out=999;
 assert(!c3_bis_rate_center_observe(&s,1000000,0,&out));
 assert(!c3_bis_rate_center_observe(&s,2000000,500,&out) && s.resets==1 && out==999);
 assert(!c3_bis_rate_center_observe(&s,2000000,500,&out) && s.resets==2);
 assert(!c3_bis_rate_center_observe(&s,6000000,500,&out) && s.resets==3);
 puts("slow rate center: PASS (30min drift/jitter, bounded steps, discontinuities)");
}
