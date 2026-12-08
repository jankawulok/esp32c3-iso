#include "c3_sched_alarm_entry.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool ready(const c3_sched_alarm_entry_t *s)
{
 return s&&s->initialized&&s->engine&&s->hs&&s->driver.guard&&s->driver.publish&&s->hs->now&&s->hs->set&&s->hs->read&&
  !overlap(s,sizeof *s,s->engine,sizeof *s->engine)&&!overlap(s,sizeof *s,s->hs,sizeof *s->hs)&&
  c3_sched_engine_valid(s->engine)&&!s->engine->fault&&s->engine->bridge.events.generation==s->generation&&
  c3_sched_timer_owner_matches(&s->engine->hs_owner,s->hs_epoch,C3_TIMER_COMPONENT)&&
  c3_sched_timer_owner_matches(&s->engine->hus_owner,s->hus_epoch,C3_TIMER_COMPONENT);
}
static C3_SCHED_RT bool current(c3_sched_alarm_entry_t *s)
{return s->driver.guard(s->driver.context)&&ready(s)&&!s->uncertain&&s->engine->alarms.revision==s->revision;}
static C3_SCHED_RT c3_sched_alarm_entry_result_t fault(c3_sched_alarm_entry_t *s)
{s->uncertain=true;s->busy=false;s->engine->fault=true;s->engine->hs_owner.uncertain=true;s->engine->hus_owner.uncertain=true;return C3_ALARM_ENTRY_FAULT;}
bool c3_sched_alarm_entry_init(c3_sched_alarm_entry_t *s,c3_sched_engine_t *e,const c3_sched_alarm_service_t *hs,const c3_sched_alarm_entry_driver_t *d)
{
 if(!s||!e||!hs||!d||!d->guard||!d->publish||!hs->now||!hs->set||!hs->read||
    overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,hs,sizeof *hs)||overlap(s,sizeof *s,d,sizeof *d)||
    overlap(e,sizeof *e,hs,sizeof *hs)||overlap(e,sizeof *e,d,sizeof *d)||overlap(hs,sizeof *hs,d,sizeof *d)||
    !c3_sched_engine_valid(e)||e->fault||
    !c3_sched_timer_owner_matches(&e->hs_owner,e->hs_owner.epoch,C3_TIMER_COMPONENT)||
    !c3_sched_timer_owner_matches(&e->hus_owner,e->hus_owner.epoch,C3_TIMER_COMPONENT))return false;
 *s=(c3_sched_alarm_entry_t){.engine=e,.hs=hs,.driver=*d,.generation=e->bridge.events.generation,
  .hs_epoch=e->hs_owner.epoch,.hus_epoch=e->hus_owner.epoch,.initialized=true};return true;
}
C3_SCHED_RT c3_sched_alarm_entry_result_t c3_sched_alarm_entry_run(c3_sched_alarm_entry_t *s,
 c3_sched_alarm_entry_operation_t op,uintptr_t cookie,const void *raw,size_t n,c3_sched_alarm_entry_receipt_t *out)
{
 if(!ready(s)||s->uncertain||!out||cookie>UINT32_MAX||s->completed==UINT32_MAX||
    overlap(out,sizeof *out,s,sizeof *s)||overlap(out,sizeof *out,s->engine,sizeof *s->engine)||
    overlap(out,sizeof *out,s->hs,sizeof *s->hs))return C3_ALARM_ENTRY_REFUSED;
 if(s->busy)return fault(s);
 if(op==C3_ALARM_ENTRY_SET) {
  if(!cookie||!raw||n<12||overlap(raw,n,s,sizeof *s)||overlap(raw,n,s->engine,sizeof *s->engine)||
     overlap(raw,n,s->hs,sizeof *s->hs)||overlap(raw,n,out,sizeof *out)||
     !c3_sched_alarm_decode(raw,n,&s->prefix)||!s->prefix.callback_raw)return C3_ALARM_ENTRY_REFUSED;
  for(unsigned i=0;i<s->engine->alarms.count;i++)if(s->engine->alarms.pending[i].cookie==cookie)return C3_ALARM_ENTRY_REFUSED;
 } else if(op==C3_ALARM_ENTRY_CLEAR) {
  if(raw||n)return C3_ALARM_ENTRY_REFUSED;
 } else if(op==C3_ALARM_ENTRY_PROGRAM) {
  if(cookie||raw||n)return C3_ALARM_ENTRY_REFUSED;
 } else return C3_ALARM_ENTRY_REFUSED;
 s->busy=true;s->revision=s->engine->alarms.revision;
 s->receipt=(c3_sched_alarm_entry_receipt_t){.confirmed_coarse=UINT32_MAX};
 if(!current(s)||!s->driver.publish(s->driver.context)||!current(s))goto failed;
 bool rearm=op==C3_ALARM_ENTRY_PROGRAM;
 if(op!=C3_ALARM_ENTRY_PROGRAM) {
  s->stage=s->engine->alarms;
  if(op==C3_ALARM_ENTRY_SET) {
   uint32_t nc=UINT32_MAX,nf=UINT32_MAX;
   if(!s->hs->now(s->hs->context,&nc,&nf)||!current(s)||
      !c3_sched_alarm_set(&s->stage,cookie,s->prefix.coarse,s->prefix.callback_raw,nc,nf,&s->receipt.id,&rearm))goto failed;
  } else {
   if(!cookie) {s->receipt.raw_status=s->stage.count?2u:0u;rearm=false;}
   else {uint8_t status;if(!c3_sched_alarm_clear(&s->stage,cookie,&status,&rearm))goto failed;s->receipt.raw_status=status;}
  }
  s->engine->alarms=s->stage;s->revision=s->engine->alarms.revision;
  if(!s->driver.publish(s->driver.context)||!current(s))goto failed;
 }
 if(rearm) {
  if(c3_sched_alarm_service_apply(&s->engine->alarms,&s->engine->hs_owner,s->hs_epoch,&s->engine->hs_command,
     s->hs,&s->receipt.confirmed_coarse,&s->engine->alarm_workspace)!=C3_TIMER_COMMAND_CONFIRMED)goto failed;
  s->revision=s->engine->alarms.revision;s->receipt.rearmed=true;
  if(!s->driver.publish(s->driver.context)||!current(s))goto failed;
 }
 if(!current(s))goto failed;
 s->completed++;s->busy=false;*out=s->receipt;return C3_ALARM_ENTRY_DONE;
 failed:return fault(s);
}
