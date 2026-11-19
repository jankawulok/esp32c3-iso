#include "c3_sched_slice_service.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool same(const c3_sched_slice_t *a,const c3_sched_slice_t *b)
{
 if(a->generation!=b->generation||a->revision!=b->revision||a->foreground_raw!=b->foreground_raw||
    a->periodic_mask!=b->periodic_mask||a->max_hus!=b->max_hus||a->opaque94!=b->opaque94||
    a->background_mask!=b->background_mask||a->configured_rows!=b->configured_rows)return false;
 for(unsigned i=0;i<3;i++)if(a->opaque1[i]!=b->opaque1[i])return false;
 for(unsigned i=0;i<C3_SCHED_SLICE_ROWS;i++)if(a->rows[i].period_raw!=b->rows[i].period_raw||
    a->rows[i].duration_hus!=b->rows[i].duration_hus||a->rows[i].opaque16!=b->rows[i].opaque16)return false;
 return true;
}
static C3_SCHED_RT bool valid(const c3_sched_slice_service_t *s)
{return s&&s->initialized&&s->slice&&!overlap(s,sizeof *s,s->slice,sizeof *s->slice)&&s->generation&&
 s->slice->generation==s->generation&&s->driver.guard&&s->driver.publish&&s->driver.restart;}
bool c3_sched_slice_service_init(c3_sched_slice_service_t *s,c3_sched_slice_t *slice,const c3_sched_slice_service_driver_t *d)
{
 if(!s||!slice||!d||!d->guard||!d->publish||!d->restart||overlap(s,sizeof *s,slice,sizeof *slice)||
    overlap(s,sizeof *s,d,sizeof *d)||overlap(slice,sizeof *slice,d,sizeof *d))return false;
 c3_sched_slice_result_t r;if(!c3_sched_slice_compute(slice,&r))return false;
 *s=(c3_sched_slice_service_t){.slice=slice,.driver=*d,.generation=slice->generation,.initialized=true};return true;
}
C3_SCHED_RT c3_sched_slice_service_result_t c3_sched_slice_service_run(c3_sched_slice_service_t *s,
 c3_sched_slice_entry_operation_t op,const uintptr_t r[4])
{
 if(!valid(s)||s->uncertain||!r||overlap(s,sizeof *s,r,4*sizeof *r)||overlap(s->slice,sizeof *s->slice,r,4*sizeof *r))return C3_SLICE_SERVICE_REFUSED;
 if(s->busy){s->uncertain=true;return C3_SLICE_SERVICE_FAULT;}
 if(s->completed==UINT32_MAX)return C3_SLICE_SERVICE_REFUSED;
 s->before=*s->slice;s->stage=s->before;
 if(!c3_sched_slice_entry_apply(&s->stage,op,r,&s->receipt))return C3_SLICE_SERVICE_REFUSED;
 s->busy=true;
 if(!s->driver.guard(s->driver.context)||!valid(s)||s->uncertain||!same(s->slice,&s->before)||
    !s->driver.publish(s->driver.context)||!s->driver.guard(s->driver.context)||!valid(s)||s->uncertain||
    !same(s->slice,&s->before))goto failed;
 *s->slice=s->stage;
 if(!s->driver.publish(s->driver.context)||!s->driver.guard(s->driver.context)||!valid(s)||s->uncertain||
    !same(s->slice,&s->stage))goto failed;
 if(s->receipt.result.scan_restart) {
  if(!s->driver.restart(s->driver.context)||!s->driver.guard(s->driver.context)||!valid(s)||s->uncertain||
     !same(s->slice,&s->stage)||!s->driver.publish(s->driver.context)||
     !s->driver.guard(s->driver.context)||!valid(s)||s->uncertain||!same(s->slice,&s->stage))goto failed;
 }
 s->completed++;s->busy=false;return C3_SLICE_SERVICE_DONE;
 failed:s->uncertain=true;s->busy=false;return C3_SLICE_SERVICE_FAULT;
}
