#include "c3_sched_rt.h"
#include "c3_sched_slice.h"
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool  valid(const c3_sched_slice_t *s)
{return s&&s->generation&&s->revision&&s->configured_rows<=C3_SCHED_SLICE_ROWS&&
 !(s->periodic_mask&~((1u<<s->configured_rows)-1u));}
static C3_SCHED_RT uint32_t  get32(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static C3_SCHED_RT uint16_t  get16(const uint8_t *p){return (uint16_t)p[0]|((uint16_t)p[1]<<8);}
static C3_SCHED_RT c3_sched_slice_result_t  calculate(const c3_sched_slice_t *s)
{
 if(!s->periodic_mask) {
  return (c3_sched_slice_result_t){.deadline_raw=s->foreground_raw,.max_hus=s->max_hus,.scan_restart=false};
 }
 uint16_t min_slots=UINT16_MAX;
 for(unsigned i=0;i<s->configured_rows;i++)if(s->periodic_mask&(1u<<i)) {
  uint32_t period=s->rows[i].period_raw;
  if(period) {
   uint16_t slots=(uint16_t)(period-s->rows[i].duration_hus/625u);
   if(slots>2)slots=(uint16_t)(slots-2);
   if(slots<min_slots)min_slots=slots;
  }
 }
 uint32_t cap=(uint32_t)min_slots*625u;
 c3_sched_slice_result_t r={.deadline_raw=s->foreground_raw,
 .max_hus=cap<s->max_hus?(uint16_t)cap:s->max_hus,.scan_restart=false};
 return r;
}
static C3_SCHED_RT bool  writable(c3_sched_slice_t *s,c3_sched_slice_result_t *out)
{return valid(s)&&out&&!overlap(s,sizeof *s,out,sizeof *out)&&s->revision!=UINT32_MAX;}
C3_SCHED_RT bool  c3_sched_slice_init(c3_sched_slice_t *s,uint32_t g,uint8_t rows,uint16_t max_hus)
{
 if(!s||!g||rows>C3_SCHED_SLICE_ROWS)return false;
 *s=(c3_sched_slice_t){.generation=g,.revision=1,.configured_rows=rows,.max_hus=max_hus,.foreground_raw=UINT32_MAX};return true;
}
C3_SCHED_RT bool  c3_sched_slice_import(const void *raw,size_t n,uint32_t g,uint8_t rows,c3_sched_slice_t *out)
{
 if(!raw||!out||n<96||!g||rows>C3_SCHED_SLICE_ROWS||overlap(raw,n,out,sizeof *out))return false;
 const uint8_t *p=raw;
 c3_sched_slice_t r={.generation=g,.revision=1,.background_mask=p[0],.configured_rows=rows,
 .foreground_raw=get32(p+4),.periodic_mask=get32(p+8),.max_hus=get16(p+92),.opaque94=get16(p+94)};
 for(unsigned i=0;i<3;i++)r.opaque1[i]=p[i+1];
 for(unsigned i=0;i<C3_SCHED_SLICE_ROWS;i++)r.rows[i]=(c3_sched_slice_row_t){get32(p+12+8*i),get16(p+16+8*i),get16(p+18+8*i)};
 if(!valid(&r))return false;
 *out=r;return true;
}
C3_SCHED_RT bool  c3_sched_slice_valid(const c3_sched_slice_t *s){return valid(s);}
C3_SCHED_RT bool  c3_sched_slice_compute(const c3_sched_slice_t *s,c3_sched_slice_result_t *out)
{if(!valid(s)||!out||overlap(s,sizeof *s,out,sizeof *out))return false;*out=calculate(s);return true;}
C3_SCHED_RT bool  c3_sched_slice_background(c3_sched_slice_t *s,uint8_t id,bool add,c3_sched_slice_result_t *out)
{
 if(!writable(s,out)||id>=8)return false;
 if(add)s->background_mask|=(uint8_t)(1u<<id);else s->background_mask&=(uint8_t)~(1u<<id);
 s->revision++;*out=calculate(s);return true;
}
C3_SCHED_RT bool  c3_sched_slice_foreground_add(c3_sched_slice_t *s,uint8_t type,uint32_t deadline,c3_sched_slice_result_t *out)
{
 if(!writable(s,out)||type!=2)return false;
 s->background_mask|=4;s->foreground_raw=deadline;s->revision++;*out=calculate(s);return true;
}
C3_SCHED_RT bool  c3_sched_slice_foreground_remove(c3_sched_slice_t *s,uint8_t type,c3_sched_slice_result_t *out)
{
 if(!writable(s,out)||type!=2)return false;
 s->background_mask&=(uint8_t)~4u;s->foreground_raw=UINT32_MAX;s->revision++;*out=calculate(s);
 out->scan_restart=out->deadline_raw==UINT32_MAX;return true;
}
C3_SCHED_RT bool  c3_sched_slice_periodic_add(c3_sched_slice_t *s,uint8_t type,uint8_t row,uint32_t period,uint32_t duration,c3_sched_slice_result_t *out)
{
 if(!writable(s,out)||(type!=3&&type!=4)||row>=s->configured_rows)return false;
 s->rows[row].period_raw=period;s->rows[row].duration_hus=(uint16_t)duration;
 s->periodic_mask|=1u<<row;s->revision++;*out=calculate(s);return true;
}
C3_SCHED_RT bool  c3_sched_slice_periodic_remove(c3_sched_slice_t *s,uint8_t type,uint8_t row,c3_sched_slice_result_t *out)
{
 if(!writable(s,out)||(type!=3&&type!=4)||row>=s->configured_rows)return false;
 s->rows[row].period_raw=0;s->periodic_mask&=~(1u<<row);s->revision++;*out=calculate(s);return true;
}
