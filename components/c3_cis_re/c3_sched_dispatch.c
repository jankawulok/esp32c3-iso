#include "c3_sched_rt.h"
#include "c3_sched_dispatch.h"
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool  equal(c3_sched_dispatch_ticket_t a,c3_sched_dispatch_ticket_t b)
{return a.generation==b.generation&&a.hs_epoch==b.hs_epoch&&a.hus_epoch==b.hus_epoch;}
static C3_SCHED_RT bool  bound(const c3_sched_dispatch_t *d,const c3_sched_engine_t *e)
{
 return d&&e&&!d->uncertain&&!e->fault&&(!d->kick_pending||d->kick_serial)&&!(d->pending&~C3_DISPATCH_ALL)&&!(d->rearm&~(C3_DISPATCH_HS|C3_DISPATCH_HUS))&&
 d->ticket.generation==e->bridge.events.generation&&
 c3_sched_timer_owner_matches(&e->hs_owner,d->ticket.hs_epoch,C3_TIMER_COMPONENT)&&
 c3_sched_timer_owner_matches(&e->hus_owner,d->ticket.hus_epoch,C3_TIMER_COMPONENT);
}
C3_SCHED_RT bool  c3_sched_dispatch_init(c3_sched_dispatch_t *d,const c3_sched_engine_t *e,c3_sched_dispatch_ticket_t *ticket)
{
 if(!d||!e||!ticket||overlap(d,sizeof *d,e,sizeof *e)||overlap(d,sizeof *d,ticket,sizeof *ticket)||
    overlap(e,sizeof *e,ticket,sizeof *ticket)||!c3_sched_engine_valid(e)||e->fault||e->dispatch_busy||
    e->hs_command.busy||e->hus_command.busy)return false;
 c3_sched_dispatch_t value={.ticket={e->bridge.events.generation,e->hs_owner.epoch,e->hus_owner.epoch}};
 if(!bound(&value,e))return false;
 *d=value;*ticket=value.ticket;return true;
}
C3_SCHED_RT bool  c3_sched_dispatch_post(c3_sched_dispatch_t *d,const c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t ticket,uint8_t sources)
{
 if(!d||!e||overlap(d,sizeof *d,e,sizeof *e)||!sources||(sources&~C3_DISPATCH_ALL)||
    !bound(d,e)||!equal(ticket,d->ticket))return false;
 d->pending|=sources;d->rearm&=(uint8_t)~sources;return true;
}
static C3_SCHED_RT bool  busy(const c3_sched_engine_t *e)
{return e->dispatch_busy||e->hs_command.busy||e->hus_command.busy;}
static C3_SCHED_RT void  uncertain(c3_sched_dispatch_t *d,c3_sched_engine_t *e,uint8_t bit)
{
 d->pending|=bit;d->uncertain=true;d->running=false;
 e->fault=true;e->hs_owner.uncertain=true;e->hus_owner.uncertain=true;
}
C3_SCHED_RT bool  c3_sched_dispatch_run(c3_sched_dispatch_t *d,c3_sched_engine_t *e,
 const c3_sched_engine_driver_t *driver,uint8_t delay,unsigned budget,c3_sched_dispatch_result_t *out)
{
 if(!d||!e||!driver||!out||!budget||budget>3||!driver->invoke||!driver->now)return false;
 const void *regions[]={d,e,driver,out};size_t sizes[]={sizeof *d,sizeof *e,sizeof *driver,sizeof *out};
 for(unsigned i=0;i<4;i++)for(unsigned j=0;j<i;j++)
  if(overlap(regions[i],sizes[i],regions[j],sizes[j]))return false;
 if(!bound(d,e)||!c3_sched_engine_valid(e))return false;
 if(d->running||d->kick_pending||busy(e))return false;
 c3_sched_dispatch_result_t r={.hs=C3_ENGINE_IDLE,.hus=C3_ENGINE_IDLE,.sw=C3_ENGINE_IDLE};
 c3_sched_engine_driver_t io=*driver;uint8_t initial=d->pending;
 d->running=true;unsigned attempts=0;
 for(uint8_t bit=C3_DISPATCH_HS;bit<=C3_DISPATCH_SW;bit<<=1) {
  if(!(initial&bit)||attempts==budget)continue;
  if(!bound(d,e)){uncertain(d,e,bit);break;}
  if(busy(e)){r.blocked|=bit;break;}
  if(bit==C3_DISPATCH_HUS&&d->kick_serial==UINT32_MAX){uncertain(d,e,bit);break;}
  d->pending&=(uint8_t)~bit;d->rearm&=(uint8_t)~bit;attempts++;r.attempted|=bit;
  c3_sched_engine_result_t step=bit==C3_DISPATCH_HS?c3_sched_engine_alarm_step(e,&io):
   bit==C3_DISPATCH_HUS?c3_sched_engine_event_step(e,&io,delay):c3_sched_engine_cancel_step(e,&io);
  if(bit==C3_DISPATCH_HS)r.hs=step;else if(bit==C3_DISPATCH_HUS)r.hus=step;else r.sw=step;
  if(step==C3_ENGINE_FAULT||!bound(d,e)||!c3_sched_engine_valid(e)) {
   uncertain(d,e,bit);break;
  }
  if(step==C3_ENGINE_BUSY||step==C3_ENGINE_REFUSED) {
   d->pending|=bit;r.blocked|=bit;continue;
  }
  if(step==C3_ENGINE_STARTED) {
   d->kick_pending=true;d->kick_serial++;r.kick_check_required=true;r.kick_serial=d->kick_serial;
  }
  if(bit==C3_DISPATCH_HS) {
   if(step==C3_ENGINE_ALARM_CALLED&&e->alarms.count)d->pending|=bit;
   else d->rearm|=bit;
  } else if(bit==C3_DISPATCH_HUS) {
   if((step==C3_ENGINE_STARTED||step==C3_ENGINE_LATE)&&e->bridge.calendar.count)d->pending|=bit;
   else d->rearm|=bit;
  }
  if(e->bridge.calendar.cancel_count||e->bridge.calendar.dispatch_open)d->pending|=C3_DISPATCH_SW;
  if(d->kick_pending)break;
 }
 d->running=false;r.pending=d->pending;r.rearm=d->rearm;r.fault=d->uncertain;*out=r;return true;
}
C3_SCHED_RT bool  c3_sched_dispatch_decode_irq(uint32_t raw,uint8_t *sources,uint32_t *unhandled)
{
 if(!sources||!unhandled||overlap(sources,sizeof *sources,unhandled,sizeof *unhandled))return false;
 uint8_t bits=0;
 if(raw&0x400u)bits|=C3_DISPATCH_HS;
 if(raw&0x800u)bits|=C3_DISPATCH_HUS;
 if(raw&0x1000u)bits|=C3_DISPATCH_SW;
 *sources=bits;*unhandled=raw&~0x1c00u;return true;
}

C3_SCHED_RT bool  c3_sched_dispatch_apply_timers(c3_sched_dispatch_t *d,c3_sched_engine_t *e,
 const c3_sched_alarm_service_t *hs,const c3_sched_timer_service_t *hus,uint8_t delay,
 c3_sched_dispatch_timers_t *out)
{
 if(!d||!e||!out)return false;
 const void *regions[]={d,e,out,hs,hus};
 size_t sizes[]={sizeof *d,sizeof *e,sizeof *out,hs?sizeof *hs:0,hus?sizeof *hus:0};
 for(unsigned i=0;i<5;i++)for(unsigned j=0;j<i;j++)
  if(sizes[i]&&sizes[j]&&overlap(regions[i],sizes[i],regions[j],sizes[j]))return false;
 if(!bound(d,e)||!c3_sched_engine_valid(e)||d->running||d->kick_pending||busy(e))return false;
 c3_sched_dispatch_timers_t r={0};d->running=true;
 for(uint8_t bit=C3_DISPATCH_HS;bit<=C3_DISPATCH_HUS;bit<<=1) {
  if(!(d->rearm&bit))continue;
  if(!bound(d,e)){uncertain(d,e,bit);break;}
  if((d->pending&bit)||busy(e)||(bit==C3_DISPATCH_HS?!hs:!hus)){r.blocked|=bit;continue;}
  uint32_t hs_target;c3_iso_timer_target_t hus_target;
  c3_sched_timer_command_result_t status=bit==C3_DISPATCH_HS?
   c3_sched_engine_program_hs(e,hs,&hs_target):c3_sched_engine_program_hus(e,delay,hus,&hus_target);
  if(bit==C3_DISPATCH_HS)r.hs=status;else r.hus=status;
  if(status==C3_TIMER_COMMAND_UNKNOWN||!bound(d,e)) {uncertain(d,e,bit);break;}
  if(status==C3_TIMER_COMMAND_CONFIRMED) {
   r.confirmed|=bit;
   if(!(d->pending&bit))d->rearm&=(uint8_t)~bit;
  } else r.blocked|=bit;
 }
 d->running=false;r.fault=d->uncertain;*out=r;return true;
}

C3_SCHED_RT bool c3_sched_dispatch_start_pending_matches(const c3_sched_dispatch_t *d,const c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t ticket,uint32_t serial)
{
 return d&&e&&!overlap(d,sizeof *d,e,sizeof *e)&&bound(d,e)&&equal(ticket,d->ticket)&&
  serial&&serial==d->kick_serial&&d->kick_pending&&!d->running&&!busy(e)&&c3_sched_engine_valid(e);
}
C3_SCHED_RT bool c3_sched_dispatch_start_complete(c3_sched_dispatch_t *d,const c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t ticket,uint32_t serial)
{
 if(!c3_sched_dispatch_start_pending_matches(d,e,ticket,serial))return false;
 d->kick_pending=false;return true;
}
