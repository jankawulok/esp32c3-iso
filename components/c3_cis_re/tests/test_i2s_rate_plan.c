#include "c3_bis_i2s_rate_plan.h"
#include "c3_bis_playout_model.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
static void check_level(c3_i2s_rate_level_t l) {
 assert(l.integer>=2 && l.integer<256 && l.a<512 && l.b<l.a);
 if(l.b) {
  unsigned a=l.z*(l.x+1)+l.y;
  assert(a==l.a && (l.yn1?a-l.z:l.z)==l.b);
  assert(l.x<512 && l.y<512 && l.z<512);
 }
}
static void simulate_quantized(int drift) {
 c3_playout_shadow_t shadow={0};int32_t command=0;int64_t phase_milli_us=0;
 assert(!c3_playout_shadow_observe(&shadow,1,0,0,10,true,&command));
 for(unsigned sec=1;sec<=1800;sec++) {
  c3_i2s_rate_plan_t plan;assert(c3_i2s_rate_plan(160000000,12288000,command,&plan));
  int64_t ppb=0;
  for(unsigned block=0;block<200;block++) { c3_i2s_rate_level_t v;assert(c3_i2s_rate_plan_next(&plan,&v));ppb+=v.actual_ppb; }
  phase_milli_us+=(int64_t)drift*1000-ppb/200;
  assert(llabs(phase_milli_us)<2000000);
  assert(c3_playout_shadow_observe(&shadow,1,(uint64_t)sec*1000000,
      (int32_t)(phase_milli_us/1000),10,true,&command));
 }
 assert(llabs(phase_milli_us)<500000 && abs(command-drift)<12);
}
/* Independent rational-rate oracle; do not reuse rounded diagnostic ppb. */
static long double exact_ppb(c3_i2s_rate_level_t v, unsigned source, unsigned nominal) {
 return ((long double)source*v.a/((long double)nominal*(v.integer*v.a+v.b))-1)*1000000000.0L;
}
static void simulate_gradual_drift_reversal(void) {
 c3_playout_shadow_t shadow={0};int32_t command=0;long double phase_us=0;
 assert(!c3_playout_shadow_observe(&shadow,1,0,0,10,true,&command));
 for(unsigned sec=1;sec<=3600;sec++) {
  int drift=sec<=1800?50:(sec<2800?50-(int)(sec-1800)/10:-50);
  c3_i2s_rate_plan_t p;assert(c3_i2s_rate_plan(160000000,12288000,command,&p));
  long double sum=0;
  for(unsigned block=0;block<200;block++) {
   c3_i2s_rate_level_t v;assert(c3_i2s_rate_plan_next(&p,&v));
   sum+=exact_ppb(v,160000000,12288000);
  }
  phase_us+=drift-sum/200000.0L;
  assert(fabsl(phase_us)<2000);
  assert(c3_playout_shadow_observe(&shadow,1,(uint64_t)sec*1000000,
      (int32_t)phase_us,10,true,&command));
 }
 assert(fabsl(phase_us)<500 && abs(command+50)<12);
}
/* Original exhaustive search is an independent oracle for the fast planner. */
static void exhaustive(c3_i2s_rate_plan_t p,unsigned source,unsigned nominal,int ppm)
{
 uint64_t target=(uint64_t)nominal*(1000000+ppm);
 uint64_t rem=(uint64_t)source*1000000u-p.low.integer*target;
 unsigned ha=1,hb=0,la=1,lb=1;
 for(unsigned a=1;a<512;a++) {
  uint64_t x=rem*a;unsigned f=(unsigned)(x/target),c=f+(x%target!=0);
  if(f<a && (uint64_t)f*ha>(uint64_t)hb*a){ha=a;hb=f;}
  if(c<a && (uint64_t)c*la<(uint64_t)lb*a){la=a;lb=c;}
 }
 assert((uint64_t)p.low.a*lb==(uint64_t)p.low.b*la);
 assert((uint64_t)p.high.a*hb==(uint64_t)p.high.b*ha);
}
int main(void) {
 unsigned rates[]={16000,24000,32000,44100,48000};
 for(unsigned r=0;r<5;r++)for(int ppm=-100;ppm<=100;ppm++) {
  uint32_t source=160000000,nominal=rates[r]*256;
  c3_i2s_rate_plan_t p;assert(c3_i2s_rate_plan(source,nominal,ppm,&p));
  check_level(p.low);check_level(p.high);exhaustive(p,source,nominal,ppm);
  uint64_t target=(uint64_t)nominal*(uint64_t)(1000000+ppm);
  assert((uint64_t)source*p.low.a*1000000u<=target*(p.low.integer*p.low.a+p.low.b));
  assert((uint64_t)source*p.high.a*1000000u>=target*(p.high.integer*p.high.a+p.high.b));
  int64_t total=0;long double exact_total=0;
  for(unsigned i=0;i<10000;i++) {
   c3_i2s_rate_level_t v;assert(c3_i2s_rate_plan_next(&p,&v));
   assert(!memcmp(&v,&p.low,sizeof v) || !memcmp(&v,&p.high,sizeof v));total+=v.actual_ppb;
   exact_total+=exact_ppb(v,source,nominal);
  }
  /* Rounding contributes <1 ppb; finite selector run contributes one gap/run. */
  assert(fabsl(exact_total/10000-(long double)ppm*1000)<=
      (p.high.actual_ppb-p.low.actual_ppb)/10000.0L+2);
  int64_t error=total/10000-(int64_t)ppm*1000;
  assert(llabs(error)<=(p.high.actual_ppb-p.low.actual_ppb)/10000+2);
 }
 c3_i2s_rate_plan_t p={0},before=p;
 assert(!c3_i2s_rate_plan(160000000,16000000,0,&p)); /* integer boundary */
 assert(!memcmp(&p,&before,sizeof p));
 assert(!c3_i2s_rate_plan(0,12288000,0,&p));
 assert(!c3_i2s_rate_plan(160000000,12288000,101,&p));
 simulate_quantized(50);simulate_quantized(-50);simulate_gradual_drift_reversal();
 return 0;
}
