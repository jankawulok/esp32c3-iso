#include "c3_sched_runtime.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool owner_light(const c3_sched_runtime_t *s)
{
 return s&&s->initialized&&!s->uncertain&&!s->dispatch.uncertain&&s->engine&&!s->engine->fault&&
  s->dispatch.ticket.generation==s->ticket.generation&&s->dispatch.ticket.hs_epoch==s->ticket.hs_epoch&&s->dispatch.ticket.hus_epoch==s->ticket.hus_epoch&&
  s->ticket.generation==s->engine->bridge.events.generation&&
  c3_sched_timer_owner_matches(&s->engine->hs_owner,s->ticket.hs_epoch,C3_TIMER_COMPONENT)&&
  c3_sched_timer_owner_matches(&s->engine->hus_owner,s->ticket.hus_epoch,C3_TIMER_COMPONENT);
}
static C3_SCHED_RT bool owner(const c3_sched_runtime_t *s)
{return owner_light(s)&&c3_sched_engine_valid(s->engine);}
static C3_SCHED_RT c3_sched_runtime_result_t fault(c3_sched_runtime_t *s)
{
 s->uncertain=true;s->busy=false;s->dispatch.uncertain=true;s->engine->fault=true;
 s->engine->hs_owner.uncertain=true;s->engine->hus_owner.uncertain=true;return C3_RUNTIME_UNCONFIRMED;
}
C3_SCHED_RT bool c3_sched_runtime_init(c3_sched_runtime_t *s,c3_sched_engine_t *e,const c3_sched_runtime_driver_t *d)
{
 if(!s||!e||!d||s->initialized||s->busy||s->uncertain||!d->guard||!d->deliver||!d->publish||!d->kick||
    !d->callbacks.now||!d->callbacks.invoke||overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,d,sizeof *d)||
    overlap(e,sizeof *e,d,sizeof *d)||!d->guard(d->context))return false;
 c3_sched_dispatch_t dispatch;c3_sched_dispatch_ticket_t ticket;
 if(!c3_sched_dispatch_init(&dispatch,e,&ticket))return false;
 s->engine=e;s->driver=*d;s->dispatch=dispatch;s->ticket=ticket;s->initialized=true;return true;
}
static C3_SCHED_RT c3_sched_runtime_result_t kick(c3_sched_runtime_t *s)
{
 if(!s->dispatch.kick_pending)return C3_RUNTIME_PROGRESS;
 uint32_t serial=s->dispatch.kick_serial;
 c3_sched_kick_result_t r=s->driver.kick(s->driver.context,&s->dispatch,s->engine,s->ticket,serial);
 if(r==C3_SCHED_KICK_SKIP_PENDING&&s->dispatch.kick_pending&&s->dispatch.kick_serial==serial)return C3_RUNTIME_KICK_HELD;
 if(r!=C3_SCHED_KICK_COMPLETED||s->dispatch.kick_pending||!owner_light(s))return fault(s);
 return C3_RUNTIME_PROGRESS;
}
C3_SCHED_RT c3_sched_runtime_result_t c3_sched_runtime_run(c3_sched_runtime_t *s,unsigned budget)
{
 if(!s||!s->initialized||s->busy||s->paused||s->uncertain||!budget||budget>3||s->passes==UINT32_MAX)return C3_RUNTIME_REFUSED;
 if(!owner(s))return fault(s);
 s->busy=true;
 if(!s->driver.guard(s->driver.context)||!s->driver.deliver(s->driver.context,&s->dispatch,s->engine,s->ticket)||!owner_light(s))return fault(s);
 c3_sched_runtime_result_t held=kick(s);
 if(held==C3_RUNTIME_UNCONFIRMED)return held;
 if(held==C3_RUNTIME_KICK_HELD) {
  if(!s->driver.publish(s->driver.context)||!s->driver.guard(s->driver.context)||!owner_light(s))return fault(s);
  s->busy=false;return held;
 }
 if(!c3_sched_dispatch_run(&s->dispatch,s->engine,&s->driver.callbacks,s->driver.prog_delay,budget,&s->result)||s->result.fault||!owner_light(s))return fault(s);
 held=kick(s);if(held==C3_RUNTIME_UNCONFIRMED)return held;
 if(!s->driver.publish(s->driver.context)||!owner_light(s)||!s->driver.guard(s->driver.context))return fault(s);
 if(held!=C3_RUNTIME_KICK_HELD&&
    (!c3_sched_dispatch_apply_timers(&s->dispatch,s->engine,s->driver.hs,s->driver.hus,s->driver.prog_delay,&s->timers)||s->timers.fault))return fault(s);
 if(!owner(s)||!s->driver.guard(s->driver.context))return fault(s);
 s->passes++;s->busy=false;
 return held==C3_RUNTIME_KICK_HELD?held:s->result.attempted?C3_RUNTIME_PROGRESS:C3_RUNTIME_IDLE;
}
static C3_SCHED_RT bool empty(const c3_sched_runtime_t *s)
{
 const c3_sched_engine_t *e=s->engine;
 if(s->dispatch.pending||s->dispatch.rearm||s->dispatch.running||s->dispatch.kick_pending||e->dispatch_busy||e->frame.live||e->frame_claimed||
    !c3_sched_programmer_empty(&e->programmer)||e->bridge.calendar.count||e->bridge.calendar.cancel_count||e->bridge.calendar.event_live||
    e->bridge.calendar.callback_pending||e->bridge.calendar.dispatch_open||e->alarms.count||e->alarms.callback_live||e->plans.count||
    e->hs_command.busy||e->hus_command.busy||e->slices.background_mask||e->slices.foreground_raw!=UINT32_MAX||e->slices.periodic_mask)return false;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(e->records[i].used)return false;
 return true;
}
static C3_SCHED_RT bool quiet(const c3_sched_timer_quiescence_t *q,uint32_t epoch)
{return q&&q->epoch==epoch&&q->complete&&q->serialized&&q->producer_frozen&&q->timer_disabled&&q->sleep_mirror_disabled&&
 q->irq_quiescent&&q->callbacks_quiescent&&q->programmer_empty&&q->calendar_empty;}
C3_SCHED_RT bool c3_sched_runtime_pause(c3_sched_runtime_t *s,const c3_sched_timer_quiescence_t *hs,const c3_sched_timer_quiescence_t *hus)
{
 if(!owner(s)||s->busy||s->paused||!empty(s)||!quiet(hs,s->ticket.hs_epoch)||!quiet(hus,s->ticket.hus_epoch)||!s->driver.guard(s->driver.context))return false;
 s->paused=true;return true;
}
C3_SCHED_RT bool c3_sched_runtime_resume(c3_sched_runtime_t *s)
{
 if(!s||!s->initialized||!s->paused||s->busy||s->uncertain)return false;
 if(!owner(s)||!empty(s)||!s->driver.guard(s->driver.context)){(void)fault(s);return false;}
 s->paused=false;return true;
}
