#include "c3_sched_frame.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool ticket_equal(c3_sched_frame_ticket_t a,c3_sched_frame_ticket_t b)
{return a.generation==b.generation&&a.serial==b.serial&&a.hs_epoch==b.hs_epoch&&
 a.hus_epoch==b.hus_epoch&&a.slot==b.slot&&a.status_raw==b.status_raw&&
 a.key.generation==b.key.generation&&a.key.id==b.key.id;}
C3_SCHED_RT bool c3_sched_frame_request_matches(const c3_sched_engine_t *e,const c3_sched_frame_request_t *r)
{
 if(!e||!r||!c3_sched_engine_valid(e)||e->fault||!e->dispatch_busy||!e->frame.live||
    !ticket_equal(r->ticket,e->frame.ticket)||
    !c3_sched_timer_owner_matches(&e->hs_owner,r->ticket.hs_epoch,C3_TIMER_COMPONENT)||
    !c3_sched_timer_owner_matches(&e->hus_owner,r->ticket.hus_epoch,C3_TIMER_COMPONENT))return false;
 const c3_sched_program_lease_t *l=&e->frame.lease;
 if(!l->callback||l->callback>UINT32_MAX||r->target_raw!=(uint32_t)l->callback||(r->target_raw&1u)||
    r->coarse_raw!=l->coarse_raw||r->token_raw!=l->token)return false;
 c3_sched_program_slot_t slot;
 return c3_sched_program_snapshot_slot(&e->frame.before,r->ticket.slot,&slot)&&slot.valid_raw&&
  slot.callback_raw==r->target_raw&&slot.coarse_raw==r->coarse_raw&&slot.token_raw==r->token_raw;
}
static C3_SCHED_RT c3_sched_frame_result_t unknown(c3_sched_frame_command_t *s,c3_sched_engine_t *e)
{
 s->uncertain=true;s->in_call=false;e->fault=true;
 e->hs_owner.uncertain=true;e->hus_owner.uncertain=true;
 return C3_FRAME_UNCONFIRMED;
}
C3_SCHED_RT c3_sched_frame_result_t c3_sched_frame_run(c3_sched_frame_command_t *s,
 c3_sched_engine_t *e,unsigned slot,uint8_t status,const c3_sched_frame_driver_t *d)
{
 if(!s||!e||!d||!d->capture||!d->invoke||slot>=C3_SCHED_PROGRAM_SLOTS||
    s->in_call||s->uncertain||s->pending_retirement||s->completed!=s->retired||s->completed==UINT32_MAX||
    overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,d,sizeof *d)||overlap(e,sizeof *e,d,sizeof *d)||
    !c3_sched_engine_valid(e)||e->fault||e->dispatch_busy||e->frame.live||
    (status!=0&&status!=1&&status!=4)||(e->frame_claimed&(1u<<slot))||!e->programmer.slots[slot].used||
    !e->programmer.slots[slot].callback||e->programmer.slots[slot].callback>UINT32_MAX||(e->programmer.slots[slot].callback&1u))return C3_FRAME_REFUSED;
 c3_sched_frame_driver_t driver=*d;
 c3_sched_program_lease_t lease=e->programmer.slots[slot];
 uint32_t completed=s->completed;s->in_call=true;bool exclusive=false;
 if(!driver.capture(driver.context,&s->before,&exclusive)||!s->in_call||s->uncertain||
    s->completed!=completed||s->retired!=completed||s->pending_retirement||
    !c3_sched_engine_frame_begin(e,slot,lease,status,&s->before,exclusive,&s->request.ticket)) {
  s->in_call=false;return C3_FRAME_REFUSED;
 }
 s->request.target_raw=(uint32_t)lease.callback;s->request.coarse_raw=lease.coarse_raw;s->request.token_raw=lease.token;
 /* Keep a separate bounded copy: service code may reenter admission/removal,
  * but must not replace which invocation or completion is being acknowledged. */
 c3_sched_frame_request_t request=s->request;
 if(!c3_sched_frame_request_matches(e,&request))return unknown(s,e);
 c3_sched_frame_result_t called=driver.invoke(driver.context,&request);
 exclusive=false;
 if(called!=C3_FRAME_RETURNED||!s->in_call||s->uncertain||s->completed!=completed||s->retired!=completed||s->pending_retirement||
    !ticket_equal(s->request.ticket,request.ticket)||s->request.target_raw!=request.target_raw||
    s->request.coarse_raw!=request.coarse_raw||s->request.token_raw!=request.token_raw||
    !c3_sched_frame_request_matches(e,&request)||
    !driver.capture(driver.context,&s->after,&exclusive)||!exclusive||
    !s->in_call||s->uncertain||s->completed!=completed||s->retired!=completed||s->pending_retirement||
    !c3_sched_engine_frame_end(e,request.ticket,&s->after,true))return unknown(s,e);
 s->lease=lease;s->completed++;s->pending_retirement=true;s->in_call=false;return C3_FRAME_RETURNED;
}
C3_SCHED_RT c3_sched_frame_result_t c3_sched_frame_retire(c3_sched_frame_command_t *s,
 c3_sched_engine_t *e,const c3_sched_program_snapshot_t *after,uint16_t hardware_word,bool exclusive)
{
 if(!s||!e||!after||s->in_call||s->uncertain||!s->pending_retirement||
    s->retired==UINT32_MAX||s->completed!=s->retired+1u||
    overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,after,sizeof *after)||
    overlap(e,sizeof *e,after,sizeof *after))return C3_FRAME_REFUSED;
 c3_sched_frame_ticket_t t=s->request.ticket;
 if(!exclusive||t.slot>=C3_SCHED_PROGRAM_SLOTS||!c3_sched_engine_valid(e)||e->fault||e->frame.live||e->dispatch_busy||
    !ticket_equal(t,e->frame.ticket)||
    t.generation!=e->bridge.events.generation||!(e->frame_claimed&(1u<<t.slot))||
    !c3_sched_timer_owner_matches(&e->hs_owner,t.hs_epoch,C3_TIMER_COMPONENT)||
    !c3_sched_timer_owner_matches(&e->hus_owner,t.hus_epoch,C3_TIMER_COMPONENT))return unknown(s,e);
 const c3_sched_program_lease_t *l=&e->programmer.slots[t.slot];
 if(!l->used||!s->lease.used||l->key.id!=s->lease.key.id||l->key.generation!=s->lease.key.generation||
    l->key.id!=t.key.id||l->key.generation!=t.key.generation||
    l->callback!=s->lease.callback||l->backing!=s->lease.backing||
    l->token!=s->lease.token||l->coarse_raw!=s->lease.coarse_raw||
    l->callback!=s->request.target_raw||l->token!=s->request.token_raw||l->coarse_raw!=s->request.coarse_raw)
  return unknown(s,e);
 bool ok=t.status_raw==4?c3_sched_engine_skip_observed(e,&s->after,after,t.slot,hardware_word,true):
  ((t.status_raw==0||t.status_raw==1)&&s->after.raw[256]==t.slot&&
   c3_sched_engine_pop_observed(e,&s->after,after,true));
 if(!ok)return unknown(s,e);
 s->retired++;s->pending_retirement=false;return C3_FRAME_RETURNED;
}
