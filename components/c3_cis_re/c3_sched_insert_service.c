#include "c3_sched_insert_service.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool ready_light(const c3_sched_insert_service_t *s)
{
 return s&&s->initialized&&s->engine&&!overlap(s,sizeof *s,s->engine,sizeof *s->engine)&&
  s->driver.guard&&s->driver.now&&s->driver.publish&&s->driver.write_candidate&&s->driver.rearm&&s->driver.request_sw&&
  !s->engine->fault&&s->engine->bridge.events.generation==s->generation&&
  c3_sched_timer_owner_matches(&s->engine->hs_owner,s->hs_epoch,C3_TIMER_COMPONENT)&&
  c3_sched_timer_owner_matches(&s->engine->hus_owner,s->hus_epoch,C3_TIMER_COMPONENT);
}
static C3_SCHED_RT bool ready(const c3_sched_insert_service_t *s)
{return ready_light(s)&&c3_sched_engine_valid(s->engine);}
static C3_SCHED_RT bool current(c3_sched_insert_service_t *s)
{return s->driver.guard(s->driver.context)&&ready_light(s)&&!s->uncertain&&s->engine->bridge.calendar.revision==s->revision;}
static C3_SCHED_RT c3_sched_insert_service_result_t fault(c3_sched_insert_service_t *s)
{s->uncertain=true;s->busy=false;s->engine->fault=true;s->engine->hs_owner.uncertain=true;s->engine->hus_owner.uncertain=true;return C3_INSERT_SERVICE_FAULT;}
bool c3_sched_insert_service_init(c3_sched_insert_service_t *s,c3_sched_engine_t *e,const c3_sched_insert_driver_t *d,uint8_t delay)
{
 if(!s||!e||!d||!d->guard||!d->now||!d->publish||!d->write_candidate||!d->rearm||!d->request_sw||
    overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,d,sizeof *d)||overlap(e,sizeof *e,d,sizeof *d)||
    !c3_sched_engine_valid(e)||e->fault||
    !c3_sched_timer_owner_matches(&e->hs_owner,e->hs_owner.epoch,C3_TIMER_COMPONENT)||
    !c3_sched_timer_owner_matches(&e->hus_owner,e->hus_owner.epoch,C3_TIMER_COMPONENT))return false;
 *s=(c3_sched_insert_service_t){.engine=e,.driver=*d,.generation=e->bridge.events.generation,
  .hs_epoch=e->hs_owner.epoch,.hus_epoch=e->hus_owner.epoch,.prog_delay=delay,.initialized=true};return true;
}
C3_SCHED_RT c3_sched_insert_service_result_t c3_sched_insert_service_run(c3_sched_insert_service_t *s,
 c3_sched_family_t family,uintptr_t cookie,const void *raw,size_t n,const c3_sched_arb_hook_t *hook,uint32_t *out)
{
 if(!ready(s)||s->uncertain||family<C3_SCHED_ADV||family>C3_SCHED_PRIVACY||!raw||n<36||!hook||!out||!cookie||cookie>UINT32_MAX||s->completed==UINT32_MAX)return C3_INSERT_SERVICE_REFUSED;
 const void *p[]={s,s->engine,raw,hook,out};size_t sizes[]={sizeof *s,sizeof *s->engine,n,sizeof *hook,sizeof *out};
 for(unsigned i=0;i<5;i++)for(unsigned j=0;j<i;j++)if(overlap(p[i],sizes[i],p[j],sizes[j]))return C3_INSERT_SERVICE_REFUSED;
 if(s->busy)return fault(s);
 if(!hook->verified||(hook->profile!=C3_ARB_PROFILE_ROM_REV3&&
   !(hook->profile==C3_ARB_PROFILE_ARCHIVE_DEFAULT_HOOK&&hook->observed_hook&&!(hook->observed_hook&1u)&&hook->observed_hook==hook->verified_default_hook)))return C3_INSERT_SERVICE_REFUSED;
 if(!c3_sched_engine_admission_identity(s->engine,family,cookie)||!c3_sched_native_event_decode(raw,n,&s->decoded))return C3_INSERT_SERVICE_REFUSED;
 s->hook=*hook;
 const uint8_t *bytes=raw;for(unsigned i=0;i<36;i++)s->prefix[i]=bytes[i];
 s->admitted=(c3_sched_key_t){0};s->retry=(c3_sched_retry_result_t){0};
 s->busy=true;s->revision=s->engine->bridge.calendar.revision;
 if(!current(s)||!s->driver.publish(s->driver.context)||!current(s))goto failed;
 uint32_t nc=UINT32_MAX,nf=UINT32_MAX;
 if(!s->driver.now(s->driver.context,&nc,&nf)||nc>0x0fffffffu||nf>=625||!current(s))goto failed;
 const c3_iso_shadow_calendar_t *c=&s->engine->bridge.calendar;
 for(unsigned i=0;i<c->count;i++)s->pending[i]=c->pending[i].request;
 const c3_iso_sched_request_t *active=c->event_live&&c->arbiter_owned?&c->active.request:NULL;
 if(c3_sched_arb_native_insert(s->prefix,36,active,s->pending,c->count,nc,nf,s->prog_delay,&s->hook,&s->translated)!=C3_ARB_TRANSLATE_OK)goto failed;
 if(s->translated.raw_status==1) {
  if(s->translated.coarse_changed&&(!s->driver.write_candidate(s->driver.context,cookie,s->prefix,s->translated.staged_prefix)||!current(s)))goto failed;
 } else {
  if(s->translated.raw_status!=0||!c3_sched_engine_admit(s->engine,family,cookie,s->prefix,36,nc,nf,s->prog_delay,&s->admitted))goto failed;
  s->revision=s->engine->bridge.calendar.revision;
  const c3_sched_event_t *event=NULL;
  for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(s->engine->bridge.events.events[i].used&&s->engine->bridge.events.events[i].key.id==s->admitted.id)event=&s->engine->bridge.events.events[i];
  if(!event||event->timing.start_hus!=s->translated.policy.adjusted.start_hus||
     event->timing.duration_hus!=s->translated.policy.adjusted.duration_hus||event->timing.priority!=s->translated.policy.adjusted.priority)goto failed;
  if(s->translated.coarse_changed&&(!s->driver.write_candidate(s->driver.context,cookie,s->prefix,s->translated.staged_prefix)||!current(s)))goto failed;
  if(!s->driver.publish(s->driver.context)||!current(s))goto failed;
  if(!c->count)goto failed;
  if(c->pending[0].id==s->admitted.id&&(!s->driver.rearm(s->driver.context)||!current(s)))goto failed;
  if(s->translated.policy.displaced_mask) {
   if(c3_sched_engine_retry(s->engine,s->admitted,C3_SCHED_RETRY_PASS_ROM_REV3,&s->retry)!=C3_SCHED_RETRY_OK)goto failed;
   s->revision=s->engine->bridge.calendar.revision;
   if(!s->driver.publish(s->driver.context)||!current(s))goto failed;
   if(s->retry.software_interrupt_needed&&(!s->driver.request_sw(s->driver.context)||!current(s)))goto failed;
  }
 }
 if(!ready_light(s)||s->uncertain||s->engine->bridge.calendar.revision!=s->revision)goto failed;
 s->completed++;s->busy=false;*out=s->translated.raw_status;return C3_INSERT_SERVICE_DONE;
 failed:return fault(s);
}
