#include "c3_bis_i2s_rate_plan.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define CLOCK_IRAM IRAM_ATTR
#else
#define CLOCK_IRAM
#endif
#include <stddef.h>
static c3_i2s_rate_level_t level(uint32_t source,uint32_t nominal,unsigned n,unsigned a,unsigned b)
{
    if(!b)a=1;
    c3_i2s_rate_level_t v={.integer=n,.a=a,.b=b};
    if(b) {
        v.yn1=2*b>a;v.z=v.yn1?a-b:b;
        v.x=a/v.z-1;v.y=a%v.z;
    }
    int64_t den=(int64_t)nominal*(n*a+b);
    int64_t num=(int64_t)source*a-den;
    v.actual_ppb=(int32_t)(num*1000000000LL/den);
    return v;
}
/* Continued-fraction convergents and final bounded semiconvergent give the
 * two nearest fractions with denominator<=511. Avoid511 software64bit divides
 * in the high-priority writer; exhaustive-search oracle remains in tests. */
static void bracket(uint64_t num,uint64_t den,unsigned *la,unsigned *lb,unsigned *ha,unsigned *hb)
{
 uint64_t p0=0,q0=1,p1=1,q1=0,n=num,d=den;
 while(d) {
  uint64_t a=n/d,q2=q0+a*q1;
  if(q2>511u)break;
  uint64_t p2=p0+a*p1;
  p0=p1;q0=q1;p1=p2;q1=q2;
  uint64_t next=n-a*d;n=d;d=next;
 }
 if(!d){*la=*ha=(unsigned)q1;*lb=*hb=(unsigned)p1;return;}
 uint64_t k=(511u-q0)/q1;
 uint64_t ap=q0+k*q1,bp=p0+k*p1;
 if(bp*q1<=p1*ap) {*la=(unsigned)ap;*lb=(unsigned)bp;*ha=(unsigned)q1;*hb=(unsigned)p1;}
 else {*la=(unsigned)q1;*lb=(unsigned)p1;*ha=(unsigned)ap;*hb=(unsigned)bp;}
}
bool c3_i2s_rate_plan(uint32_t source,uint32_t nominal,int32_t ppm,c3_i2s_rate_plan_t *out)
{
    if(!out || !source || source>200000000u || !nominal || nominal>50000000u || ppm< -100 || ppm>100)return false;
    uint64_t scale=(uint64_t)source*1000000u;
    unsigned n=source/nominal;
    /* Full proposed correction range must retain its integer divider. */
    if(n<2 || n>=256 || scale/((uint64_t)nominal*999900u)!=n ||
       scale/((uint64_t)nominal*1000100u)!=n)return false;
    uint64_t target=(uint64_t)nominal*(uint64_t)(1000000+ppm);
    uint64_t remainder=scale-(uint64_t)n*target;
    unsigned hi_a,hi_b,lo_a,lo_b;
    bracket(remainder,target,&hi_a,&hi_b,&lo_a,&lo_b);
    if(lo_b>=lo_a)return false;
    c3_i2s_rate_plan_t plan={.low=level(source,nominal,n,lo_a,lo_b),
        .high=level(source,nominal,n,hi_a,hi_b),.requested_ppm=ppm};
    if(plan.high.actual_ppb<plan.low.actual_ppb)return false;
    int64_t difference=(int64_t)plan.high.actual_ppb-plan.low.actual_ppb;
    int64_t weight=(int64_t)ppm*1000-plan.low.actual_ppb;
    if(weight<0)weight=0;
    if(weight>difference)weight=difference;
    plan.high_weight=(uint32_t)weight;plan.weight_total=(uint32_t)difference;
    *out=plan;return true;
}
bool CLOCK_IRAM c3_i2s_rate_plan_next(c3_i2s_rate_plan_t *p,c3_i2s_rate_level_t *out)
{
    if(!p || !out || p->high_weight>p->weight_total || p->accumulator>p->weight_total)return false;
    uint64_t sum=(uint64_t)p->accumulator+p->high_weight;
    bool high=p->weight_total && sum>=p->weight_total;
    if(high)sum-=p->weight_total;
    p->accumulator=(uint32_t)sum;*out=high?p->high:p->low;return true;
}
