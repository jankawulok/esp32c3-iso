#include "c3_sched_remove_service.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool owners_light(const c3_sched_remove_service_t *s)
{
 return !s->engine->fault&&s->engine->bridge.events.generation==s->generation&&
  c3_sched_timer_owner_matches(&s->engine->hs_owner,s->hs_epoch,C3_TIMER_COMPONENT)&&
  c3_sched_timer_owner_matches(&s->engine->hus_owner,s->hus_epoch,C3_TIMER_COMPONENT);
}
static C3_SCHED_RT bool valid_light(const c3_sched_remove_service_t *s)
{return s&&s->initialized&&s->engine&&!overlap(s,sizeof *s,s->engine,sizeof *s->engine)&&
 s->driver.guard&&s->driver.publish&&s->driver.rearm&&owners_light(s);}
static C3_SCHED_RT bool valid(const c3_sched_remove_service_t *s)
{return valid_light(s)&&c3_sched_engine_valid(s->engine);}
static C3_SCHED_RT c3_sched_remove_service_result_t fault(c3_sched_remove_service_t *s)
{
 s->uncertain=true;s->busy=false;s->engine->fault=true;
 s->engine->hs_owner.uncertain=true;s->engine->hus_owner.uncertain=true;return C3_REMOVE_SERVICE_FAULT;
}
bool c3_sched_remove_service_init(c3_sched_remove_service_t *s,c3_sched_engine_t *e,const c3_sched_remove_driver_t *d)
{
 if(!s||!e||!d||!d->guard||!d->publish||!d->rearm||overlap(s,sizeof *s,e,sizeof *e)||
    overlap(s,sizeof *s,d,sizeof *d)||overlap(e,sizeof *e,d,sizeof *d)||!c3_sched_engine_valid(e)||e->fault||
    !c3_sched_timer_owner_matches(&e->hs_owner,e->hs_owner.epoch,C3_TIMER_COMPONENT)||
    !c3_sched_timer_owner_matches(&e->hus_owner,e->hus_owner.epoch,C3_TIMER_COMPONENT))return false;
 *s=(c3_sched_remove_service_t){.engine=e,.driver=*d,.generation=e->bridge.events.generation,
  .hs_epoch=e->hs_owner.epoch,.hus_epoch=e->hus_owner.epoch,.initialized=true};return true;
}
C3_SCHED_RT c3_sched_remove_service_result_t c3_sched_remove_service_run(c3_sched_remove_service_t *s,
 uintptr_t cookie,uintptr_t mode,uint32_t *out)
{
 if(!valid(s)||s->uncertain||!out||cookie>UINT32_MAX||mode>UINT32_MAX||s->completed==UINT32_MAX||
    overlap(out,sizeof *out,s,sizeof *s)||overlap(out,sizeof *out,s->engine,sizeof *s->engine))return C3_REMOVE_SERVICE_REFUSED;
 if(s->busy)return fault(s);
 s->busy=true;s->revision=s->engine->bridge.calendar.revision;
 if(!s->driver.guard(s->driver.context)||!valid_light(s)||s->uncertain||s->engine->bridge.calendar.revision!=s->revision||
    !s->driver.publish(s->driver.context)||!s->driver.guard(s->driver.context)||!valid_light(s)||s->uncertain||
    s->engine->bridge.calendar.revision!=s->revision)goto failed;
 if(!c3_sched_engine_remove(s->engine,cookie,(uint32_t)mode,&s->receipt))goto failed;
 s->revision=s->engine->bridge.calendar.revision;
 if((s->receipt.raw_status!=0&&s->receipt.raw_status!=2)||!s->driver.publish(s->driver.context)||
    !s->driver.guard(s->driver.context)||!valid_light(s)||s->uncertain||s->engine->bridge.calendar.revision!=s->revision)goto failed;
 if(s->receipt.timer_rearm&&(!s->driver.rearm(s->driver.context)||!s->driver.guard(s->driver.context)||
    !valid_light(s)||s->uncertain||s->engine->bridge.calendar.revision!=s->revision))goto failed;
 if(!valid_light(s))goto failed;
 s->completed++;s->busy=false;*out=s->receipt.raw_status;return C3_REMOVE_SERVICE_DONE;
 failed:return fault(s);
}
