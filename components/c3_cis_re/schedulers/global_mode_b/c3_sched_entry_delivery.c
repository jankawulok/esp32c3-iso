#include "c3_sched_entry.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
C3_SCHED_RT bool c3_sched_entry_deliver(c3_sched_entry_box_t *b,c3_sched_dispatch_t *d,
 const c3_sched_engine_t *e,c3_sched_dispatch_ticket_t t)
{
 if(!b||!d||!e||overlap(b,sizeof *b,d,sizeof *d)||overlap(b,sizeof *b,e,sizeof *e)||
    overlap(d,sizeof *d,e,sizeof *e)||t.generation!=d->ticket.generation||
    t.hs_epoch!=d->ticket.hs_epoch||t.hus_epoch!=d->ticket.hus_epoch)return false;
 uint32_t bits;
 if(!c3_sched_entry_box_take(b,t,&bits))return false;
 if(!bits)return e->bridge.events.generation==t.generation&&
  c3_sched_timer_owner_matches(&e->hs_owner,t.hs_epoch,C3_TIMER_COMPONENT)&&
  c3_sched_timer_owner_matches(&e->hus_owner,t.hus_epoch,C3_TIMER_COMPONENT)&&!e->fault&&!d->uncertain;
 if(c3_sched_dispatch_post(d,e,t,(uint8_t)bits))return true;
 (void)c3_sched_entry_box_fail(b,t,bits);return false;
}
